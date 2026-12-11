// SPDX-License-Identifier: MIT
// DragonBreath — open firmware for the BIGTREETECH Panda Breath (ESP32-C3).
//
// Safety-first init: the heater SSR is forced OFF before anything can request
// heat, and the control/telemetry loop is started BEFORE networking so it runs
// regardless of WiFi/Moonraker state (network bring-up must never gate the safety
// loop). Networking uses dragon-core (dc_wifi + dc_moonraker):
// connect to WiFi, dial into the printer's Moonraker over WebSocket, feed printer
// state to pb_policy.
//
// BRING-UP PHASE: connect + read + log printer state, but DO NOT auto-heat yet
// (chamber target held at 0) until the heat policy is defined.
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <stdbool.h>
#include <string.h>
#include <stdio.h>

#include "pb_board.h"
#include "pb_ntc.h"
#include "pb_heater.h"
#include "pb_fan.h"
#include "pb_policy.h"
#include "pb_leds.h"
#include "pb_buttons.h"
#include "pb_hil.h"
#include "pb_metrics.h"
#include "pb_status.h"
#include "dc_evlog.h"
#include "esp_app_desc.h"

#include "esp_mac.h"
#include "dc_wifi.h"
#include "dc_moonraker.h"
#include "dc_source.h"
#include "pb_peer.h"
#include "pb_netlog.h"
#include "dc_bambu.h"
#include "dc_prusa.h"
#include "db_prusa_auto.h"
#include "pb_ha.h"
#include "db_klipper_mqtt.h"
#include <math.h>

#include "pb_httpd.h"
#include "db_portal.h"
#include "esp_ota_ops.h"
#if CONFIG_HEAP_TRACING_STANDALONE
#include "esp_heap_trace.h"
#endif

// Optional local dev config (gitignored): WiFi creds + Moonraker host. Without it
// the build still works — the device just comes up without network credentials.
#if defined(__has_include)
#  if __has_include("dev_config.h")
#    include "dev_config.h"
#  endif
#endif

static const char *TAG = "dragonbreath";

#define PB_TICK_PERIOD_MS 500
#define DB_NVS_NAMESPACE "app_nvs"
#define DB_NVS_KEY_BAMBU_CHAMBER_CTL "bb_ch_ctl"

// Set true once the network components have been started, so the control loop
// doesn't touch pb_* state before it's initialized.
static volatile bool s_net_up = false;
// Set true only if the selected source client's *_start() succeeded — never
// query a client that failed to initialize (its internal state/mutex may be
// unset). Exactly one of these is ever set, per the control-source selector.
static volatile bool s_mk_up    = false;   // Klipper (Moonraker)
static volatile bool s_bambu_up = false;   // Bambu LAN MQTT
static volatile bool s_ha_up    = false;   // Home Assistant MQTT
static volatile bool s_km_up    = false;   // Klipper (MQTT)
static volatile bool s_prusa_up = false;   // PrusaLink HTTP
// The persisted control source, read once at boot. Default Klipper.
static dc_ctl_source_t s_src = DC_SRC_KLIPPER;
// Opt-in only: when true, a fresh Bambu-reported chamber temperature may drive
// set-point regulation. Local DragonBreath chamber/PTC sensors remain the
// authoritative safety inputs regardless of this flag.
static bool s_bambu_direct_chamber_control = false;

// Control-task handle, so accepted policy commands can update outputs/LEDs
// without waiting up to a full periodic tick. Panic-off uses the same prompt
// path to drop the SSR.
static TaskHandle_t s_control_task;

// pb_policy wake callback: a single notification. Runs on whatever task
// requested the policy change (the button task); keep it minimal.
static void control_wake(void)
{
    if (s_control_task) xTaskNotifyGive(s_control_task);
}

// Thin adapter: the button driver's event -> the policy handler. The Power+Auto
// recovery combo is intercepted here (not forwarded to policy): flash all panel
// LEDs 3x as a "config erased" acknowledgement, wipe NVS, and reboot. The reboot
// itself cuts the heater, so this is inherently fail-safe.
static void button_cb(pb_button_id_t id, pb_button_event_t ev)
{
    if (ev == PB_BUTTON_RESET) {
        ESP_LOGW(TAG, "reset combo: erasing NVS (config) and rebooting");
        pb_leds_flash_all(3, 200, 200);   // ~1.2 s all-LEDs acknowledgement
        (void)nvs_flash_erase();
        esp_restart();
        return;   // unreachable
    }
    pb_policy_on_button(id, ev);
}

