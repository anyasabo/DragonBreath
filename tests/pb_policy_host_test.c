#include "pb_policy.h"
#include "pb_heater.h"
#include "pb_leds.h"
#include "dc_source.h"
#include "nvs.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int64_t fake_now_us;
static unsigned random_generation;
static float heater_target;
static bool heater_on;
static float heater_control_chamber_c = NAN;
static bool heater_holding;   // the controller keeps the element off at the target
static bool heater_fault;
static bool heater_inhibited;
static const char *heater_reason;
static unsigned heater_link_pets;
static float heater_max_target_c;
static uint32_t heater_comms_timeout_ms;
static float heater_cool_release_c = 40.0f;
// When set, the "sensor condition" is still unsafe, so the next tick re-latches
// after any clear -- mirroring pb_heater_tick()'s real re-evaluation.
static bool heater_relatch;
// When set, clearing the fault "fails to persist" (NVS write error), so the real
// heater keeps the latch and pb_heater_clear_fault() returns non-OK.
static bool heater_clear_persist_fails;
static uint8_t fan_level;
static pb_led_pattern_t led_pattern[PB_LED_COUNT];
static dc_ctl_source_t selected_source;
static float chamber_c = 25.0f;
static float ptc_c = 25.0f;
static pb_ntc_status_t chamber_status = PB_NTC_OK;
static pb_ntc_status_t ptc_status = PB_NTC_OK;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

int64_t esp_timer_get_time(void) { return fake_now_us; }

void esp_fill_random(void *buf, size_t len)
{
    unsigned char *p = buf;
    random_generation++;
    for (size_t i = 0; i < len; ++i)
        p[i] = (unsigned char)(random_generation + i);
}

esp_err_t pb_heater_set_target_c(float target)
{
    if (!isfinite(target)) return ESP_ERR_INVALID_ARG;
    if ((heater_fault || heater_inhibited) && target > 0.0f)
        return ESP_ERR_INVALID_STATE;
    if (target < 0.0f) target = 0.0f;
    if (target > heater_max_target_c) target = heater_max_target_c;
    heater_target = target;
    return ESP_OK;
}

void pb_heater_set_control_chamber_c(float temp_c)
{
    heater_control_chamber_c = isfinite(temp_c) ? temp_c : NAN;
}

float pb_heater_get_target_c(void) { return heater_target; }
float pb_heater_get_max_target_c(void) { return heater_max_target_c; }
uint32_t pb_heater_get_comms_timeout_ms(void)
{
    return heater_comms_timeout_ms;
}
float pb_heater_get_cool_release_c(void) { return heater_cool_release_c; }
void pb_heater_get_telemetry(pb_heater_telemetry_t *out)
{
    *out = (pb_heater_telemetry_t){ .holding = heater_holding && heater_target > 0.0f };
}
void pb_heater_notify_link_alive(void) { heater_link_pets++; }
void pb_heater_tick(void)
{
    if (heater_relatch) { heater_fault = true; heater_reason = "still unsafe"; }
    heater_on = heater_target > 0.0f && !heater_fault;
}

void pb_heater_emergency_off(const char *reason)
{
    heater_target = 0.0f;
    heater_on = false;
    heater_fault = true;
    heater_reason = reason;
}

// Latch only — no "GPIO write". The real heater drops the SSR on the next tick;
// the fake reflects that by not clearing heater_on until pb_heater_tick() runs.
void pb_heater_request_panic_off(const char *reason)
{
    heater_target = 0.0f;
    heater_fault = true;
    heater_reason = reason;
}

esp_err_t pb_heater_clear_fault(void)
{
    if (heater_inhibited) return ESP_ERR_INVALID_STATE;
    if (heater_clear_persist_fails) return ESP_FAIL;   // persist-first failure: stays latched
    heater_fault = false;
    heater_target = 0.0f;
    heater_reason = NULL;
    return ESP_OK;
}

bool pb_heater_is_inhibited(void) { return heater_inhibited; }
bool pb_heater_is_faulted(void) { return heater_fault || heater_inhibited; }
const char *pb_heater_fault_reason(void) { return heater_reason; }
bool pb_heater_is_on(void) { return heater_on; }
bool pb_heater_heat_mode(void)
{
    return heater_target > 0.0f && !heater_fault && !heater_inhibited;
}

void pb_fan_set_level(uint8_t percent) { fan_level = percent ? 100 : 0; }
uint8_t pb_fan_get_level(void) { return fan_level; }
void pb_leds_set(pb_led_id_t id, pb_led_pattern_t pattern)
{
    if (id >= 0 && id < PB_LED_COUNT) led_pattern[id] = pattern;
}

void pb_leds_set_code_once(pb_led_id_t id, uint8_t pulses)
{
    (void)pulses;
    if (id >= 0 && id < PB_LED_COUNT) led_pattern[id] = PB_LED_CODE_ONCE;
}

pb_led_pattern_t pb_leds_get(pb_led_id_t id)
{
    return (id >= 0 && id < PB_LED_COUNT) ? led_pattern[id] : PB_LED_OFF;
}

static unsigned wake_calls;
static void count_wake(void) { wake_calls++; }

static bool panic_logged_before_wake;
static char last_evlog[128];
static char all_evlog[2048];   // each line since reset_fixture(), with "\n"
void dc_evlog_init(void) {}
void dc_evlog_add(const char *fmt, ...)
{
    if (strstr(fmt, "panic-off") && wake_calls == 0)
        panic_logged_before_wake = true;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(last_evlog, sizeof last_evlog, fmt, ap);
    va_end(ap);
    size_t n = strlen(all_evlog);
    snprintf(all_evlog + n, sizeof all_evlog - n, "%s\n", last_evlog);
}

// --- In-memory NVS ----------------------------------------------------------
// Enough of the API for pb_policy's parameter persistence, plus a failure switch
// so the retry path is testable.
#define NVS_MAX_KEYS 16
static struct { char key[20]; uint32_t val; bool set; } nvs_store[NVS_MAX_KEYS];
static bool nvs_write_fails;
// If set, only a write of this key fails (ESP-IDF NVS writes each key at once,
// so the keys before it are already in flash).
static const char *nvs_fail_key;
// If set, a write of this key lands in flash, then returns REMOVE_FAILED (the
// erase of the old entry failed), as ESP-IDF NVS can.
static const char *nvs_remove_failed_key;
static unsigned nvs_commits;
static unsigned nvs_writes;

static int nvs_slot(const char *key, bool create)
{
    for (int i = 0; i < NVS_MAX_KEYS; ++i)
        if (nvs_store[i].set && strcmp(nvs_store[i].key, key) == 0) return i;
    if (!create) return -1;
    for (int i = 0; i < NVS_MAX_KEYS; ++i) {
        if (!nvs_store[i].set) {
            snprintf(nvs_store[i].key, sizeof nvs_store[i].key, "%s", key);
            nvs_store[i].set = true;
            return i;
        }
    }
    return -1;
}

esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *out)
{
    (void)ns; (void)mode;
    if (out) *out = 1;
    return ESP_OK;
}

esp_err_t nvs_get_u32(nvs_handle_t h, const char *key, uint32_t *out)
{
    (void)h;
    int i = nvs_slot(key, false);
    if (i < 0) return ESP_ERR_NVS_NOT_FOUND;
    if (out) *out = nvs_store[i].val;
    return ESP_OK;
}

esp_err_t nvs_set_u32(nvs_handle_t h, const char *key, uint32_t value)
{
    (void)h;
    if (nvs_write_fails) return ESP_ERR_INVALID_STATE;
    if (nvs_fail_key && strcmp(key, nvs_fail_key) == 0) return ESP_ERR_INVALID_STATE;
    int i = nvs_slot(key, true);
    if (i < 0) return ESP_ERR_NO_MEM;
    nvs_store[i].val = value;
    nvs_writes++;
    if (nvs_remove_failed_key && strcmp(key, nvs_remove_failed_key) == 0)
        return ESP_ERR_NVS_REMOVE_FAILED;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t h) { (void)h; nvs_commits++; return ESP_OK; }
void nvs_close(nvs_handle_t h) { (void)h; }

static uint32_t nvs_read(const char *key)
{
    uint32_t v = 0;
    CHECK(nvs_get_u32(1, key, &v) == ESP_OK);
    return v;
}

static bool nvs_has(const char *key) { return nvs_slot(key, false) >= 0; }

pb_ntc_status_t pb_ntc_last_status(pb_ntc_channel_t channel)
{
    return channel == PB_NTC_CHAMBER ? chamber_status : ptc_status;
}

float pb_ntc_smoothed_c(pb_ntc_channel_t channel)
{
    return channel == PB_NTC_CHAMBER ? chamber_c : ptc_c;
}

static void reset_nvs(void)
{
    memset(nvs_store, 0, sizeof nvs_store);
    nvs_write_fails = false;
    nvs_fail_key = NULL;
    nvs_remove_failed_key = NULL;
    nvs_commits = 0;
    nvs_writes = 0;
}

static void reset_fixture(void)
{
    reset_nvs();
    heater_control_chamber_c = NAN;
    heater_holding = false;
    fake_now_us = 1000000;
    heater_target = 0.0f;
    heater_on = false;
    heater_fault = false;
    heater_inhibited = false;
    heater_reason = NULL;
    heater_link_pets = 0;
    heater_relatch = false;
    heater_max_target_c = 70.0f;
    heater_comms_timeout_ms = 5U * 60U * 1000U;
    fan_level = 0;
    wake_calls = 0;
    panic_logged_before_wake = false;
    last_evlog[0] = '\0';
    all_evlog[0] = '\0';
    memset(led_pattern, 0, sizeof led_pattern);
    selected_source = DC_SRC_KLIPPER;
    chamber_c = 25.0f;
    ptc_c = 25.0f;
    chamber_status = PB_NTC_OK;
    ptc_status = PB_NTC_OK;
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_set_control_source(selected_source);
    pb_policy_set_wake_cb(count_wake);
}

static pb_policy_snapshot_t snapshot(void)
{
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    return snap;
}

// The event log has each mode change and each fault, from each source (the page shows it).
static void test_event_log_mode_and_fault(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(strstr(all_evlog, "mode: off -> auto (web)\n") != NULL);
    all_evlog[0] = '\0';
    pb_policy_tick();
    CHECK(all_evlog[0] == '\0');   // no change, no line

    heater_fault = true;
    heater_reason = "ptc_overtemp";
    pb_policy_tick();
    CHECK(strstr(all_evlog, "fault: latched ptc_overtemp\n") != NULL);
    CHECK(strstr(all_evlog, "mode: auto -> off (safety)\n") != NULL);
    all_evlog[0] = '\0';
    CHECK(pb_policy_clear_fault(DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    CHECK(strstr(all_evlog, "fault: cleared (web)\n") != NULL);
    pb_policy_tick();
    CHECK(strstr(all_evlog, "fault: latched") == NULL);

    // A clear while the hazard stays: the tick latches again, and the log has both lines.
    heater_fault = true;
    heater_reason = "ptc_overtemp";
    pb_policy_tick();
    all_evlog[0] = '\0';
    CHECK(pb_policy_clear_fault(DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    heater_fault = true;   // the next pb_heater_tick() latches again
    heater_reason = "ptc_overtemp";
    pb_policy_tick();
    CHECK(strstr(all_evlog, "fault: cleared (web)\nfault: latched ptc_overtemp\n") != NULL);
}

static void test_boot_is_off(void)
{
    reset_fixture();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.state_revision == 1);
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_BOOT);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!snap.lease_active);
}

static void test_remote_lease_and_stale_revision(void)
{
    reset_fixture();
    pb_policy_lease_t first;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_KLIPPER, "u1", 1, &first) == PB_POLICY_OK);
    CHECK(strlen(first.id) == PB_POLICY_LEASE_ID_LEN);

    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.state_revision == 2);
    CHECK(snap.mode == PB_MODE_POWER_ON);
    CHECK(snap.source == DB_SOURCE_KLIPPER);
    CHECK(snap.requested_target_c == 45.0f);
    CHECK(snap.lease_active);
    CHECK(strcmp(snap.lease_owner, "u1") == 0);
    CHECK(heater_link_pets == 1);

    pb_policy_lease_t rejected = {0};
    CHECK(pb_policy_set_power_on(
        50.0f, DB_SOURCE_WEB, "old-tab", 1, &rejected)
        == PB_POLICY_REVISION_CONFLICT);
    CHECK(rejected.id[0] == '\0');
    CHECK(snapshot().requested_target_c == 45.0f);

    CHECK(pb_policy_heartbeat(&first) == PB_POLICY_OK);
    CHECK(heater_link_pets == 2);
}

static void test_new_command_supersedes_old_lease_and_off_is_unconditional(void)
{
    reset_fixture();
    pb_policy_lease_t first, second;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "tab-1", 1, &first) == PB_POLICY_OK);
    uint32_t rev = snapshot().state_revision;
    CHECK(pb_policy_set_power_on(
        50.0f, DB_SOURCE_KLIPPER, "u1", rev, &second) == PB_POLICY_OK);
    CHECK(strcmp(first.id, second.id) != 0);
    CHECK(pb_policy_heartbeat(&first) == PB_POLICY_STALE_LEASE);
    CHECK(pb_policy_heartbeat(&second) == PB_POLICY_OK);

    // OFF ignores an arbitrarily stale caller revision by design.
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!snap.lease_active);
    CHECK(pb_policy_heartbeat(&second) == PB_POLICY_STALE_LEASE);
}

static void test_lease_expiry_latches_watchdog_fault(void)
{
    reset_fixture();
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        55.0f, DB_SOURCE_KLIPPER, "u1", 1, &lease) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_heater_is_on());

    fake_now_us += (int64_t)heater_comms_timeout_ms * 1000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_WATCHDOG);
    CHECK(snap.fault_latched);
    CHECK(strcmp(snap.fault_reason, "controller lease expired") == 0);
    CHECK(!snap.heater_output);
    CHECK(!snap.lease_active);
    CHECK(pb_policy_heartbeat(&lease) == PB_POLICY_STALE_LEASE);
}

// A web (dashboard) POWER_ON that stops heartbeating — e.g. the browser tab was
// backgrounded or closed — latches off with a web-specific reason, so the UI can
// explain the common cause instead of a bare "controller lease expired."
static void test_web_lease_expiry_names_the_browser_tab(void)
{
    reset_fixture();
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        55.0f, DB_SOURCE_WEB, "web", 1, &lease) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_heater_is_on());

    fake_now_us += (int64_t)heater_comms_timeout_ms * 1000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.fault_latched);
    CHECK(strcmp(snap.fault_reason,
                 "Web controller lease expired - browser tab may be backgrounded") == 0);
    CHECK(!snap.heater_output);
}

// AUTO now follows the active print's filament-profile target (src_target_c) and
// ONLY while the source (Moonraker/Bambu) is connected — bed-threshold heating was
// removed in "AUTO follows the filament profile" (PR #81). This pins the live-source
// gate (fail-safe: no source, no heat); the engage/target/clamp behavior is covered
// by test_auto_source_zone_overrides_bed_threshold.
static void test_auto_requires_live_source(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // A high bed setpoint no longer engages AUTO on its own (no zone target).
    pb_policy_set_env(100.0f, 100.0f, true, 0.0f, NAN);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);

    // A zone target with the source DISCONNECTED must not heat (fail-safe).
    pb_policy_set_env(20.0f, 0.0f, false, 55.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);

    // Source connected + zone target -> engage to the zone target.
    pb_policy_set_env(20.0f, 0.0f, true, 55.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 55.0f);

    // Losing the source mid-print disengages, even with the zone target still set.
    pb_policy_set_env(20.0f, 0.0f, false, 55.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
}

// A configured Off zone is still an explicit filament choice. It must suppress
// bed preheat rather than falling back to the AUTO preheat target.
static void test_auto_explicit_off_zone_overrides_bed_preheat(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, true, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // Bed starts preheating before filament telemetry arrives.
    pb_policy_set_env(20.0f, 100.0f, true, 0.0f, NAN);
    pb_policy_set_source_zone_available(false);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 60.0f);

    // A positive filament zone replaces the preheat target.
    pb_policy_set_env(20.0f, 100.0f, true, 55.0f, NAN);
    pb_policy_set_source_zone_available(true);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 55.0f);

    // The same active bed setpoint cannot override an explicit Off zone.
    pb_policy_set_env(20.0f, 100.0f, true, 0.0f, NAN);
    pb_policy_set_source_zone_available(true);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
}

// The Klipper [dragonbreath] helper is itself a manual chamber controller; when it
// is installed (db_present over Moonraker) AUTO must not also drive the heater. AUTO
// stays armed but never engages while the helper is present, and resumes once it's
// gone — two pieces of software can't own the target.
static void test_klipper_helper_suppresses_auto(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // Baseline: connected source + zone target engages AUTO.
    pb_policy_set_env(20.0f, 0.0f, true, 55.0f, NAN);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 55.0f);

    // Helper appears on Moonraker -> AUTO defers (no heat), surfaced as blocked but
    // still armed (mode unchanged).
    pb_policy_set_klipper_helper(true);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.auto_blocked_by_helper);
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(snap.effective_target_c == 0.0f);

    // Helper removed -> AUTO resumes on the next tick.
    pb_policy_set_klipper_helper(false);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(!snap.auto_blocked_by_helper);
    CHECK(snap.effective_target_c == 55.0f);
}

// External printer chamber temperature is an AUTO-only regulation input.
// Disconnects, invalid telemetry, Manual, and Drying all fall back to the local NTC.
static void test_external_chamber_control_forwarding(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // AUTO + live source + finite chamber telemetry reaches the heater seam.
    pb_policy_set_env(20.0f, 0.0f, true, 55.0f, 42.5f);
    pb_policy_tick();
    CHECK(isfinite(heater_control_chamber_c));
    CHECK(fabsf(heater_control_chamber_c - 42.5f) < 0.001f);
    // The snapshot tells the same regulation value (the state and the page show it).
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    CHECK(fabsf(snap.control_chamber_c - 42.5f) < 0.001f);
    // The snapshot tells what the controller does (pb_heater), for the action.
    CHECK(!snap.heater_holding);
    heater_holding = true;
    pb_policy_get_snapshot(&snap);
    CHECK(snap.heater_holding);

    // Losing the source must invalidate the external control reading even if the
    // last reported chamber value remains present in policy state.
    pb_policy_set_env(20.0f, 0.0f, false, 55.0f, 42.5f);
    pb_policy_tick();
    CHECK(isnan(heater_control_chamber_c));
    pb_policy_get_snapshot(&snap);
    CHECK(isnan(snap.control_chamber_c));

    // A non-finite source reading also selects the local-NTC fallback.
    pb_policy_set_env(20.0f, 0.0f, true, 55.0f, NAN);
    pb_policy_tick();
    CHECK(isnan(heater_control_chamber_c));

    // Manual regulation always stays on the local chamber NTC.
    reset_fixture();
    CHECK(pb_policy_set_power_on(
        50.0f, DB_SOURCE_BUTTON, "panel", 1, NULL) == PB_POLICY_OK);
    pb_policy_set_env(20.0f, 0.0f, true, 0.0f, 42.5f);
    pb_policy_tick();
    CHECK(isnan(heater_control_chamber_c));

    // Drying likewise ignores printer chamber telemetry.
    reset_fixture();
    CHECK(pb_policy_start_drying(
        60.0f, 1, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    pb_policy_set_env(20.0f, 0.0f, true, 0.0f, 42.5f);
    pb_policy_tick();
    CHECK(isnan(heater_control_chamber_c));
}

static void test_auto_filtration_band_fan_only_not_cooldown(void)
{
    reset_fixture();
    // AUTO, heat threshold 100 C; filter_temp defaults to 30 C. The band is OFF by
    // default (opt-in), so enable it explicitly for this test.
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    CHECK(pb_policy_set_filter_config(30.0f, true) == PB_POLICY_OK);

    // Bed below filter_temp: no filtration, fan off.
    pb_policy_set_env(25.0f, 25.0f, true, 0.0f, NAN);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(!snap.auto_filtering);
    CHECK(snap.effective_fan_percent == 0);

    // Bed >= filter_temp but below the heat threshold: fan-only filtration band.
    pb_policy_set_env(40.0f, 40.0f, true, 0.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_filtering);                 // filtering
    CHECK(!snap.auto_engaged);                  // heater NOT engaged
    CHECK(snap.effective_target_c == 0.0f);     // no heat demanded
    CHECK(snap.effective_fan_percent == 100);   // blower running
    CHECK(!snap.thermal_purge);                 // P1: must NOT read as cooldown purge

    // Hysteresis: stays on within [filter_temp - 3, ...); releases only below it.
    pb_policy_set_env(28.0f, 28.0f, true, 0.0f, NAN);
    pb_policy_tick();
    CHECK(snapshot().auto_filtering);
    pb_policy_set_env(26.0f, 26.0f, true, 0.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_filtering);
    CHECK(snap.effective_fan_percent == 0);

    // Moonraker disconnect fails to no-airflow even with a hot bed.
    pb_policy_set_env(40.0f, 40.0f, true, 0.0f, NAN);
    pb_policy_tick();
    CHECK(snapshot().auto_filtering);
    pb_policy_set_env(40.0f, 40.0f, false, 0.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_filtering);
    CHECK(snap.effective_fan_percent == 0);
}

// The fan-only filtration band is a STANDING behavior (stock parity): it runs
// whenever enabled + Moonraker connected + bed setpoint >= filter_temp, with NO
// AUTO arming required — so filtration works on prints that never reach the heat
// threshold, and even while the device is idle. Heat engage stays AUTO-only.
static void test_filtration_band_runs_outside_auto(void)
{
    reset_fixture();
    // Never armed into AUTO — the device is idle.
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);

    // OFF BY DEFAULT (opt-in): a hot bed while idle does NOT filter until enabled.
    pb_policy_set_env(40.0f, 40.0f, true, 0.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_filtering);
    CHECK(snap.effective_fan_percent == 0);

    // Enable the band. Bed setpoint >= filter_temp while idle: the blower now runs,
    // with NO AUTO arming (standing band, stock-shaped).
    CHECK(pb_policy_set_filter_config(30.0f, true) == PB_POLICY_OK);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);            // still idle (never armed)
    CHECK(snap.auto_filtering);                 // filtering regardless of mode
    CHECK(!snap.auto_engaged);                  // heat engage remains AUTO-only
    CHECK(snap.effective_target_c == 0.0f);     // no heat demanded
    CHECK(snap.effective_fan_percent == 100);   // blower running

    // Disabling the band stops it, even with a hot bed while idle.
    CHECK(pb_policy_set_filter_config(30.0f, false) == PB_POLICY_OK);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_filtering);
    CHECK(snap.effective_fan_percent == 0);

    // Re-enabled but bed setpoint back below filter_temp: no filtration.
    CHECK(pb_policy_set_filter_config(30.0f, true) == PB_POLICY_OK);
    pb_policy_set_env(20.0f, 20.0f, true, 0.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_filtering);
    CHECK(snap.effective_fan_percent == 0);
}

static void test_drying_is_bounded_and_expires_off(void)
{
    reset_fixture();
    CHECK(pb_policy_start_drying(
        55.0f, 13, DB_SOURCE_WEB, 1) == PB_POLICY_INVALID);
    CHECK(pb_policy_start_drying(
        55.0f, 1, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(snapshot().drying);
    CHECK(snapshot().effective_target_c == 55.0f);

    fake_now_us += (int64_t)60 * 60 * 1000000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(!snap.drying);
    CHECK(snap.effective_target_c == 0.0f);
}

static void test_runtime_limits_drive_auto_and_remote_lease(void)
{
    reset_fixture();
    heater_max_target_c = 52.0f;
    CHECK(pb_policy_set_auto(
        65.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    CHECK(snapshot().requested_target_c == 52.0f);
    // AUTO heats to the live filament-zone target (65), clamped to the runtime max (52).
    pb_policy_set_env(20.0f, 0.0f, true, 65.0f, NAN);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 52.0f);

    reset_fixture();
    heater_comms_timeout_ms = 10000;
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_KLIPPER, "u1", 1, &lease) == PB_POLICY_OK);
    CHECK(snapshot().lease_expires_ms == heater_comms_timeout_ms);
    fake_now_us += (int64_t)heater_comms_timeout_ms * 1000 + 1;
    pb_policy_tick();
    CHECK(snapshot().fault_latched);
}

static void test_local_power_limit_expires_off_without_fault(void)
{
    reset_fixture();
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", 1, NULL) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(snapshot().heater_output);

    fake_now_us += (int64_t)PB_POLICY_LOCAL_POWER_MAX_MS * 1000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_WATCHDOG);
    CHECK(!snap.fault_latched);
    CHECK(snap.effective_target_c == 0.0f);

    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", snap.state_revision, NULL)
        == PB_POLICY_OK);
}

// The snapshot copies its strings without snprintf. A long reason is cut to the
// buffer and stays terminated. No reason gives an empty string.
static void test_snapshot_strings_are_bounded(void)
{
    reset_fixture();
    static const char long_reason[] =
        "a fault reason that is much longer than the sixty-four byte snapshot buffer of the policy";
    heater_reason = long_reason;
    pb_policy_snapshot_t snap = snapshot();
    CHECK(strlen(snap.fault_reason) == sizeof snap.fault_reason - 1);
    CHECK(strncmp(snap.fault_reason, long_reason, sizeof snap.fault_reason - 1) == 0);
    heater_reason = NULL;
    snap = snapshot();
    CHECK(snap.fault_reason[0] == '\0');
}