// Migrate the previous "OpenPanda_" AP default (pre-DragonBreath rebrand) so an
// already-provisioned device adopts the current name while preserving any
// user-customized SSID. Fresh devices get this prefix from dc_wifi_set_identity().
#ifndef CONFIG_PB_HIL_DEVBOARD
static void brand_ap(void)
{
    nvs_handle_t h;
    if (nvs_open("app_nvs", NVS_READWRITE, &h) != ESP_OK) return;
    // Set the default once (avoid NVS flash wear each boot) and never clobber a
    // user-customized name — but DO migrate the legacy "OpenPanda_" default.
    char cur[33] = {0};
    size_t sz = sizeof cur;
    esp_err_t r = nvs_get_str(h, "ap_ssid", cur, &sz);
    if (r == ESP_OK && sz > 1 && strncmp(cur, "OpenPanda_", 10) != 0) {
        nvs_close(h);
        return;
    }
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    char ssid[33];
    snprintf(ssid, sizeof ssid, "DragonBreath_%02X%02X", mac[4], mac[5]);
    nvs_set_str(h, "ap_ssid", ssid);
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "AP SSID default set: %s", ssid);
}

#ifndef CONFIG_DB_DEFAULT_AP_MODE_ALWAYS
// Product default for the setup AP mode (Kconfig DB_DEFAULT_AP_MODE). dc_wifi has
// no API for its default, so write its "ap_mode" NVS key before dc_wifi_start().
// Write only if NVS has no AP mode and no legacy "ap_enabled" bool: never
// override a user's choice. A read error other than "not found" writes nothing.
static void default_ap_mode(void)
{
#if defined(CONFIG_DB_DEFAULT_AP_MODE_TEMP)
    const dc_wifi_ap_mode_t mode = DC_WIFI_AP_TEMP;
#elif defined(CONFIG_DB_DEFAULT_AP_MODE_FALLBACK)
    const dc_wifi_ap_mode_t mode = DC_WIFI_AP_FALLBACK;
#else
    const dc_wifi_ap_mode_t mode = DC_WIFI_AP_OFF;
#endif
    nvs_handle_t h;
    if (nvs_open("app_nvs", NVS_READWRITE, &h) != ESP_OK) return;
    uint8_t v;
    if (nvs_get_u8(h, "ap_mode", &v) == ESP_ERR_NVS_NOT_FOUND &&
        nvs_get_u8(h, "ap_enabled", &v) == ESP_ERR_NVS_NOT_FOUND &&
        nvs_set_u8(h, "ap_mode", (uint8_t)mode) == ESP_OK &&
        nvs_commit(h) == ESP_OK)
        ESP_LOGI(TAG, "AP mode default set: %s", dc_wifi_ap_mode_to_str(mode));
    nvs_close(h);
}
#endif

static esp_err_t configure_core_identity(void)
{
    // "dragonbreath" is the DEFAULT hostname; dc_wifi applies a user override
    // persisted via dc_wifi_set_hostname() (the portal Device section) over it
    // at start, so no per-product hostname glue is needed here.
    const dc_wifi_identity_t identity = {
        .hostname = "dragonbreath",
        .instance_name = "DragonBreath",
        .ap_ssid_prefix = "DragonBreath_",
        .ap_password = DC_WIFI_DEFAULT_AP_PASSWORD,
    };
    return dc_wifi_set_identity(&identity);
}
#endif

static void nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
}