static void test_external_fault_sync_off_and_clear(void)
{
    reset_fixture();
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_KLIPPER, "u1", 1, &lease) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_POWER] == PB_LED_SOLID);
    CHECK(led_pattern[PB_LED_ON] == PB_LED_SOLID);

    pb_heater_emergency_off("external trip");
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_SAFETY);
    CHECK(snap.fault_latched);
    CHECK(strcmp(snap.fault_reason, "external trip") == 0);
    CHECK(!snap.lease_active);
    CHECK(led_pattern[PB_LED_POWER] == PB_LED_BLINK);
    CHECK(led_pattern[PB_LED_ON] == PB_LED_OFF);   // fault forced mode OFF

    // OFF is unconditional even while the underlying safety fault remains latched.
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.fault_latched);

    uint32_t clear_revision = snap.state_revision;
    CHECK(pb_policy_clear_fault(
        DB_SOURCE_WEB, clear_revision + 1) == PB_POLICY_REVISION_CONFLICT);
    CHECK(pb_policy_clear_fault(
        DB_SOURCE_WEB, clear_revision) == PB_POLICY_OK);
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_WEB);
    CHECK(!snap.fault_latched);
    CHECK(snap.effective_target_c == 0.0f);
}

static void test_params_default_and_load_never_arms(void)
{
    reset_fixture();
    pb_policy_load_params();

    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.manual_target_c == 50.0f);
    CHECK(p.auto_target_c == 60.0f);
    CHECK(p.auto_bed_threshold_c == 100.0f);
    CHECK(p.dry_target_c == 60.0f);
    CHECK(p.dry_hours == 12);

    // Loading parameters must never arm heat or change the mode.
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!snap.lease_active);
    CHECK(snap.params.manual_target_c == p.manual_target_c);
    CHECK(snap.params.auto_target_c == p.auto_target_c);
    CHECK(snap.params.auto_bed_threshold_c == p.auto_bed_threshold_c);
    CHECK(snap.params.dry_target_c == p.dry_target_c);
    CHECK(snap.params.dry_hours == p.dry_hours);
    // Defaults match an empty flash, so there is nothing to write back.
    CHECK(!pb_policy_persist_pending());
    CHECK(nvs_writes == 0);
}

static void test_params_clamp_corrupt_values(void)
{
    reset_fixture();
    CHECK(nvs_set_u32(1, "md_last", 9000) == ESP_OK);      // 90 C -> ceiling 70
    CHECK(nvs_set_u32(1, "md_auto_tgt", 100) == ESP_OK);   // 1 C  -> floor 30
    CHECK(nvs_set_u32(1, "md_auto_bed", 50000) == ESP_OK); // 500 C -> 120
    CHECK(nvs_set_u32(1, "md_dry_hrs", 99) == ESP_OK);     // out of range -> 12
    pb_policy_load_params();

    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.manual_target_c == 70.0f);
    CHECK(p.auto_target_c == 30.0f);
    CHECK(p.auto_bed_threshold_c == 120.0f);
    CHECK(p.dry_hours == 12);
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_params_load_respects_runtime_max(void)
{
    reset_fixture();
    heater_max_target_c = 55.0f;
    CHECK(nvs_set_u32(1, "md_last", 7000) == ESP_OK);
    CHECK(nvs_set_u32(1, "md_auto_tgt", 6500) == ESP_OK);
    CHECK(nvs_set_u32(1, "md_dry_tgt", 6000) == ESP_OK);
    pb_policy_load_params();

    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.manual_target_c == 55.0f);
    CHECK(p.auto_target_c == 55.0f);
    CHECK(p.dry_target_c == 55.0f);
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_params_persist_only_changed_keys(void)
{
    reset_fixture();
    pb_policy_load_params();

    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "tab", PB_POLICY_REVISION_ANY, NULL)
        == PB_POLICY_OK);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_last") == 4500);
    CHECK(nvs_commits == 1);
    // Nothing left dirty, so a second drain is a no-op.
    CHECK(!pb_policy_persist_pending());
    CHECK(nvs_commits == 1);

    unsigned before = nvs_writes;
    CHECK(pb_policy_set_auto(
        55.0f, 90.0f, false, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_tgt") == 5500);
    CHECK(nvs_read("md_auto_bed") == 9000);
    CHECK(nvs_read("md_auto_on") == 1);
    // Only the two AUTO keys and the armed-AUTO memory changed -- md_last must
    // not be rewritten.
    CHECK(nvs_writes - before == 3);

    CHECK(pb_policy_start_drying(
        50.0f, 3, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_dry_tgt") == 5000);
    CHECK(nvs_read("md_dry_hrs") == 3);
}

static void test_params_persist_canonical_post_clamp_value(void)
{
    reset_fixture();
    pb_policy_load_params();
    // Ceiling below the request, and distinct from the 50 C default so a write
    // is genuinely required.
    heater_max_target_c = 55.0f;

    CHECK(pb_policy_set_power_on(
        70.0f, DB_SOURCE_WEB, "tab", PB_POLICY_REVISION_ANY, NULL)
        == PB_POLICY_OK);
    CHECK(pb_policy_persist_pending());
    // The clamped value reaches flash, not the raw 70 that was requested.
    CHECK(nvs_read("md_last") == 5500);
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.manual_target_c == 55.0f);
    CHECK(snapshot().params.manual_target_c == 55.0f);
}

static void test_params_failed_write_stays_dirty_and_retries(void)
{
    reset_fixture();
    pb_policy_load_params();

    nvs_write_fails = true;
    CHECK(pb_policy_set_power_on(
        65.0f, DB_SOURCE_WEB, "tab", PB_POLICY_REVISION_ANY, NULL)
        == PB_POLICY_OK);
    CHECK(pb_policy_persist_pending());     // attempted
    CHECK(!nvs_has("md_last"));             // but nothing landed
    CHECK(nvs_commits == 0);                // and no commit on a failed write

    nvs_write_fails = false;
    CHECK(pb_policy_persist_pending());     // still dirty -> retried
    CHECK(nvs_read("md_last") == 6500);
    CHECK(nvs_commits == 1);
    CHECK(!pb_policy_persist_pending());
}

static void test_params_survive_reboot_but_mode_does_not(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_start_drying(
        45.0f, 6, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    CHECK(pb_policy_persist_pending());
    CHECK(snapshot().mode == PB_MODE_DRYING);

    // Reboot: re-init policy WITHOUT clearing the fake flash.
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();

    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.dry_target_c == 45.0f);
    CHECK(p.dry_hours == 6);

    // ...but the active mode, target, and deadline are gone.
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_BOOT);
    CHECK(!snap.drying);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!snap.lease_active);
}

// Power = device alive (blink on fault); On/Auto/Dry each carry their own mode,
// with Auto distinguishing armed-but-waiting from actually engaged.
static void test_panel_leds_track_mode(void)
{
    reset_fixture();
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_POWER] == PB_LED_SOLID);
    CHECK(led_pattern[PB_LED_ON] == PB_LED_OFF);
    CHECK(led_pattern[PB_LED_AUTO] == PB_LED_OFF);
    CHECK(led_pattern[PB_LED_DRY] == PB_LED_OFF);

    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "tab", 1, NULL) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_ON] == PB_LED_SOLID);
    CHECK(led_pattern[PB_LED_AUTO] == PB_LED_OFF);
    CHECK(led_pattern[PB_LED_DRY] == PB_LED_OFF);

    // AUTO armed but not engaged (no printer link) -> slow blink, not solid.
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, false, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_set_env(20.0f, 20.0f, false, 0.0f, NAN);
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_AUTO] == PB_LED_BLINK_SLOW);
    CHECK(led_pattern[PB_LED_ON] == PB_LED_OFF);

    // Live source + a filament-zone target engages AUTO -> solid LED.
    pb_policy_set_env(20.0f, 0.0f, true, 55.0f, NAN);
    pb_policy_tick();
    CHECK(snapshot().auto_engaged);
    CHECK(led_pattern[PB_LED_AUTO] == PB_LED_SOLID);

    pb_policy_set_mode_off(DB_SOURCE_WEB);
    CHECK(pb_policy_start_drying(
        55.0f, 2, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_DRY] == PB_LED_SOLID);
    CHECK(led_pattern[PB_LED_AUTO] == PB_LED_OFF);
    CHECK(led_pattern[PB_LED_POWER] == PB_LED_SOLID);

    // A fault forces mode OFF, so every mode LED goes dark and Power blinks.
    pb_heater_emergency_off("test trip");
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_POWER] == PB_LED_BLINK);
    CHECK(led_pattern[PB_LED_ON] == PB_LED_OFF);
    CHECK(led_pattern[PB_LED_AUTO] == PB_LED_OFF);
    CHECK(led_pattern[PB_LED_DRY] == PB_LED_OFF);

    // A permanent inhibit reports as a fault too, so Power must keep blinking.
    heater_fault = false;
    heater_inhibited = true;
    pb_policy_tick();
    CHECK(led_pattern[PB_LED_POWER] == PB_LED_BLINK);
}

static void test_fault_clear_requires_current_revision(void)
{
    reset_fixture();
    heater_fault = true;
    heater_reason = "test fault";
    pb_policy_snapshot_t snap = snapshot();
    CHECK(pb_policy_clear_fault(
        DB_SOURCE_WEB, snap.state_revision + 1) == PB_POLICY_REVISION_CONFLICT);
    CHECK(heater_fault);
    CHECK(pb_policy_clear_fault(
        DB_SOURCE_WEB, snap.state_revision) == PB_POLICY_OK);
    CHECK(!heater_fault);
}

static void test_button_short_toggles_modes(void)
{
    reset_fixture();
    pb_policy_load_params();   // manual=50, auto=60/bed100, dry=60/12h

    // On -> POWER_ON at the remembered manual target, attributed to BUTTON.
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    CHECK(wake_calls == 1);
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_POWER_ON);
    CHECK(snap.source == DB_SOURCE_BUTTON);
    CHECK(snap.requested_target_c == 50.0f);
    CHECK(!snap.lease_active);
    // Press again -> OFF.
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    CHECK(wake_calls == 2);
    CHECK(snapshot().mode == PB_MODE_OFF);

    // Auto toggles AUTO with the remembered target + threshold.
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);
    CHECK(wake_calls == 3);
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(snap.source == DB_SOURCE_BUTTON);
    CHECK(snap.auto_bed_threshold_c == 100.0f);
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);
    CHECK(wake_calls == 4);
    CHECK(snapshot().mode == PB_MODE_OFF);

    // Dry toggles DRYING.
    pb_policy_on_button(PB_BUTTON_DRY, PB_BUTTON_SHORT);
    CHECK(wake_calls == 5);
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_DRYING);
    CHECK(snap.drying);

    // Power short is master OFF from any mode.
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_SHORT);
    CHECK(wake_calls == 6);
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_unbound_on_button_selects_local_duration(void)
{
    for (uint8_t presses = 1; presses <= 4; ++presses) {
        reset_fixture();
        pb_policy_load_params();
        selected_source = DC_SRC_NONE;
        pb_policy_set_control_source(selected_source);

        for (uint8_t i = 0; i < presses; ++i) {
            pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
            CHECK(snapshot().mode == PB_MODE_OFF); // wait for more taps
            fake_now_us += 100000;
        }
        fake_now_us += ((int64_t)PB_POLICY_ON_BUTTON_CLICK_MS * 1000) + 1;
        pb_policy_tick();

        pb_policy_snapshot_t snap = snapshot();
        CHECK(snap.mode == PB_MODE_POWER_ON);
        CHECK(snap.source == DB_SOURCE_BUTTON);
        CHECK(!snap.lease_active);
        CHECK(snap.requested_target_c == 50.0f);
        CHECK(led_pattern[PB_LED_ON] == PB_LED_CODE_ONCE);
        pb_policy_tick();
        CHECK(led_pattern[PB_LED_ON] == PB_LED_CODE_ONCE); // policy leaves the ack visible
        led_pattern[PB_LED_ON] = PB_LED_OFF; // the LED sequencer completed its one-shot
        pb_policy_tick();
        CHECK(led_pattern[PB_LED_ON] == PB_LED_SOLID);

        uint32_t hours = (uint32_t)presses * 6U;
        fake_now_us += (int64_t)hours * 60 * 60 * 1000000 - 1;
        pb_policy_tick();
        CHECK(snapshot().mode == PB_MODE_POWER_ON);
        fake_now_us += 2;
        pb_policy_tick();
        CHECK(snapshot().mode == PB_MODE_OFF);
        CHECK(!snapshot().fault_latched);
    }
}

static void test_unbound_on_button_caps_at_24_hours(void)
{
    reset_fixture();
    pb_policy_load_params();
    selected_source = DC_SRC_NONE;
    pb_policy_set_control_source(selected_source);
    for (int i = 0; i < 5; ++i) {
        pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
        fake_now_us += 100000;
    }
    fake_now_us += ((int64_t)PB_POLICY_ON_BUTTON_CLICK_MS * 1000) + 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    fake_now_us += (int64_t)24 * 60 * 60 * 1000000 - 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    fake_now_us += 2;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_pending_unbound_click_is_cancelled_if_source_binds(void)
{
    reset_fixture();
    selected_source = DC_SRC_NONE;
    pb_policy_set_control_source(selected_source);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    selected_source = DC_SRC_KLIPPER;
    pb_policy_set_control_source(selected_source);
    fake_now_us += ((int64_t)PB_POLICY_ON_BUTTON_CLICK_MS * 1000) + 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_power_button_cancels_pending_on_selection(void)
{
    reset_fixture();
    selected_source = DC_SRC_NONE;
    pb_policy_set_control_source(selected_source);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_SHORT);
    fake_now_us += ((int64_t)PB_POLICY_ON_BUTTON_CLICK_MS * 1000) + 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_button_duration_rejects_unsupported_hours(void)
{
    reset_fixture();
    CHECK(pb_policy_set_button_power_on(50.0f, 5, PB_POLICY_REVISION_ANY)
          == PB_POLICY_INVALID);
    CHECK(pb_policy_set_button_power_on(50.0f, 7, PB_POLICY_REVISION_ANY)
          == PB_POLICY_INVALID);
    CHECK(pb_policy_set_button_power_on(50.0f, 30, PB_POLICY_REVISION_ANY)
          == PB_POLICY_INVALID);
    CHECK(pb_policy_set_button_power_on(50.0f, 6, PB_POLICY_REVISION_ANY)
          == PB_POLICY_BUSY); // selection is only available while unbound
}

static void test_button_power_short_while_off_does_not_bump_revision(void)
{
    reset_fixture();
    pb_policy_load_params();
    uint32_t rev = snapshot().state_revision;
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_SHORT);   // already OFF
    CHECK(wake_calls == 0);
    CHECK(snapshot().state_revision == rev);                 // evlog only, no bump
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_button_invalidates_remote_lease(void)
{
    reset_fixture();
    pb_policy_load_params();
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_KLIPPER, "klippy", 1, &lease) == PB_POLICY_OK);
    CHECK(snapshot().lease_active);
    wake_calls = 0;

    // A physical OFF must drop the lease and beat any later heartbeat.
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_SHORT);
    CHECK(!snapshot().lease_active);
    CHECK(pb_policy_heartbeat(&lease) == PB_POLICY_STALE_LEASE);
    CHECK(snapshot().source == DB_SOURCE_BUTTON);
    CHECK(wake_calls == 1);
}

static void test_remote_commands_wake_only_when_accepted(void)
{
    reset_fixture();
    pb_policy_load_params();

    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "tab", PB_POLICY_REVISION_ANY, NULL)
        == PB_POLICY_OK);
    CHECK(wake_calls == 1);

    pb_policy_set_mode_off(DB_SOURCE_WEB);
    CHECK(wake_calls == 2);

    CHECK(pb_policy_set_auto(
        50.0f, 60.0f, false, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY)
        == PB_POLICY_OK);
    CHECK(wake_calls == 3);

    pb_policy_set_mode_off(DB_SOURCE_KLIPPER);
    CHECK(wake_calls == 4);

    CHECK(pb_policy_start_drying(
        50.0f, 2, DB_SOURCE_KLIPPER, PB_POLICY_REVISION_ANY)
        == PB_POLICY_OK);
    CHECK(wake_calls == 5);

    // Rejected commands do not change policy/output state and must not wake.
    heater_fault = true;
    heater_reason = "test fault";
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "tab", PB_POLICY_REVISION_ANY, NULL)
        == PB_POLICY_FAULT_LATCHED);
    CHECK(wake_calls == 5);

    CHECK(pb_policy_clear_fault(
        DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    CHECK(wake_calls == 6);
}

static void test_button_rejection_is_logged_without_wake(void)
{
    reset_fixture();
    pb_policy_load_params();
    heater_fault = true;
    heater_reason = "test fault";

    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);

    CHECK(snapshot().mode == PB_MODE_OFF);
    CHECK(wake_calls == 0);
    CHECK(strcmp(last_evlog, "btn: auto rejected (fault_latched)") == 0);
}

static void test_button_long_press_panic_off(void)
{
    reset_fixture();
    pb_policy_load_params();
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        50.0f, DB_SOURCE_WEB, "tab", 1, &lease) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_heater_is_on());

    wake_calls = 0;
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_LONG);   // any button latches
    pb_policy_snapshot_t snap = snapshot();
    // Attributed to BUTTON, NOT SAFETY -- this is the whole point of routing
    // panic-off through the policy rather than a bare heater latch.
    CHECK(snap.source == DB_SOURCE_BUTTON);
    CHECK(snap.fault_latched);
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(!snap.lease_active);
    CHECK(wake_calls == 1);                 // control task woken immediately
    CHECK(!panic_logged_before_wake);       // diagnostics cannot delay the wake

    // The wake runs a real tick, which drops the SSR.
    pb_policy_tick();
    CHECK(!pb_heater_is_on());

    // And the tick must NOT re-stamp the transition as SAFETY.
    CHECK(snapshot().source == DB_SOURCE_BUTTON);
}

static void test_button_power_long_clears_or_holds_fault(void)
{
    reset_fixture();
    pb_policy_load_params();

    // Fault with the condition already recovered -> Power long clears it.
    pb_heater_emergency_off("test trip");
    pb_policy_tick();
    CHECK(snapshot().fault_latched);
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_LONG);
    pb_policy_tick();
    CHECK(!snapshot().fault_latched);
    CHECK(snapshot().mode == PB_MODE_OFF);

    // Fault whose underlying condition is still unsafe -> the clear is attempted
    // but the next tick re-latches; the device stays OFF and faulted.
    heater_relatch = true;
    pb_heater_emergency_off("still hot");
    pb_policy_tick();
    CHECK(snapshot().fault_latched);
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_LONG);
    pb_policy_tick();
    CHECK(snapshot().fault_latched);        // re-latched
    CHECK(snapshot().mode == PB_MODE_OFF);
}

// B2: clearing a fault whose NVS persist fails must leave the heater LATCHED and
// report PERSIST_FAILED (never falsely appear cleared, since it would return on reboot).
static void test_fault_clear_persist_failure_stays_latched(void)
{
    reset_fixture();
    heater_fault = true;
    heater_reason = "test fault";
    heater_clear_persist_fails = true;
    pb_policy_snapshot_t snap = snapshot();
    CHECK(pb_policy_clear_fault(DB_SOURCE_WEB, snap.state_revision) == PB_POLICY_PERSIST_FAILED);
    CHECK(heater_fault);                         // stays latched (fail-safe)
    heater_clear_persist_fails = false;          // persistence recovers
    snap = snapshot();
    CHECK(pb_policy_clear_fault(DB_SOURCE_WEB, snap.state_revision) == PB_POLICY_OK);
    CHECK(!heater_fault);
}

// B2: the residual-heat purge is session-gated (never temperature-only, so a
// reboot-while-hot does NOT spin the fan) with a (release_c + 3) C engage /
// release_c C release hysteresis over BOTH the chamber and PTC sensors. release_c
// is the user-configurable "cool down to" setting; 37 here reproduces the original
// 40-engage / 37-release behavior (37 + PB_PURGE_HYSTERESIS_C == 40).
static void test_purge_decide_session_and_hysteresis(void)
{
    const float rel = 37.0f;                     // engage at 40, release at 37
    bool heated = false;
    // Never heated this session -> no purge even when hot. This is EXACTLY the
    // reboot-while-hot case (the heated flag is RAM-only and starts false).
    CHECK(pb_purge_decide(false, &heated, true, 60.0f, true, 60.0f, false, rel) == false);
    CHECK(heated == false);

    // Actively heating marks the session; the fan is heat control's job, not purge.
    CHECK(pb_purge_decide(true, &heated, true, 55.0f, true, 55.0f, false, rel) == false);
    CHECK(heated == true);

    // Heat stops while hot (chamber >= 40) -> purge starts.
    CHECK(pb_purge_decide(false, &heated, true, 50.0f, true, 30.0f, false, rel) == true);
    // Hysteresis: drifts into the 37-40 band while purging -> stays on.
    CHECK(pb_purge_decide(false, &heated, true, 38.0f, true, 30.0f, true, rel) == true);
    // Releases only once BOTH sensors are below 37.
    CHECK(pb_purge_decide(false, &heated, true, 36.9f, true, 36.0f, true, rel) == false);
    CHECK(heated == false);                      // fully cooled -> session ends

    // Stopping in the band (38 C, below the 40 latch) does NOT start a purge.
    heated = true;
    CHECK(pb_purge_decide(false, &heated, true, 38.0f, true, 30.0f, false, rel) == false);

    // PTC alone hot (chamber cool) still triggers the purge.
    heated = true;
    CHECK(pb_purge_decide(false, &heated, true, 25.0f, true, 45.0f, false, rel) == true);

    // A faulted/unknown sensor while purging keeps the fan on (can't confirm cool).
    heated = true;
    CHECK(pb_purge_decide(false, &heated, false, 0.0f, true, 30.0f, true, rel) == true);

    // Sensors UNKNOWN exactly as heating ends (prev=false) -> START the purge: we
    // can't confirm it's cool, so fail safe rather than skipping the cooldown.
    heated = true;
    CHECK(pb_purge_decide(false, &heated, false, 0.0f, false, 0.0f, false, rel) == true);
    // ...but a single known-cool sensor with the other unknown still can't confirm
    // cool -> also purge (conservative).
    heated = true;
    CHECK(pb_purge_decide(false, &heated, true, 25.0f, false, 0.0f, false, rel) == true);

    // Hot-room case: a higher "cool down to" (50 C) moves the whole band up so the
    // fan can actually release in a warm ambient. 48 C is hot at rel=37 (would purge)
    // but cool at rel=50, and 52/53 C now straddle the 50-engage / 53-release band.
    const float hot = 50.0f;                     // engage at 53, release at 50
    heated = true;
    // Just below the release point on both -> no purge (would-be-hot at rel=37).
    CHECK(pb_purge_decide(false, &heated, true, 48.0f, true, 48.0f, false, hot) == false);
    // Above engage on the PTC -> purge starts.
    heated = true;
    CHECK(pb_purge_decide(false, &heated, true, 40.0f, true, 54.0f, false, hot) == true);
    // Drifts into the 50-53 band while purging -> stays on (hysteresis).
    CHECK(pb_purge_decide(false, &heated, true, 40.0f, true, 51.0f, true, hot) == true);
    // Both below 50 -> releases.
    CHECK(pb_purge_decide(false, &heated, true, 49.9f, true, 49.0f, true, hot) == false);
}

// A source-requested chamber target (e.g. a Bambu filament zone) engages AUTO heat
// directly, overriding the configured AUTO target and bypassing the bed threshold
// ("zone wins"); clearing it reverts to normal bed-AUTO / idle. Value is clamped.
static void test_auto_source_zone_overrides_bed_threshold(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // Cold bed, no bed setpoint (0 < 100) -> bed-AUTO alone does NOT engage.
    pb_policy_set_env(20.0f, 0.0f, true, 0.0f, NAN);
    pb_policy_tick();
    CHECK(!snapshot().auto_engaged);

    // A source zone target (55) engages heat and overrides the 60 AUTO target.
    pb_policy_set_env(20.0f, 0.0f, true, 55.0f, NAN);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 55.0f);

    // Zone clears (print end) with no bed setpoint -> disengage (revert to idle/AUTO).
    pb_policy_set_env(20.0f, 0.0f, true, 0.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);

    // Out-of-range zone target is clamped to the settable ceiling (70 C).
    pb_policy_set_env(20.0f, 0.0f, true, 999.0f, NAN);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 70.0f);
}

// The printer reports its own chamber target (PrusaLink target_chamber). AUTO
// heats to that target and regulates from the printer's chamber value. The
// filament zone and the bed preheat do not apply. Target 0 keeps AUTO idle.
static void test_auto_follows_printer_chamber_target(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, true, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // Target 0 with a hot bed setpoint: no bed preheat, no heat.
    pb_policy_set_env_target(20.0f, 100.0f, true, 0.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 31.0f);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.target_source == PB_TARGET_SOURCE_PRINTER_CHAMBER);

    // Target 50 (not the 60 °C preheat target): heat to 50 and regulate from
    // the printer's chamber value.
    pb_policy_set_env_target(20.0f, 100.0f, true, 50.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 42.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 50.0f);
    CHECK(snap.target_source == PB_TARGET_SOURCE_PRINTER_CHAMBER);
    CHECK(fabsf(heater_control_chamber_c - 42.0f) < 0.001f);

    // No printer chamber value: the local NTC regulates.
    pb_policy_set_env_target(20.0f, 100.0f, true, 50.0f, PB_SRC_TARGET_PRINTER_CHAMBER, NAN);
    pb_policy_tick();
    CHECK(snapshot().auto_engaged);
    CHECK(isnan(heater_control_chamber_c));

    // A target above the absolute maximum is clamped.
    pb_policy_set_env_target(20.0f, 100.0f, true, 95.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 42.0f);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 70.0f);

    // The source goes offline: the heat stops.
    pb_policy_set_env_target(0.0f, 0.0f, false, 0.0f, PB_SRC_TARGET_NONE, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.target_source == PB_TARGET_SOURCE_NONE);
    CHECK(isnan(heater_control_chamber_c));
}