static bool load_bambu_direct_chamber_control(void)
{
    uint8_t enabled = 0;   // default OFF: existing Bambu installs keep local regulation
    nvs_handle_t h;
    if (nvs_open(DB_NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        (void)nvs_get_u8(h, DB_NVS_KEY_BAMBU_CHAMBER_CTL, &enabled);
        nvs_close(h);
    }
    return enabled != 0;
}

#if defined(DB_WIFI_SSID) || defined(DB_MOONRAKER_HOST)
// Dev-only: seed WiFi creds + Moonraker config into the NVS layout the shared
// components load at start (namespace app_nvs; keys ssid/password + mk_host/mk_port).
// This is what the portal would normally write. IMPORTANT: seed via NVS and let
// dc_moonraker_start() load it — do NOT call dc_moonraker_set_config() before
// _start(): set_config takes an internal mutex that _start() creates, so calling
// it first dereferences a NULL semaphore handle (asserts / reboot loop).
static void seed_dev_config(void)
{
    nvs_handle_t h;
    if (nvs_open("app_nvs", NVS_READWRITE, &h) != ESP_OK) return;
    // Only seed if not already provisioned — so captive-portal / user-entered
    // creds always win over the dev default.
    size_t sz = 0;
    if (nvs_get_str(h, "ssid", NULL, &sz) == ESP_OK && sz > 1) {
        nvs_close(h);
        ESP_LOGI(TAG, "WiFi creds already in NVS; not seeding dev_config");
        return;
    }
#ifdef DB_WIFI_SSID
    nvs_set_str(h, "ssid", DB_WIFI_SSID);
    nvs_set_str(h, "password", DB_WIFI_PASS);
    // Match a normal provisioning: FALLBACK = STA-only while connected (no concurrent
    // AP). Without this the mode defaults to AP_ALWAYS, so a weak/flapping STA leaves
    // the softAP up and the SPA bounces to /setup whenever network_mode reads "ap".
    nvs_set_u8(h, "ap_mode", DC_WIFI_AP_FALLBACK);
#endif
#ifdef DB_MOONRAKER_HOST
    nvs_set_str(h, "mk_host", DB_MOONRAKER_HOST);
    nvs_set_u16(h, "mk_port", DB_MOONRAKER_PORT);
#endif
    nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "seeded dev config into NVS (app_nvs)");
}
#endif