// target_source tells where the effective target comes from, for each mode.
static void test_target_source_for_each_mode(void)
{
    reset_fixture();
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_NONE);

    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, true, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    // Armed, no source input: none.
    pb_policy_set_env_target(20.0f, 0.0f, true, 0.0f, PB_SRC_TARGET_NONE, NAN);
    pb_policy_tick();
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_NONE);
    // Bed preheat.
    pb_policy_set_env_target(20.0f, 100.0f, true, 0.0f, PB_SRC_TARGET_NONE, NAN);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 60.0f);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_BED_PREHEAT);
    // A filament zone wins over the preheat.
    pb_policy_set_env_target(20.0f, 100.0f, true, 55.0f, PB_SRC_TARGET_FILAMENT_ZONE, NAN);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 55.0f);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_FILAMENT_ZONE);
    // The Klipper helper holds AUTO off: none.
    pb_policy_set_klipper_helper(true);
    pb_policy_tick();
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_NONE);
    pb_policy_set_klipper_helper(false);

    uint32_t rev = snapshot().state_revision;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", rev, NULL) == PB_POLICY_OK);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_MANUAL);

    rev = snapshot().state_revision;
    CHECK(pb_policy_start_drying(
        50.0f, 2, DB_SOURCE_WEB, rev) == PB_POLICY_OK);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_DRYING);

    pb_policy_set_mode_off(DB_SOURCE_WEB);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_NONE);

    CHECK(strcmp(pb_policy_target_source_str(PB_TARGET_SOURCE_PRINTER_CHAMBER),
                 "printer_chamber") == 0);
    CHECK(strcmp(pb_policy_target_source_str(PB_TARGET_SOURCE_FILAMENT_ZONE),
                 "filament_zone") == 0);
    CHECK(strcmp(pb_policy_target_source_str(PB_TARGET_SOURCE_BED_PREHEAT),
                 "bed_preheat") == 0);
    CHECK(strcmp(pb_policy_target_source_str(PB_TARGET_SOURCE_MANUAL), "manual") == 0);
    CHECK(strcmp(pb_policy_target_source_str(PB_TARGET_SOURCE_DRYING), "drying") == 0);
    CHECK(strcmp(pb_policy_target_source_str(PB_TARGET_SOURCE_NONE), "none") == 0);
}

// A web POWER_ON with "hours" runs on a device deadline, like a button run. It
// has no lease, needs no heartbeat, and ends at the deadline without a fault.
static void test_timed_remote_power_on_uses_deadline_not_lease(void)
{
    reset_fixture();
    CHECK(pb_policy_set_power_on_timed(
        50.0f, 2, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_POWER_ON);
    CHECK(snap.source == DB_SOURCE_WEB);
    CHECK(snap.requested_target_c == 50.0f);
    CHECK(!snap.lease_active);
    CHECK(snap.power_on_remaining_s == 2U * 60U * 60U);
    CHECK(snapshot().params.manual_target_c == 50.0f);

    // No lease exists, so a heartbeat cannot refresh anything.
    pb_policy_lease_t invented = {0};
    memset(invented.id, 'a', PB_POLICY_LEASE_ID_LEN);
    CHECK(pb_policy_heartbeat(&invented) == PB_POLICY_STALE_LEASE);

    // Far beyond the lease time with no heartbeat: still heating, no fault.
    pb_policy_tick();
    CHECK(pb_heater_is_on());
    unsigned pets = heater_link_pets;
    fake_now_us += (int64_t)heater_comms_timeout_ms * 1000 * 3;
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_POWER_ON);
    CHECK(!snap.fault_latched);
    CHECK(snap.heater_output);
    CHECK(heater_link_pets > pets);   // the policy tick keeps the heater link alive
    CHECK(snap.power_on_remaining_s == 2U * 60U * 60U - 3U * 5U * 60U);

    // At the deadline: OFF, attributed to the watchdog, no fault.
    fake_now_us += (int64_t)2 * 60 * 60 * 1000000;
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_WATCHDOG);
    CHECK(!snap.fault_latched);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.power_on_remaining_s == 0);
}

// The run length is 1 to 24 whole hours. A bad value changes nothing.
static void test_timed_remote_power_on_rejects_bad_hours(void)
{
    reset_fixture();
    CHECK(pb_policy_set_power_on_timed(
        50.0f, 0, DB_SOURCE_WEB, 1) == PB_POLICY_INVALID);
    CHECK(pb_policy_set_power_on_timed(
        50.0f, 25, DB_SOURCE_WEB, 1) == PB_POLICY_INVALID);
    CHECK(snapshot().mode == PB_MODE_OFF);
    CHECK(snapshot().state_revision == 1);
    CHECK(pb_policy_set_power_on_timed(
        50.0f, 24, DB_SOURCE_KLIPPER, 1) == PB_POLICY_OK);
    CHECK(snapshot().power_on_remaining_s == 24U * 60U * 60U);

    // The other checks of a heat command still apply.
    CHECK(pb_policy_set_power_on_timed(
        50.0f, 1, DB_SOURCE_WEB, 1) == PB_POLICY_REVISION_CONFLICT);
    CHECK(pb_policy_set_power_on_timed(
        20.0f, 1, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY) == PB_POLICY_INVALID);

    // The JSON check: whole hours from 1 to 24 only.
    CHECK(pb_policy_power_on_hours_valid(1.0));
    CHECK(pb_policy_power_on_hours_valid(12.0));
    CHECK(pb_policy_power_on_hours_valid(24.0));
    CHECK(!pb_policy_power_on_hours_valid(0.0));
    CHECK(!pb_policy_power_on_hours_valid(-1.0));
    CHECK(!pb_policy_power_on_hours_valid(0.5));
    CHECK(!pb_policy_power_on_hours_valid(12.5));
    CHECK(!pb_policy_power_on_hours_valid(24.000001));
    CHECK(!pb_policy_power_on_hours_valid(25.0));
    CHECK(!pb_policy_power_on_hours_valid(NAN));
    CHECK(!pb_policy_power_on_hours_valid(INFINITY));
}

// A lease run has no deadline. A button run reports its deadline.
static void test_power_on_remaining_time_by_kind(void)
{
    reset_fixture();
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "tab-1", 1, &lease) == PB_POLICY_OK);
    CHECK(snapshot().lease_active);
    CHECK(snapshot().power_on_remaining_s == 0);

    reset_fixture();
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", 1, NULL) == PB_POLICY_OK);
    CHECK(snapshot().power_on_remaining_s == PB_POLICY_LOCAL_POWER_DEFAULT_MS / 1000U);
}

// #72: a timed web run that replaced AUTO returns to AUTO "waiting" at its
// deadline, as a button run does.
static void test_timed_remote_override_of_auto_reverts_at_deadline(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    CHECK(pb_policy_set_power_on_timed(
        45.0f, 1, DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(snapshot().heater_output);

    fake_now_us += (int64_t)60 * 60 * 1000000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(!snap.auto_engaged);
    CHECK(!snap.fault_latched);
    CHECK(snap.effective_target_c == 0.0f);

    // An explicit OFF during a timed override stays OFF.
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    CHECK(pb_policy_set_power_on_timed(
        45.0f, 1, DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    fake_now_us += (int64_t)60 * 60 * 1000000 + 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_OFF);
}

// set_env_target() sets the source kind in the same locked update as the
// target. pb_policy_set_env() keeps its old rule: a zone if the target > 0.
static void test_set_env_target_carries_the_kind(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(
        60.0f, 100.0f, true, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    pb_policy_set_env_target(20.0f, 100.0f, true, 0.0f,
                             PB_SRC_TARGET_PRINTER_CHAMBER, NAN);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_PRINTER_CHAMBER);
    pb_policy_tick();
    CHECK(!snapshot().auto_engaged);

    pb_policy_set_env_target(20.0f, 100.0f, true, 0.0f,
                             PB_SRC_TARGET_FILAMENT_ZONE, NAN);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_FILAMENT_ZONE);

    // An unknown kind is NONE.
    pb_policy_set_env_target(20.0f, 100.0f, true, 0.0f, (pb_src_target_t)99, NAN);
    pb_policy_tick();
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_BED_PREHEAT);

    pb_policy_set_env(20.0f, 100.0f, true, 55.0f, NAN);
    CHECK(snapshot().target_source == PB_TARGET_SOURCE_FILAMENT_ZONE);
}

// The follow range for a printer chamber target (pure part). Target 0 means
// "no target" and is not out of range.
static void test_follow_apply_range(void)
{
    pb_follow_status_t st;
    CHECK(pb_follow_apply(0.0f, 40, 70, false, &st) == 0.0f && st == PB_FOLLOW_NO_TARGET);
    CHECK(pb_follow_apply(-5.0f, 40, 70, false, &st) == 0.0f && st == PB_FOLLOW_NO_TARGET);
    CHECK(pb_follow_apply(30.0f, 40, 70, false, &st) == 0.0f && st == PB_FOLLOW_BELOW_MIN);
    CHECK(pb_follow_apply(39.5f, 40, 70, false, &st) == 0.0f && st == PB_FOLLOW_BELOW_MIN);
    CHECK(pb_follow_apply(40.0f, 40, 70, false, &st) == 40.0f && st == PB_FOLLOW_IN_RANGE);
    CHECK(pb_follow_apply(55.0f, 40, 70, false, &st) == 55.0f && st == PB_FOLLOW_IN_RANGE);
    CHECK(pb_follow_apply(70.0f, 40, 70, false, &st) == 70.0f && st == PB_FOLLOW_IN_RANGE);
    CHECK(pb_follow_apply(75.0f, 40, 70, false, &st) == 70.0f && st == PB_FOLLOW_ABOVE_MAX_CLAMPED);
    CHECK(pb_follow_apply(70.5f, 40, 70, false, &st) == 70.0f && st == PB_FOLLOW_ABOVE_MAX_CLAMPED);
    CHECK(pb_follow_apply(75.0f, 40, 70, true, &st) == 0.0f && st == PB_FOLLOW_ABOVE_MAX_IGNORED);
    CHECK(pb_follow_apply(NAN, 40, 70, false, &st) == 0.0f && st == PB_FOLLOW_NO_TARGET);

    CHECK(strcmp(pb_follow_status_str(PB_FOLLOW_BELOW_MIN), "below_min") == 0);
    CHECK(strcmp(pb_follow_status_str(PB_FOLLOW_ABOVE_MAX_CLAMPED), "above_max_clamped") == 0);
    CHECK(strcmp(pb_follow_status_str(PB_FOLLOW_ABOVE_MAX_IGNORED), "above_max_ignored") == 0);
    CHECK(strcmp(pb_follow_status_str(PB_FOLLOW_IN_RANGE), "in_range") == 0);
    CHECK(strcmp(pb_follow_status_str(PB_FOLLOW_NO_TARGET), "no_target") == 0);
}

// AUTO with a printer chamber target applies the follow range. A filament
// zone does not use it.
static void test_auto_printer_target_uses_follow_range(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, true, DB_SOURCE_WEB, 1) == PB_POLICY_OK);

    // PETG preset: 30 °C, below the 40 °C minimum. No heat, no bed preheat.
    pb_policy_set_env_target(20.0f, 100.0f, true, 30.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.target_source == PB_TARGET_SOURCE_PRINTER_CHAMBER);
    CHECK(snap.follow_status == PB_FOLLOW_BELOW_MIN);
    CHECK(snap.follow_requested_c == 30.0f);
    CHECK(snap.follow_applied_c == 0.0f);

    // ASA preset 70: in range (at the bound).
    pb_policy_set_env_target(20.0f, 100.0f, true, 70.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 70.0f);
    CHECK(snap.follow_status == PB_FOLLOW_IN_RANGE);

    // PC preset 75: clamp to 70.
    pb_policy_set_env_target(20.0f, 100.0f, true, 75.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.effective_target_c == 70.0f);
    CHECK(snap.follow_status == PB_FOLLOW_ABOVE_MAX_CLAMPED);
    CHECK(snap.follow_requested_c == 75.0f);
    CHECK(snap.follow_applied_c == 70.0f);

    // Narrow the range and ignore targets above it.
    CHECK(pb_policy_set_follow_range(45, 60, true) == PB_POLICY_OK);
    pb_policy_set_env_target(20.0f, 100.0f, true, 65.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.follow_status == PB_FOLLOW_ABOVE_MAX_IGNORED);
    pb_policy_set_env_target(20.0f, 100.0f, true, 45.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 45.0f);

    // A lower runtime ceiling also limits the follow maximum.
    CHECK(pb_policy_set_follow_range(40, 70, false) == PB_POLICY_OK);
    heater_max_target_c = 55.0f;
    pb_policy_set_env_target(20.0f, 100.0f, true, 60.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.effective_target_c == 55.0f);
    CHECK(snap.follow_status == PB_FOLLOW_ABOVE_MAX_CLAMPED);
    CHECK(snap.follow_applied_c == 55.0f);
    heater_max_target_c = 70.0f;

    // Target 0 (no target, or an idle printer): no heat and no warning.
    pb_policy_set_env_target(20.0f, 100.0f, true, 0.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.auto_engaged);
    CHECK(snap.follow_status == PB_FOLLOW_NO_TARGET);

    // A filament zone of 30 °C is not a printer target: no range.
    pb_policy_set_env_target(20.0f, 100.0f, true, 30.0f, PB_SRC_TARGET_FILAMENT_ZONE, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.effective_target_c == 30.0f);
    CHECK(snap.follow_status == PB_FOLLOW_NONE);
}

// The follow range: validation, persistence and a reboot round trip.
static void test_follow_range_params(void)
{
    reset_fixture();
    pb_policy_load_params();
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.follow_min_c == 40 && p.follow_max_c == 70 && !p.follow_ignore_above);
    CHECK(!pb_policy_persist_pending());   // defaults: nothing to write

    uint32_t rev = snapshot().state_revision;
    CHECK(pb_policy_set_follow_range(50, 45, false) == PB_POLICY_INVALID);   // min > max
    CHECK(pb_policy_set_follow_range(29, 60, false) == PB_POLICY_INVALID);   // below 30
    CHECK(pb_policy_set_follow_range(40, 71, false) == PB_POLICY_INVALID);   // above max
    heater_max_target_c = 60.0f;
    CHECK(pb_policy_set_follow_range(40, 65, false) == PB_POLICY_INVALID);   // above runtime max
    heater_max_target_c = 70.0f;
    pb_policy_get_params(&p);
    CHECK(p.follow_min_c == 40 && p.follow_max_c == 70);
    CHECK(snapshot().mode == PB_MODE_OFF);
    CHECK(snapshot().state_revision == rev);

    CHECK(pb_policy_set_follow_range(45, 45, true) == PB_POLICY_OK);         // min == max is valid
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_fol_min") == 45);
    CHECK(nvs_read("md_fol_max") == 45);
    CHECK(nvs_read("md_fol_ign") == 1);

    // Reboot: the range survives, the mode does not.
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();
    pb_policy_get_params(&p);
    CHECK(p.follow_min_c == 45 && p.follow_max_c == 45 && p.follow_ignore_above);
    CHECK(snapshot().params.follow_max_c == 45);
    CHECK(snapshot().mode == PB_MODE_OFF);

    // Corrupt values clamp: max to the runtime ceiling, min into 30..max.
    reset_fixture();
    heater_max_target_c = 60.0f;
    CHECK(nvs_set_u32(1, "md_fol_min", 5) == ESP_OK);
    CHECK(nvs_set_u32(1, "md_fol_max", 900) == ESP_OK);
    pb_policy_load_params();
    pb_policy_get_params(&p);
    CHECK(p.follow_max_c == 60);
    CHECK(p.follow_min_c == 30);
    reset_fixture();
    CHECK(nvs_set_u32(1, "md_fol_min", 69) == ESP_OK);
    CHECK(nvs_set_u32(1, "md_fol_max", 50) == ESP_OK);
    pb_policy_load_params();
    pb_policy_get_params(&p);
    CHECK(p.follow_max_c == 50 && p.follow_min_c == 50);

    // The string check for the API: whole numbers in range only.
    CHECK(pb_policy_follow_range_valid(30, 70, 70.0f));
    CHECK(pb_policy_follow_range_valid(40, 40, 70.0f));
    CHECK(!pb_policy_follow_range_valid(41, 40, 70.0f));
    CHECK(!pb_policy_follow_range_valid(20, 40, 70.0f));
    CHECK(!pb_policy_follow_range_valid(40, 71, 70.0f));
}

// The follow range fits under the heater maximum (pure part).
static void test_follow_fit(void)
{
    uint8_t mn = 40, mx = 70;
    pb_policy_follow_fit(&mn, &mx, 50.0f);
    CHECK(mn == 40 && mx == 50);
    mn = 40; mx = 70;
    pb_policy_follow_fit(&mn, &mx, 35.0f);
    CHECK(mn == 35 && mx == 35);
    mn = 45; mx = 60;
    pb_policy_follow_fit(&mn, &mx, 70.0f);
    CHECK(mn == 45 && mx == 60);
    mn = 40; mx = 70;
    pb_policy_follow_fit(&mn, &mx, 65.5f);
    CHECK(mn == 40 && mx == 65);
    mn = 20; mx = 25;                       // below the lowest: up to 30
    pb_policy_follow_fit(&mn, &mx, 70.0f);
    CHECK(mn == 30 && mx == 30);
}

// A lower heater maximum pulls the stored follow range down and persists it.
// The stored, reported and applied values then agree. A higher maximum later
// does not raise the range.
static void test_follow_range_follows_a_lower_max(void)
{
    reset_fixture();
    pb_policy_load_params();
    heater_max_target_c = 50.0f;
    pb_policy_follow_fit_to_max(50.0f);
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.follow_min_c == 40 && p.follow_max_c == 50);
    CHECK(snapshot().params.follow_max_c == 50);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_fol_max") == 50);
    // The range is valid again, so a change with the new maximum works.
    CHECK(pb_policy_set_follow_range(45, 50, true) == PB_POLICY_OK);

    heater_max_target_c = 35.0f;
    pb_policy_follow_fit_to_max(35.0f);
    pb_policy_get_params(&p);
    CHECK(p.follow_min_c == 35 && p.follow_max_c == 35 && p.follow_ignore_above);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_fol_min") == 35 && nvs_read("md_fol_max") == 35);

    // No change: nothing to write.
    pb_policy_follow_fit_to_max(35.0f);
    CHECK(!pb_policy_persist_pending());

    // Reboot round trip, then a higher maximum does not raise the range.
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();
    heater_max_target_c = 70.0f;
    pb_policy_follow_fit_to_max(70.0f);
    pb_policy_get_params(&p);
    CHECK(p.follow_min_c == 35 && p.follow_max_c == 35);
}

// If the stored range is above the heater maximum at boot, the clamped range
// is written back, so NVS agrees with the reported range. Other clamped params
// keep their stored values (a higher maximum later can give them back).
static void test_follow_range_boot_clamp_is_persisted(void)
{
    reset_fixture();
    heater_max_target_c = 55.0f;
    CHECK(nvs_set_u32(1, "md_fol_max", 70) == ESP_OK);
    CHECK(nvs_set_u32(1, "md_last", 7000) == ESP_OK);
    pb_policy_load_params();
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.follow_max_c == 55);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_fol_max") == 55);
    CHECK(nvs_read("md_last") == 7000);
}

// One log line per change into or out of a warning status, and the follow
// status only while AUTO follows a connected printer.
static void test_follow_log_and_mode_gate(void)
{
    CHECK(pb_follow_log_change(PB_FOLLOW_NONE, PB_FOLLOW_BELOW_MIN));
    CHECK(pb_follow_log_change(PB_FOLLOW_BELOW_MIN, PB_FOLLOW_IN_RANGE));
    CHECK(pb_follow_log_change(PB_FOLLOW_BELOW_MIN, PB_FOLLOW_ABOVE_MAX_CLAMPED));
    CHECK(pb_follow_log_change(PB_FOLLOW_ABOVE_MAX_IGNORED, PB_FOLLOW_NONE));
    CHECK(!pb_follow_log_change(PB_FOLLOW_BELOW_MIN, PB_FOLLOW_BELOW_MIN));
    CHECK(!pb_follow_log_change(PB_FOLLOW_IN_RANGE, PB_FOLLOW_NO_TARGET));
    CHECK(!pb_follow_log_change(PB_FOLLOW_NONE, PB_FOLLOW_IN_RANGE));

    reset_fixture();
    pb_policy_load_params();
    // OFF: a printer target of 30 gives no follow status.
    pb_policy_set_env_target(20.0f, 100.0f, true, 30.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    CHECK(snapshot().follow_status == PB_FOLLOW_NONE);
    // AUTO: the next update reports it.
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    pb_policy_set_env_target(20.0f, 100.0f, true, 30.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 25.0f);
    CHECK(snapshot().follow_status == PB_FOLLOW_BELOW_MIN);
    // AUTO, printer disconnected: no follow status.
    pb_policy_set_env_target(0.0f, 0.0f, false, 30.0f, PB_SRC_TARGET_PRINTER_CHAMBER, NAN);
    CHECK(snapshot().follow_status == PB_FOLLOW_NONE);
}

// #72: a one-off manual run started while AUTO returns to AUTO "waiting" when it
// ends as a run (local timer completion OR the on-device On-button toggle-off),
// instead of dropping to idle.
static void test_manual_override_of_auto_reverts_on_run_end(void)
{
    // (a) local timed-run completion reverts to AUTO waiting.
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    uint32_t rev = snapshot().state_revision;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", rev, NULL) == PB_POLICY_OK);
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    pb_policy_tick();
    CHECK(snapshot().heater_output);

    fake_now_us += (int64_t)PB_POLICY_LOCAL_POWER_MAX_MS * 1000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);                 // reverted, not OFF
    CHECK(!snap.auto_engaged);                        // "waiting"
    CHECK(snap.auto_bed_threshold_c == 100.0f);       // re-armed from remembered AUTO
    CHECK(!snap.fault_latched);
    CHECK(snap.effective_target_c == 0.0f);           // waiting applies no heat

    // (b) on-device On-button toggle-off (stop the run) reverts to AUTO waiting.
    reset_fixture();
    pb_policy_load_params();                          // auto=60/bed100
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);
    CHECK(snapshot().mode == PB_MODE_AUTO);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);   // stop the run
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(!snap.auto_engaged);
}

// v3 `run.next_mode` reads params.auto_armed of the snapshot: in a Manual run it must
// be true exactly when the run goes back to AUTO at its end (resume_mode == AUTO).
static void test_auto_armed_tells_the_resume_of_a_run(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    CHECK(pb_policy_set_power_on_timed(
        45.0f, 1, DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    CHECK(snapshot().params.auto_armed);             // Manual over AUTO: AUTO comes back
    // Manual again keeps the resume.
    CHECK(pb_policy_set_power_on_timed(
        50.0f, 2, DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    CHECK(snapshot().params.auto_armed);
    // Dry cancels the resume.
    CHECK(pb_policy_start_drying(
        50.0f, 2, DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    CHECK(snapshot().mode == PB_MODE_DRYING);
    CHECK(!snapshot().params.auto_armed);
    // Manual from Dry (no AUTO before): no resume.
    CHECK(pb_policy_set_power_on_timed(
        45.0f, 1, DB_SOURCE_WEB, snapshot().state_revision) == PB_POLICY_OK);
    CHECK(!snapshot().params.auto_armed);

    // A button run from AUTO also comes back to AUTO.
    reset_fixture();
    pb_policy_load_params();
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    CHECK(snapshot().params.auto_armed);
}

// #72: an explicit OFF (off command OR the Power button) after a manual override
// stays OFF — only a run ending "as a run" reverts.
static void test_manual_override_explicit_off_stays_off(void)
{
    // off command:
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    uint32_t rev = snapshot().state_revision;
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_WEB, "u1", rev, &lease) == PB_POLICY_OK);
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    CHECK(snapshot().mode == PB_MODE_OFF);

    // front-panel Power button (master OFF), distinct from the On toggle:
    reset_fixture();
    pb_policy_load_params();
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);   // manual override of AUTO
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_SHORT);
    CHECK(snapshot().mode == PB_MODE_OFF);               // stays off, no revert
}

// #72: a manual run started from OFF (no prior AUTO) ends at OFF — no spurious
// revert. Also confirms the resume memory is RAM-only: after a reboot a fresh
// run cannot inherit a stale "resume AUTO".
static void test_manual_from_off_ends_off(void)
{
    reset_fixture();
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", 1, NULL) == PB_POLICY_OK);
    fake_now_us += (int64_t)PB_POLICY_LOCAL_POWER_MAX_MS * 1000 + 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_OFF);

    // Override AUTO (resume=AUTO in RAM), reboot, then a run from OFF must end OFF.
    reset_fixture();
    pb_policy_load_params();
    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);
    pb_policy_on_button(PB_BUTTON_ON, PB_BUTTON_SHORT);
    CHECK(snapshot().mode == PB_MODE_POWER_ON);
    CHECK(pb_policy_init() == ESP_OK);                   // reboot: resume memory gone
    pb_policy_load_params();
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_BUTTON, "panel", snapshot().state_revision, NULL)
        == PB_POLICY_OK);
    fake_now_us += (int64_t)PB_POLICY_LOCAL_POWER_MAX_MS * 1000 + 1;
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_OFF);              // not a stale revert to AUTO
}

// #72: a safety-driven forced OFF during a manual override (remote lease expiry)
// latches OFF+fault and never silently reverts to AUTO.
static void test_manual_override_safety_off_no_revert(void)
{
    reset_fixture();
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, 1) == PB_POLICY_OK);
    uint32_t rev = snapshot().state_revision;
    pb_policy_lease_t lease;
    CHECK(pb_policy_set_power_on(
        45.0f, DB_SOURCE_KLIPPER, "u1", rev, &lease) == PB_POLICY_OK);
    fake_now_us += (int64_t)heater_comms_timeout_ms * 1000 + 1;
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);                    // safety off, not AUTO
    CHECK(snap.fault_latched);
}

// --- Boot mode: what the device does after a reboot (Off, AUTO, or last) ------
// Like the power-on behavior of a smart plug or bulb (Hue, Tapo, Zigbee
// StartUpOnOff). Only AUTO can come back: a Manual or Dry run has a time limit
// that a person started, so it never restarts with nobody present. A latched
// fault or an inhibit always blocks the arm.

// Reboot the policy with the fake flash kept, then run the boot sequence of
// app_main: load the remembered parameters, then apply the boot mode.
static void reboot_and_apply_boot_mode(void)
{
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();
    pb_policy_apply_boot_mode(true);   // a clean reset (power-on, restart)
}