static void control_task(void *arg)
{
    const TickType_t period = pdMS_TO_TICKS(PB_TICK_PERIOD_MS);
    TickType_t next_deadline = xTaskGetTickCount() + period;
    int dbg = 0;
    // Metrics: the planned start of this tick if a periodic timeout woke it,
    // else 0 (first tick, or a wake by notification).
    int64_t scheduled_us = 0;

    // Subscribe this task to the task watchdog so a hung control loop panics
    // (-> reboot -> heater off on boot) rather than silently stalling. Check the
    // result so we don't silently claim coverage that isn't actually armed.
    bool wdt_armed = (esp_task_wdt_add(NULL) == ESP_OK);
    if (!wdt_armed) {
        // Fail closed: without watchdog coverage a hung control loop could leave
        // the SSR energized undetected, so refuse to heat for the rest of this
        // boot. This is a PERMANENT inhibit — API clear_fault cannot clear it (unlike
        // a normal fault); only a power cycle (which re-attempts enrollment) can.
        ESP_LOGE(TAG, "task WDT subscribe FAILED — inhibiting heat (reboot required)");
        pb_heater_inhibit("task watchdog unavailable");
    }

    for (;;) {
        const int64_t tick_start_us = esp_timer_get_time();
        // Keep source-specific snapshots alive through the status logger below.
        // Previously only the Moonraker snapshot survived that far, so Bambu mode
        // misleadingly rendered zero-initialized Moonraker diagnostics.
        dc_moonraker_status_t st = {0};
        dc_bambu_status_t bs = {0};
#ifndef CONFIG_PB_HIL_DEVBOARD

        // Feed the AUTO seam from whichever ONE source is bound.
        // All paths converge on pb_policy_set_env(); the policy remains
        // source-agnostic. Printer-reported chamber temperature is passed through
        // only when the Bambu direct-control opt-in is enabled, or when a PrusaLink
        // printer reports its own chamber target. DragonBreath's local sensors
        // remain authoritative for heater safety in either mode.
        float bed_c = 0.0f;
        float bed_target_c = 0.0f;
        float src_target_c = 0.0f;
        pb_src_target_t src_target = PB_SRC_TARGET_NONE;
        float chamber_src_c = NAN;
        bool  src_connected = false;
        bool  klipper_helper_present = false;   // Klipper [dragonbreath] helper seen
                                                // on Moonraker -> AUTO defers to it

        if (s_net_up) {
            switch (s_src) {

            case DC_SRC_BAMBU:
                if (s_bambu_up) {
                    dc_bambu_get_status(&bs);

                    src_connected = (bs.state == DC_BAMBU_SUBSCRIBED);

                    if (src_connected) {
                        if (isfinite(bs.bed_temp))
                            bed_c = bs.bed_temp;

                        if (isfinite(bs.bed_target))
                            bed_target_c = bs.bed_target;

                        if (s_bambu_direct_chamber_control && isfinite(bs.chamber_temp))
                            chamber_src_c = bs.chamber_temp;

                        // Filament chamber zone: while a print is active,
                        // request the active filament's zone target
                        // (0 = no zone -> normal bed-AUTO).
                        if (bs.printing) {
                            uint8_t zone_target = 0;
                            if (dc_bambu_zone_resolve(bs.filament, &zone_target))
                                src_target = PB_SRC_TARGET_FILAMENT_ZONE;
                            src_target_c = (float)zone_target;
                        }
                    }
                }
                break;
            case DC_SRC_HA:
                // HA is a controller, not a bed source — no AUTO follow. It drives
                // target/mode through pb_policy directly. Pumped below (s_ha_up),
                // which also covers HA running read-only alongside another source.
                break;
            case DC_SRC_KLIPPER_MQTT:
                // Klipper-over-MQTT is also a controller (not a bed source): Klipper
                // macros publish desired-state, the client runs the retained-aware
                // arming machine and drives target/mode through pb_policy directly.
                if (s_km_up) db_klipper_mqtt_tick();
                break;
            case DC_SRC_PRUSA:
                // Filament chamber zone, same as Bambu/Klipper: dc_prusa reports the
                // loaded filament (ps.material) while a print is active — from
                // /api/v1/job when a future/RPi PrusaLink populates it, else the
                // legacy /api/printer telemetry.material — and AUTO follows that
                // filament's zone target (0 = no zone -> AUTO stays idle).
                // A printer firmware that reports its own chamber target
                // (printer.target_chamber) replaces the zone: AUTO then follows that
                // target and regulates from printer.temp_chamber. db_prusa_auto.h
                // has the rules.
                if (s_prusa_up) {
                    dc_prusa_status_t ps;
                    dc_prusa_get_status(&ps);
                    // The event log: each change of the printer state. No state: the
                    // PrusaLink state (offline, auth_failed, ...). Only this task reads it.
                    static char s_logged_printer[16];
                    const char *printer = ps.printer_state[0] ? ps.printer_state
                                                              : dc_prusa_state_str(ps.state);
                    if (strcmp(printer, s_logged_printer) != 0) {
                        dc_evlog_add("printer: %s -> %s", s_logged_printer[0] ? s_logged_printer : "none",
                                     printer);
                        snprintf(s_logged_printer, sizeof s_logged_printer, "%s", printer);
                    }
                    db_auto_input_t in;
                    db_prusa_auto_input(&ps, dc_bambu_zone_resolve, &in);
                    src_connected = in.connected;
                    bed_c = in.bed_c;
                    bed_target_c = in.bed_target_c;
                    src_target_c = in.src_target_c;
                    src_target = in.src_target;
                    chamber_src_c = in.chamber_src_c;
                }
                break;
            case DC_SRC_NONE:
                break;   // unbound: no bed source, feeds zeros/not-connected
            case DC_SRC_KLIPPER:
            default:
                if (s_mk_up) {
                    dc_moonraker_get_status(&st);
                    src_connected = (st.state == DC_MK_SUBSCRIBED);
                    // The [dragonbreath] Klipper helper is itself a manual chamber
                    // controller; when it's installed, AUTO must defer to it.
                    klipper_helper_present = st.db_present;
                    bed_c = st.bed_temp;
                    bed_target_c = st.bed_target;
                    // Filament chamber zone, same as Bambu: while a print is active
                    // and Moonraker reports the material (gcode metadata / save_variables),
                    // request that filament's zone target (0 = no zone -> normal bed-AUTO).
                    bool printing = st.printing || st.printer == DC_PRINTER_PREPARING
                                                || st.printer == DC_PRINTER_PAUSED;
                    if (src_connected && printing && st.material[0]) {
                        uint8_t zone_target = 0;
                        if (dc_bambu_zone_resolve(st.material, &zone_target))
                            src_target = PB_SRC_TARGET_FILAMENT_ZONE;
                        src_target_c = (float)zone_target;
                    }
                }
                break;
            }
        }
        pb_policy_set_env_target(
            bed_c,
            bed_target_c,
            src_connected,
            src_target_c,
            src_target,
            chamber_src_c
        );
        pb_policy_set_klipper_helper(klipper_helper_present);
        // Home Assistant: pump the client whenever it's up — full-control when HA is
        // the selected source, or read-only when it runs alongside another source
        // (Bambu/Klipper) as a monitor. pb_ha_tick() no-ops until connected.
        if (s_ha_up) pb_ha_tick();
#endif

        // Safety/control loop: enforces every heater cutoff + fan-follows-heater.
        // pb_policy is the sole mode/target writer. Network clients and local
        // inputs submit commands to it; this task applies the resulting outputs.
        const int64_t policy_start_us = esp_timer_get_time();
        pb_policy_tick();
        const int64_t policy_end_us = esp_timer_get_time();
        if (wdt_armed) esp_task_wdt_reset();   // successful loop iteration

        // Airflow signs (report-only, integer math, O(1), no logging).
        {
            pb_ntc_status_t ps = pb_ntc_last_status(PB_NTC_PTC);
            pb_ntc_status_t cs = pb_ntc_last_status(PB_NTC_CHAMBER);
            pb_metrics_airflow_tick(policy_end_us, pb_heater_heat_mode(), pb_heater_is_on(),
                pb_fan_get_level() > 0,
                ps == PB_NTC_OK ? pb_metrics_tenths(pb_ntc_smoothed_c(PB_NTC_PTC))
                                : PB_AIRFLOW_UNKNOWN,
                cs == PB_NTC_OK ? pb_metrics_tenths(pb_ntc_smoothed_c(PB_NTC_CHAMBER))
                                : PB_AIRFLOW_UNKNOWN);
        }

        if (++dbg >= 4) {   // ~2 s
            dbg = 0;
            // Status line: copy a sample here and let the low-priority pb_status
            // task format and log it. No formatting, no float printf and no
            // logging in the control task. The sample keeps the diagnostics
            // source-native: Bambu is never shown through a zeroed Moonraker struct.
            pb_policy_snapshot_t snap;
            pb_policy_get_snapshot(&snap);
            pb_status_sample_t ss = {
                .revision = snap.state_revision,
                .mode = pb_policy_mode_str(snap.mode),
                .source = pb_policy_source_str(snap.source),
                .target = pb_status_temp(snap.effective_target_c),
                .heater_on = snap.heater_output,
                .chamber = pb_status_temp(snap.chamber_c),
                .ptc = pb_status_temp(snap.ptc_c),
                .wifi = s_net_up ? (int)dc_wifi_state() : -1,
                .bambu = (s_src == DC_SRC_BAMBU),
            };
            pb_fan_zc_diag(&ss.zc_n, &ss.zc_dt_us, &ss.zc_rejected);
            if (ss.bambu) {
                ss.link = (int)bs.state;
                ss.printing = bs.printing;
                memcpy(ss.filament, bs.filament, sizeof ss.filament);
                ss.filament[sizeof ss.filament - 1] = '\0';
                ss.bed = pb_status_temp(bs.bed_temp);
                ss.bed_target = pb_status_temp(bs.bed_target);
                ss.chsrc = pb_status_temp(bs.chamber_temp);
            } else {
                ss.link = (int)st.state;
                ss.src = dc_source_str(s_src);
                ss.printer = dc_printer_state_str(st.printer);
                ss.bed = pb_status_temp(st.bed_temp);
            }
            pb_status_submit(&ss);
        }

        // Wait for the next periodic deadline, but wake early on a notification
        // (an accepted control command or policy panic-off). Guardrails so
        // notifications can never drag or accelerate the safety schedule: the
        // deadline is ABSOLUTE; a notify wake runs one extra full tick against
        // the SAME deadline; only a timeout advances it (with an overrun
        // resync). Every wake, notified or timed out, runs the complete
        // pb_policy_tick() above — there is no partial "just drop the SSR"
        // path. The watchdog is fed only after that successful tick, so an
        // extra iteration keeps coverage armed.
        // Use SIGNED deltas so the comparison stays correct across the 32-bit
        // tick-count wrap (~497 days at 100 Hz). An unsigned `next_deadline > now`
        // inverts right at the wrap and would busy-spin full ticks for up to one
        // period, starving lower-priority tasks — see the invariant above.
        int32_t remaining = (int32_t)(next_deadline - xTaskGetTickCount());
        TickType_t wait = remaining > 0 ? (TickType_t)remaining : 0;
        // Metrics (no logging, one short critical section): record this tick,
        // and compute the planned start of the next periodic tick in us.
        const int64_t tick_end_us = esp_timer_get_time();
        pb_heater_tick_timing_t ht;
        pb_heater_get_tick_timing(&ht);
        uint32_t parts[PB_METRICS_TICK_PARTS];
        pb_metrics_tick_split((uint32_t)(tick_end_us - tick_start_us),
                              (uint32_t)(policy_start_us - tick_start_us),
                              (uint32_t)(policy_end_us - policy_start_us),
                              ht.total_us, ht.sensors_us, parts);
        pb_metrics_tick_record(tick_start_us, tick_end_us, scheduled_us, parts);
        const int64_t deadline_us =
            tick_end_us + (int64_t)remaining * portTICK_PERIOD_MS * 1000;
        uint32_t notified = ulTaskNotifyTake(pdTRUE, wait);
        scheduled_us = notified == 0 ? deadline_us : 0;
        if (notified == 0) {          // periodic timeout: advance one period
            next_deadline += period;
            // Overran (still not ahead of now, e.g. after a long stall): resync
            // forward instead of bursting to catch up.
            if ((int32_t)(next_deadline - xTaskGetTickCount()) <= 0)
                next_deadline = xTaskGetTickCount() + period;
        }
        // notified != 0: run again immediately, deadline unchanged.
    }
}