static void test_boot_mode_default_is_off(void)
{
    reset_fixture();
    pb_policy_load_params();
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.boot_mode == PB_BOOT_MODE_OFF);

    // AUTO was armed at the power loss, but the default boot mode is Off.
    CHECK(pb_policy_set_auto(55.0f, 90.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    reboot_and_apply_boot_mode();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_BOOT);
    CHECK(snap.effective_target_c == 0.0f);
}

static void test_boot_mode_auto_arms_auto_from_remembered_params(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(55.0f, 90.0f, true, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_set_mode_off(DB_SOURCE_WEB);    // OFF at the power loss
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_AUTO);

    reboot_and_apply_boot_mode();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(snap.source == DB_SOURCE_BOOT);
    CHECK(!snap.auto_engaged);                 // armed and waiting, no heat
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(snap.auto_bed_threshold_c == 90.0f);
    CHECK(snap.requested_target_c == 55.0f);
    CHECK(snap.params.auto_follow_bed);
    CHECK(!snap.lease_active);
    CHECK(snap.state_revision > 1);            // clients see the change
}

static void test_boot_mode_last_restores_only_armed_auto(void)
{
    // AUTO armed at the power loss -> AUTO.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 1);
    reboot_and_apply_boot_mode();
    CHECK(snapshot().mode == PB_MODE_AUTO);

    // AUTO turned off before the power loss -> Off.
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 0);
    reboot_and_apply_boot_mode();
    CHECK(snapshot().mode == PB_MODE_OFF);
}

static void test_boot_mode_last_never_restores_manual_or_dry(void)
{
    // Drying from AUTO: drying is not resumable, so AUTO is forgotten.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    CHECK(pb_policy_start_drying(50.0f, 3, DB_SOURCE_WEB,
                                 PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    reboot_and_apply_boot_mode();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(!snap.drying);

    // Manual from OFF -> Off after the reboot, never a Manual run.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_power_on(45.0f, DB_SOURCE_WEB, "tab",
                                 PB_POLICY_REVISION_ANY, NULL) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    reboot_and_apply_boot_mode();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_target_c == 0.0f);

    // Manual that overrides AUTO: the run would return to AUTO at its end
    // (#72), so the reboot returns to AUTO, never to the Manual run.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    CHECK(pb_policy_set_power_on(45.0f, DB_SOURCE_BUTTON, "panel",
                                 PB_POLICY_REVISION_ANY, NULL) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    reboot_and_apply_boot_mode();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(!snap.auto_engaged);
    CHECK(snap.effective_target_c == 0.0f);
}

static void test_boot_mode_blocked_by_fault_or_inhibit(void)
{
    // A safety trip in AUTO forgets AUTO (the trip forces OFF).
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 1);
    pb_heater_emergency_off("external trip");
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 0);

    // Boot mode AUTO with a fault latch restored from flash: stay OFF.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(!pb_policy_persist_pending());   // saved in the call
    heater_fault = true;
    reboot_and_apply_boot_mode();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_BOOT);

    // A restored fault latch, then a printer that asks for heat: no heat.
    pb_policy_set_env(110.0f, 110.0f, true, 60.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!heater_on);

    // The real order for an inhibit: the boot arms AUTO, then the control task
    // sets the inhibit (task watchdog), then its first tick forces OFF before
    // any heat, and AUTO is forgotten.
    heater_fault = false;
    reboot_and_apply_boot_mode();
    CHECK(snapshot().mode == PB_MODE_AUTO);
    heater_inhibited = true;
    pb_policy_set_env(110.0f, 110.0f, true, 60.0f, NAN);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!heater_on);
    CHECK(pb_policy_persist_pending());
    CHECK(!nvs_has("md_auto_on") || nvs_read("md_auto_on") == 0);
}

// The result of the boot mode, for the v3 state (C6): one code for each case.
static void test_boot_mode_result(void)
{
    // The test of the roadmap: boot mode AUTO with a latched fault.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    heater_fault = true;
    reboot_and_apply_boot_mode();
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_AUTO_BLOCKED_FAULT);

    // An inhibit is also a fault for pb_heater_is_faulted(): the inhibit wins.
    heater_fault = false;
    heater_inhibited = true;
    reboot_and_apply_boot_mode();
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_AUTO_BLOCKED_INHIBITED);
    heater_inhibited = false;

    reboot_and_apply_boot_mode();
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_AUTO_ARMED);

    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();
    pb_policy_apply_boot_mode(false);   // a crash, a watchdog or a brownout
    CHECK(snapshot().mode == PB_MODE_OFF);
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_AUTO_SKIPPED_UNCLEAN_RESET);

    // Boot mode off, and "last" with AUTO not armed at the power loss.
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_OFF) == PB_POLICY_OK);
    reboot_and_apply_boot_mode();
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_OFF);
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    reboot_and_apply_boot_mode();
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_OFF);

    // Before the boot mode runs, the result is off.
    CHECK(pb_policy_init() == ESP_OK);
    CHECK(snapshot().boot_mode_result == PB_V3_BOOT_MODE_RESULT_OFF);
}

// The purpose of the feature: after a power loss during a print, AUTO comes
// back and heats to the printer's chamber target.
static void test_boot_mode_auto_heats_when_the_printer_asks(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());

    reboot_and_apply_boot_mode();
    pb_policy_tick();                               // no printer data yet
    CHECK(snapshot().effective_target_c == 0.0f);
    pb_policy_set_env(110.0f, 110.0f, true, 55.0f, NAN);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 55.0f);
}

// The setup of the incident of 2026-12-04: a Prusa printer that reports its own
// chamber target (PrusaLink target_chamber). After a power loss in a print with
// boot mode last, AUTO comes back and follows the printer target.
static void test_boot_mode_last_follows_printer_chamber_after_power_loss(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, true, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_set_env_target(110.0f, 110.0f, true, 60.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 50.0f);
    pb_policy_tick();
    CHECK(snapshot().auto_engaged);
    CHECK(pb_policy_persist_pending());

    reboot_and_apply_boot_mode();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_AUTO);
    CHECK(snap.source == DB_SOURCE_BOOT);
    CHECK(snap.effective_target_c == 0.0f);         // waiting until the printer data
    pb_policy_set_env_target(110.0f, 110.0f, true, 60.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 31.0f);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.auto_engaged);
    CHECK(snap.effective_target_c == 60.0f);
    CHECK(snap.target_source == PB_TARGET_SOURCE_PRINTER_CHAMBER);

    // A printer target of 0 (no print) after the boot: no heat.
    pb_policy_set_env_target(25.0f, 0.0f, true, 0.0f, PB_SRC_TARGET_PRINTER_CHAMBER, 31.0f);
    pb_policy_tick();
    CHECK(snapshot().effective_target_c == 0.0f);
}

static void test_boot_mode_corrupt_value_is_off_and_set_rejects_unknown(void)
{
    reset_fixture();
    CHECK(nvs_set_u32(1, "md_boot", 7) == ESP_OK);
    CHECK(nvs_set_u32(1, "md_auto_on", 1) == ESP_OK);
    pb_policy_load_params();
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.boot_mode == PB_BOOT_MODE_OFF);
    pb_policy_apply_boot_mode(true);
    CHECK(snapshot().mode == PB_MODE_OFF);

    CHECK(pb_policy_set_boot_mode((pb_boot_mode_t)3) == PB_POLICY_INVALID);
    pb_boot_mode_t bm;
    CHECK(pb_policy_boot_mode_parse("last", &bm) && bm == PB_BOOT_MODE_LAST);
    CHECK(pb_policy_boot_mode_parse("auto", &bm) && bm == PB_BOOT_MODE_AUTO);
    CHECK(pb_policy_boot_mode_parse("off", &bm) && bm == PB_BOOT_MODE_OFF);
    CHECK(!pb_policy_boot_mode_parse("on", &bm));
    CHECK(!pb_policy_boot_mode_parse("", &bm));
    CHECK(strcmp(pb_policy_boot_mode_str(PB_BOOT_MODE_LAST), "last") == 0);
    CHECK(strcmp(pb_policy_boot_mode_str((pb_boot_mode_t)9), "off") == 0);
    pb_policy_get_params(&p);
    CHECK(p.boot_mode == PB_BOOT_MODE_OFF);
}

// The memory of armed AUTO must reach flash without an explicit persist call:
// a mode change wakes the persistence worker on the next tick.
#include "freertos/task.h"
static unsigned persist_wakes;
void stub_task_notify_hook(TaskHandle_t task) { (void)task; persist_wakes++; }

static void test_auto_memory_change_marks_params_dirty(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(!pb_policy_persist_pending());   // saved in the call
    // A safety trip changes the mode only inside the tick, with no command
    // path to wake the worker: the tick itself must wake it.
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    pb_heater_emergency_off("external trip");
    persist_wakes = 0;
    pb_policy_tick();
    CHECK(persist_wakes >= 1);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 0);
    heater_fault = false;

    pb_policy_on_button(PB_BUTTON_AUTO, PB_BUTTON_SHORT);   // arm from the panel
    CHECK(snapshot().mode == PB_MODE_AUTO);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 1);
    // A tick with no change of the AUTO memory writes nothing.
    unsigned before = nvs_writes;
    pb_policy_tick();
    CHECK(!pb_policy_persist_pending());
    CHECK(nvs_writes == before);

    // A write that fails keeps the params dirty. The tick must not wake the
    // worker again on each tick for the same value (2 Hz retries, log spam).
    nvs_write_fails = true;
    pb_policy_set_mode_off(DB_SOURCE_WEB);          // OFF does not wake the worker
    persist_wakes = 0;
    pb_policy_tick();
    CHECK(persist_wakes == 1);
    CHECK(pb_policy_persist_pending());             // the write fails
    for (int i = 0; i < 10; i++) { fake_now_us += 500000; pb_policy_tick(); }
    CHECK(persist_wakes == 1);
    // With no further change, the tick retries after the backoff (30 s). Else
    // flash keeps md_auto_on=1, and boot mode "last" re-arms AUTO after OFF.
    nvs_write_fails = false;
    fake_now_us += 30LL * 1000000;
    pb_policy_tick();
    CHECK(persist_wakes == 2);
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 0);
    // Nothing dirty now: no more wakes.
    fake_now_us += 60LL * 1000000;
    pb_policy_tick();
    CHECK(persist_wakes == 2);
}

// A crash, a watchdog reset or a brownout must not re-arm AUTO: if the cause
// stays, AUTO would heat, crash and re-arm for the whole print.
static void test_boot_mode_needs_a_clean_reset(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(!pb_policy_persist_pending());   // saved in the call
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();
    pb_policy_apply_boot_mode(false);
    CHECK(snapshot().mode == PB_MODE_OFF);
    CHECK(snapshot().source == DB_SOURCE_BOOT);
    // "last": AUTO was not armed after the unclean boot, so the device forgets
    // it, and a later power loss (a clean reset) does not arm AUTO.
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_LAST) == PB_POLICY_OK);
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(pb_policy_init() == ESP_OK);
    pb_policy_load_params();
    pb_policy_apply_boot_mode(false);
    CHECK(snapshot().mode == PB_MODE_OFF);
    pb_policy_tick();                      // wakes the worker for the change
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 0);
    reboot_and_apply_boot_mode();
    CHECK(snapshot().mode == PB_MODE_OFF);
}

// A failed save of the boot mode must fail the request, not report success
// while flash keeps the old value.
static void test_set_boot_mode_reports_a_failed_save(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_AUTO);   // saved in the call
    nvs_write_fails = true;
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_OFF) == PB_POLICY_PERSIST_FAILED);
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    CHECK(p.boot_mode == PB_BOOT_MODE_AUTO);            // RAM agrees with flash
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_AUTO);
    nvs_write_fails = false;
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_OFF) == PB_POLICY_OK);
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_OFF);
}

// A params pass that fails after some keys are in flash: if RAM then goes back
// to the old value of such a key, the next pass must still write it. Else the
// next boot reads another value than the API shows.
static void test_partial_failed_pass_is_repaired(void)
{
    reset_fixture();
    pb_policy_load_params();
    pb_policy_params_t p;
    pb_policy_get_params(&p);
    const float old_tgt = p.auto_target_c;
    CHECK(old_tgt != 55.0f);
    nvs_fail_key = "md_auto_on";
    CHECK(pb_policy_set_auto(55.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());          // md_auto_tgt lands, md_auto_on fails
    CHECK(nvs_read("md_auto_tgt") == 5500);
    CHECK(pb_policy_set_auto(old_tgt, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    nvs_fail_key = NULL;
    fake_now_us += 31LL * 1000000;
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_tgt") == (uint32_t)(old_tgt * 100.0f + 0.5f));
    CHECK(nvs_read("md_auto_on") == 1);
}

// The boot mode save writes only md_boot, so a failing other key does not
// fail it, and RAM, the API and flash agree.
static void test_boot_mode_save_needs_only_its_key(void)
{
    reset_fixture();
    pb_policy_load_params();
    nvs_fail_key = "md_auto_on";
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(pb_policy_get_boot_mode() == PB_BOOT_MODE_AUTO);
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_AUTO);
    nvs_fail_key = NULL;
}

// A stored target above a lowered maximum stays in flash ("a higher maximum
// later gives it back"). A failed write of another key must not change that.
static void test_failed_write_keeps_stored_values_above_max(void)
{
    reset_fixture();
    heater_max_target_c = 55.0f;
    CHECK(nvs_set_u32(1, "md_dry_tgt", 6500) == ESP_OK);  // clamped to 55 in RAM
    pb_policy_load_params();
    nvs_fail_key = "md_auto_on";
    CHECK(pb_policy_set_auto(50.0f, 100.0f, false, DB_SOURCE_WEB,
                             PB_POLICY_REVISION_ANY) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());          // fails on md_auto_on
    nvs_fail_key = NULL;
    fake_now_us += 31LL * 1000000;
    pb_policy_tick();
    CHECK(pb_policy_persist_pending());
    CHECK(nvs_read("md_auto_on") == 1);
    CHECK(!nvs_has("md_last"));                  // never written
    CHECK(nvs_read("md_dry_tgt") == 6500);       // the stored value stays
}

// REMOVE_FAILED: the new value is in flash. RAM and the API must show it.
static void test_boot_mode_save_remove_failed_counts_as_written(void)
{
    reset_fixture();
    pb_policy_load_params();
    nvs_remove_failed_key = "md_boot";
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_AUTO);
    CHECK(pb_policy_get_boot_mode() == PB_BOOT_MODE_AUTO);
    nvs_remove_failed_key = NULL;
}

// The same boot mode again must not report "saved" while a save is pending.
// The first call fails on md_boot itself, so flash keeps the old value AUTO.
static void test_same_boot_mode_again_saves_or_reports(void)
{
    reset_fixture();
    pb_policy_load_params();
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    nvs_fail_key = "md_boot";
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_OFF) == PB_POLICY_PERSIST_FAILED);
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_PERSIST_FAILED);
    // The person sends the shown value again. It still fails: report it.
    CHECK(pb_policy_get_boot_mode() == PB_BOOT_MODE_AUTO);
    nvs_fail_key = NULL;
    CHECK(pb_policy_set_boot_mode(PB_BOOT_MODE_AUTO) == PB_POLICY_OK);
    CHECK(nvs_read("md_boot") == PB_BOOT_MODE_AUTO);
}

// Only a power-on, a software restart (a person: OTA, settings) or the reset
// pin is clean. Panic, watchdogs, brownout, USB host resets and unknown
// causes are not.
static void test_reset_reason_rule(void)
{
    CHECK(pb_policy_reset_is_clean(ESP_RST_POWERON));
    CHECK(pb_policy_reset_is_clean(ESP_RST_SW));
    CHECK(pb_policy_reset_is_clean(ESP_RST_EXT));
    const esp_reset_reason_t unclean[] = {
        ESP_RST_UNKNOWN, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT,
        ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO,
        ESP_RST_USB, ESP_RST_JTAG, ESP_RST_EFUSE, ESP_RST_PWR_GLITCH,
        ESP_RST_CPU_LOCKUP,
    };
    for (size_t i = 0; i < sizeof unclean / sizeof unclean[0]; i++)
        CHECK(!pb_policy_reset_is_clean(unclean[i]));
}

// Fan only is a mode (the fan_only mode of a Home Assistant climate entity): the
// blower runs, the heater never heats, and "off" stops it. It replaces a heat mode.
// The automatic stop of a controller (the Klipper MQTT link drops, the printer
// powers off) ends heat, and leaves fan only and its blower alone.
static void test_end_heat_keeps_fan_only(void)
{
    reset_fixture();
    CHECK(pb_policy_set_power_on(50.0f, DB_SOURCE_WEB, "web", 1, NULL) == PB_POLICY_OK);
    pb_policy_end_heat(DB_SOURCE_WEB);
    CHECK(snapshot().mode == PB_MODE_OFF);
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    uint32_t rev = snapshot().state_revision;
    pb_policy_end_heat(DB_SOURCE_WEB);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_FAN_ONLY && snap.state_revision == rev);
    CHECK(snap.effective_fan_percent == 100);
    // Off has nothing to end: no new revision.
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    rev = snapshot().state_revision;
    pb_policy_end_heat(DB_SOURCE_WEB);
    CHECK(snapshot().state_revision == rev);
}

static void test_fan_only_mode(void)
{
    reset_fixture();
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_FAN_ONLY);
    CHECK(snap.source == DB_SOURCE_WEB);
    CHECK(snap.effective_target_c == 0.0f);
    CHECK(!snap.heater_demand);
    CHECK(snap.effective_fan_percent == 100);
    CHECK(snap.target_source == PB_TARGET_SOURCE_NONE);
    CHECK(strstr(all_evlog, "mode: off -> fan_only (web)\n") != NULL);
    CHECK(strcmp(pb_policy_mode_str(PB_MODE_FAN_ONLY), "fan_only") == 0);

    // The same command again changes nothing: no new revision.
    uint32_t rev = snap.state_revision;
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    CHECK(snapshot().state_revision == rev);

    // Off stops the blower (no heat ran, so no cool-down).
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_fan_percent == 0);
    CHECK(strstr(all_evlog, "mode: fan_only -> off (web)\n") != NULL);

    // Fan only replaces AUTO that heats, and the printer target never heats it.
    CHECK(pb_policy_set_auto(60.0f, 100.0f, false, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY)
          == PB_POLICY_OK);
    pb_policy_set_env(100.0f, 100.0f, true, 55.0f, NAN);
    pb_policy_tick();
    CHECK(snapshot().heater_demand);
    CHECK(pb_policy_set_fan_only(DB_SOURCE_KLIPPER) == PB_POLICY_OK);
    CHECK(heater_target == 0.0f);   // the command drops the target at once
    for (int i = 0; i < 4; i++) pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_FAN_ONLY);
    CHECK(!snap.auto_engaged);
    CHECK(heater_target == 0.0f && !heater_on);
    CHECK(snap.effective_fan_percent == 100);
    CHECK(!snap.params.auto_armed);   // the boot mode "last" does not arm AUTO again

    // A heat mode replaces fan only.
    CHECK(pb_policy_set_power_on_timed(50.0f, 2, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY)
          == PB_POLICY_OK);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_POWER_ON && snap.heater_demand);
    CHECK(snap.power_on_remaining_s > 0);
}

// The cool-down after heat continues in fan only and after off: no command stops
// the blower before the element is below the cool release temperature.
static void test_fan_only_and_off_keep_the_cool_down(void)
{
    reset_fixture();
    CHECK(pb_policy_set_power_on_timed(60.0f, 2, DB_SOURCE_WEB, PB_POLICY_REVISION_ANY)
          == PB_POLICY_OK);
    pb_policy_tick();
    ptc_c = 90.0f;
    chamber_c = 55.0f;

    // Fan only during the heat: the heat stops, the cool-down starts, the blower runs.
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_FAN_ONLY);
    CHECK(!snap.heater_demand);
    CHECK(snap.thermal_purge);
    CHECK(snap.effective_fan_percent == 100);

    // Off during the cool-down: the mode is off, the blower still runs.
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    pb_policy_tick();
    snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.thermal_purge);
    CHECK(snap.effective_fan_percent == 100);

    // Fan only again, then off again: the cool-down stays on each time.
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    pb_policy_tick();
    pb_policy_set_mode_off(DB_SOURCE_WEB);
    pb_policy_tick();
    CHECK(snapshot().thermal_purge && snapshot().effective_fan_percent == 100);

    // Below the cool release temperature (40 C): the cool-down ends, the blower stops.
    ptc_c = 35.0f;
    chamber_c = 30.0f;
    pb_policy_tick();
    snap = snapshot();
    CHECK(!snap.thermal_purge);
    CHECK(snap.effective_fan_percent == 0);
}

// Fan only has no heat path, so it is accepted with a latched fault, and the fault
// edge still forces the mode off.
static void test_fan_only_with_a_fault(void)
{
    reset_fixture();
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    pb_policy_tick();
    heater_fault = true;
    heater_reason = "ptc_overtemp";
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.effective_fan_percent == 100);   // the fault runs the blower
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    pb_policy_tick();
    CHECK(snapshot().mode == PB_MODE_FAN_ONLY);
    CHECK(heater_target == 0.0f);
}

// The Power button stops fan only, as it stops each other mode.
static void test_power_button_stops_fan_only(void)
{
    reset_fixture();
    CHECK(pb_policy_set_fan_only(DB_SOURCE_WEB) == PB_POLICY_OK);
    pb_policy_tick();
    pb_policy_on_button(PB_BUTTON_POWER, PB_BUTTON_SHORT);
    pb_policy_tick();
    pb_policy_snapshot_t snap = snapshot();
    CHECK(snap.mode == PB_MODE_OFF);
    CHECK(snap.source == DB_SOURCE_BUTTON);
    CHECK(snap.effective_fan_percent == 0);
}

int main(void)
{
    test_fan_only_mode();
    test_end_heat_keeps_fan_only();
    test_fan_only_and_off_keep_the_cool_down();
    test_fan_only_with_a_fault();
    test_power_button_stops_fan_only();
    test_event_log_mode_and_fault();
    test_boot_is_off();
    test_remote_lease_and_stale_revision();
    test_new_command_supersedes_old_lease_and_off_is_unconditional();
    test_lease_expiry_latches_watchdog_fault();
    test_web_lease_expiry_names_the_browser_tab();
    test_auto_requires_live_source();
    test_auto_explicit_off_zone_overrides_bed_preheat();
    test_klipper_helper_suppresses_auto();
    test_auto_source_zone_overrides_bed_threshold();
    test_auto_follows_printer_chamber_target();
    test_target_source_for_each_mode();
    test_set_env_target_carries_the_kind();
    test_follow_apply_range();
    test_auto_printer_target_uses_follow_range();
    test_follow_range_params();
    test_follow_fit();
    test_follow_range_follows_a_lower_max();
    test_follow_range_boot_clamp_is_persisted();
    test_follow_log_and_mode_gate();
    test_external_chamber_control_forwarding();
    test_auto_filtration_band_fan_only_not_cooldown();
    test_filtration_band_runs_outside_auto();
    test_drying_is_bounded_and_expires_off();
    test_runtime_limits_drive_auto_and_remote_lease();
    test_local_power_limit_expires_off_without_fault();
    test_snapshot_strings_are_bounded();
    test_external_fault_sync_off_and_clear();
    test_fault_clear_requires_current_revision();
    test_panel_leds_track_mode();
    test_params_default_and_load_never_arms();
    test_params_clamp_corrupt_values();
    test_params_load_respects_runtime_max();
    test_params_persist_only_changed_keys();
    test_params_persist_canonical_post_clamp_value();
    test_params_failed_write_stays_dirty_and_retries();
    test_params_survive_reboot_but_mode_does_not();
    test_button_short_toggles_modes();
    test_unbound_on_button_selects_local_duration();
    test_unbound_on_button_caps_at_24_hours();
    test_pending_unbound_click_is_cancelled_if_source_binds();
    test_power_button_cancels_pending_on_selection();
    test_button_duration_rejects_unsupported_hours();
    test_button_power_short_while_off_does_not_bump_revision();
    test_button_invalidates_remote_lease();
    test_remote_commands_wake_only_when_accepted();
    test_button_rejection_is_logged_without_wake();
    test_button_long_press_panic_off();
    test_button_power_long_clears_or_holds_fault();
    test_fault_clear_persist_failure_stays_latched();
    test_purge_decide_session_and_hysteresis();
    test_manual_override_of_auto_reverts_on_run_end();
    test_manual_override_explicit_off_stays_off();
    test_auto_armed_tells_the_resume_of_a_run();
    test_manual_from_off_ends_off();
    test_manual_override_safety_off_no_revert();
    test_timed_remote_power_on_uses_deadline_not_lease();
    test_timed_remote_power_on_rejects_bad_hours();
    test_power_on_remaining_time_by_kind();
    test_timed_remote_override_of_auto_reverts_at_deadline();
    test_boot_mode_default_is_off();
    test_boot_mode_auto_arms_auto_from_remembered_params();
    test_boot_mode_last_restores_only_armed_auto();
    test_boot_mode_last_never_restores_manual_or_dry();
    test_boot_mode_blocked_by_fault_or_inhibit();
    test_boot_mode_result();
    test_boot_mode_corrupt_value_is_off_and_set_rejects_unknown();
    test_auto_memory_change_marks_params_dirty();
    test_boot_mode_needs_a_clean_reset();
    test_set_boot_mode_reports_a_failed_save();
    test_partial_failed_pass_is_repaired();
    test_boot_mode_save_needs_only_its_key();
    test_boot_mode_save_remove_failed_counts_as_written();
    test_failed_write_keeps_stored_values_above_max();
    test_same_boot_mode_again_saves_or_reports();
    test_reset_reason_rule();
    test_boot_mode_auto_heats_when_the_printer_asks();
    test_boot_mode_last_follows_printer_chamber_after_power_loss();
    puts("pb_policy host tests: PASS");
    return 0;
}