#if CONFIG_HEAP_TRACING_STANDALONE
// Profiling builds only (sdkconfig.profile-devboard): a leak trace from boot.
// Dump it from GDB with "call heap_trace_dump()". See docs/PROFILING.md.
#define DB_HEAP_TRACE_RECORDS 64
static heap_trace_record_t s_heap_trace[DB_HEAP_TRACE_RECORDS];

static void heap_trace_boot(void)
{
    esp_err_t e = heap_trace_init_standalone(s_heap_trace, DB_HEAP_TRACE_RECORDS);
    if (e == ESP_OK) e = heap_trace_start(HEAP_TRACE_LEAKS);
    ESP_LOGW(TAG, "profiling build: heap leak trace %s (%d records)",
             e == ESP_OK ? "on" : esp_err_to_name(e), DB_HEAP_TRACE_RECORDS);
}
#endif

void app_main(void)
{
    // Install the console-capture hook FIRST so the whole app_main boot log is
    // teed into the ring served by /console (the device may have no reachable
    // serial port). Cheap + no dependencies; safe before anything else.
    dc_evlog_console_init();

    ESP_LOGI(TAG, "DragonBreath starting");
#if CONFIG_HEAP_TRACING_STANDALONE
    heap_trace_boot();
#endif

    dc_evlog_init();
    pb_board_init();
    ESP_ERROR_CHECK(pb_heater_init());     // SSR forced OFF before anything else
    ESP_ERROR_CHECK(pb_ntc_init());
    ESP_ERROR_CHECK(pb_fan_init());
    ESP_ERROR_CHECK(pb_policy_init());
    ESP_ERROR_CHECK(pb_leds_start());       // indicator LEDs (pb_policy drives them)

    // Bring up NVS and load persisted config/state BEFORE the control task starts.
    // NVS is local + fast (unlike network bring-up, which stays after the safety
    // loop), and the control task must see a restored fault latch on its very first
    // tick AND be able to persist a fault that trips during early boot — so a
    // safety trip can never be lost across a reboot for want of an initialized NVS.
    nvs_init();
    pb_metrics_boot_init();                  // reset reason + persisted boot count
    s_bambu_direct_chamber_control = load_bambu_direct_chamber_control();
    ESP_LOGI(TAG, "Bambu direct chamber control: %s",
             s_bambu_direct_chamber_control ? "enabled" : "disabled");
    pb_heater_load_config();                 // persisted max-target + comms timeout
    pb_heater_load_fault();                  // restore a persisted safety-fault latch (fail-safe on NVS error)
    pb_ntc_load_calibration();               // persisted per-channel offsets (clamped ±5 °C on load)
    pb_heater_load_first_heat();             // stored first-heat result (needs the mapping + offsets)
    pb_leds_load_config();                   // persisted status-LED master enable (default ON)
    pb_policy_load_params();                 // remembered mode params (never a target, deadline or lease)
    // The boot mode (Settings: off | auto | last) can arm AUTO "waiting" from the
    // remembered params. It runs after pb_heater_load_fault(), so a restored fault
    // latch blocks it, and before the control task, so the first tick sees it.
    // An inhibit comes later (control_task); its first tick then forces OFF.
    // Only a clean reset may re-arm AUTO. After a panic, a watchdog reset or a
    // brownout the cause can stay, and AUTO would heat, crash and re-arm in a
    // loop. The software restarts (OTA, settings, factory reset, provisioning)
    // are actions of a person.
    pb_policy_apply_boot_mode(pb_policy_reset_is_clean(esp_reset_reason()));
    {
        // The first line of the event log (GET /api/v3/logs): a restart clears the log.
        pb_policy_snapshot_t boot;
        pb_policy_get_snapshot(&boot);
        dc_evlog_add("boot: reset %s, firmware %s, boot mode %s",
                     pb_metrics_reset_reason_str((unsigned)esp_reset_reason()),
                     esp_app_get_description()->version,
                     pb_v3_boot_mode_result_str(boot.boot_mode_result));
    }
    s_src = dc_source_get();                 // persisted, stable until restart
    pb_policy_set_control_source(s_src);

    // Start the safety/telemetry loop — it then runs regardless of the network
    // coming up (a blocking/hung network stack must never stop it). The SSR is
    // already forced off by pb_heater_init(), so nothing can arm heat before this;
    // command inputs (buttons/HIL) start after so a press can't arm a target before
    // this task — the sole actuator — is running.
    // The status-line task first, so the first sample of the control task has a reader.
    if (pb_status_start() != ESP_OK)
        ESP_LOGW(TAG, "pb_status_start failed (continuing without the status line)");
    xTaskCreate(control_task, "pb_control", 4096, NULL, 10, &s_control_task);
    pb_policy_set_wake_cb(control_wake);     // accepted commands can now wake the loop
    ESP_LOGI(TAG, "control loop running; heater held OFF (bring-up: no auto-heat)");

    // Command inputs come up AFTER the actuator task and the remembered params:
    // a button press arms a mode from those params, so both must exist first.
    ESP_ERROR_CHECK(pb_buttons_start(button_cb));
#ifdef CONFIG_PB_HIL_CONSOLE
    ESP_ERROR_CHECK(pb_hil_start());
#endif
#ifndef CONFIG_PB_HIL_DEVBOARD
    esp_err_t e;
    if ((e = configure_core_identity()) != ESP_OK)
        ESP_LOGE(TAG, "dc_wifi_set_identity: %s (using family defaults)", esp_err_to_name(e));
    brand_ap();                              // AP name = DragonBreath_XXXX
#if defined(DB_WIFI_SSID) || defined(DB_MOONRAKER_HOST)
    seed_dev_config();
#endif
#ifndef CONFIG_DB_DEFAULT_AP_MODE_ALWAYS
    default_ap_mode();                       // after the dev seed: a seeded mode wins
#endif
    // Network bring-up is LOG-AND-CONTINUE, never ESP_ERROR_CHECK: a transient
    // init error (e.g. httpd_start NO_MEM under boot heap pressure) must not
    // abort/reboot and tear down the safety loop that's already running above.
    if ((e = dc_wifi_start()) != ESP_OK)
        ESP_LOGE(TAG, "dc_wifi_start: %s (continuing; safety loop unaffected)", esp_err_to_name(e));
    else
        pb_netlog_start_time();   // SNTP: log timestamps only, never control
    pb_metrics_net_init();                   // Wi-Fi disconnect counter (needs the event loop)
    // ESP-NOW peer provider: broadcast our heater capability for consumers (DragonVent).
    // Advisory only; non-fatal like the rest of network bring-up.
    if ((e = pb_peer_start()) != ESP_OK)
        ESP_LOGW(TAG, "pb_peer_start: %s (continuing without peer broadcast)", esp_err_to_name(e));
    // Control-source selector: start ONLY the bound client. Klipper is the
    // default and the shipped path; Bambu/HA are opt-in. Each is log-and-continue
    // like the rest of network bring-up — a source that fails to init just leaves
    // the device without printer-follow, never aborting the safety loop.
    switch (s_src) {
    case DC_SRC_BAMBU:
        if ((e = dc_bambu_start()) != ESP_OK)
            ESP_LOGE(TAG, "dc_bambu_start: %s (continuing; no printer follow)", esp_err_to_name(e));
        else
            s_bambu_up = true;
        break;
    case DC_SRC_HA:
        if ((e = pb_ha_start()) != ESP_OK)
            ESP_LOGE(TAG, "pb_ha_start: %s (continuing; no HA control)", esp_err_to_name(e));
        else
            s_ha_up = true;
        break;
    case DC_SRC_KLIPPER_MQTT:
        if ((e = db_klipper_mqtt_start()) != ESP_OK)
            ESP_LOGE(TAG, "db_klipper_mqtt_start: %s (continuing; no MQTT control)", esp_err_to_name(e));
        else
            s_km_up = true;
        break;
    case DC_SRC_PRUSA:
        if ((e = dc_prusa_start()) != ESP_OK)
            ESP_LOGE(TAG, "dc_prusa_start: %s (continuing; no printer follow)", esp_err_to_name(e));
        else
            s_prusa_up = true;
        break;
    case DC_SRC_NONE:
        ESP_LOGI(TAG, "control source: none (unbound) — no external controller");
        break;
    case DC_SRC_KLIPPER:
    default:
        if ((e = dc_moonraker_start()) != ESP_OK)
            ESP_LOGE(TAG, "dc_moonraker_start: %s (continuing; will not query moonraker)", esp_err_to_name(e));
        else
            s_mk_up = true;
        break;
    }
    ESP_LOGI(TAG, "control source: %s", dc_source_str(s_src));
    // Home Assistant read-only telemetry alongside a non-HA control source: if an HA
    // broker is configured but HA is NOT the selected source, start pb_ha in read-only
    // monitor mode (publishes sensors + state, never controls). When HA *is* the
    // source it already started above in full-control mode.
    if (s_src != DC_SRC_HA) {
        size_t sz = 0;
        bool ha_cfg = false;
        nvs_handle_t hh;
        if (nvs_open("app_nvs", NVS_READONLY, &hh) == ESP_OK) {
            ha_cfg = (nvs_get_str(hh, "ha_host", NULL, &sz) == ESP_OK && sz > 1);
            nvs_close(hh);
        }
        if (ha_cfg) {
            if ((e = pb_ha_start_readonly()) != ESP_OK)
                ESP_LOGE(TAG, "pb_ha_start_readonly: %s (continuing; no HA telemetry)", esp_err_to_name(e));
            else {
                s_ha_up = true;
                ESP_LOGI(TAG, "Home Assistant read-only telemetry enabled alongside %s", dc_source_str(s_src));
            }
        }
    }
    if ((e = db_portal_start()) != ESP_OK)
        ESP_LOGE(TAG, "db_portal_start: %s (continuing)", esp_err_to_name(e));
    // Syslog after httpd_start(): its ~8 KB of buffers must not take the boot heap
    // that the HTTP server needs.
    pb_netlog_start_syslog();

    s_net_up = true;
    ESP_LOGI(TAG, "network bring-up done (wifi + moonraker + http api + portal, best-effort)");
#else
    ESP_LOGW(TAG, "HIL dev-board target: network stack skipped; inject env over serial");
#endif

    // OTA rollback confirm: we reached a healthy state (safety loop running, init
    // complete), so mark this image valid and cancel the pending-verify rollback.
    // A future web-flashed image that crashes before here reverts to the last
    // good app on reboot. No-op unless we actually booted in PENDING_VERIFY.
    esp_ota_mark_app_valid_cancel_rollback();
}
