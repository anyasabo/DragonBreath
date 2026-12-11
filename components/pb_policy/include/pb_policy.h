// SPDX-License-Identifier: MIT
// pb_policy — the sole owner of DragonBreath control state.
//
// Network transports, the dashboard, Moonraker integration, and physical
// buttons submit commands here.  They never write pb_heater or pb_fan directly.
// The policy owns mode transitions, targets, controller leases, deadlines, and
// the canonical snapshot consumed by API v2.
#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_err.h"
#include "esp_system.h"
#include "pb_ntc.h"
#include "pb_buttons.h"
#include "dc_source.h"
#include "pb_api_v3_codes.h"

#define PB_POLICY_REVISION_ANY UINT32_MAX
#define PB_POLICY_LEASE_ID_LEN 32
#define PB_POLICY_OWNER_LEN    31

// Local POWER_ON is capped at 24 h; legacy single-press local control defaults
// to 12 h. Unbound front-panel On uses 6 h per tap, up to this maximum.
#define PB_POLICY_LOCAL_POWER_MAX_MS      (24U * 60U * 60U * 1000U)
#define PB_POLICY_LOCAL_POWER_DEFAULT_MS  (12U * 60U * 60U * 1000U)
#define PB_POLICY_ON_BUTTON_CLICK_MS     700U
// A remote timed POWER_ON (power_on with "hours") runs 1 to 24 whole hours.
#define PB_POLICY_POWER_ON_MAX_HOURS     24U

// True if v is a whole number of hours from 1 to PB_POLICY_POWER_ON_MAX_HOURS.
// The API uses it for the "hours" field of power_on.
static inline bool pb_policy_power_on_hours_valid(double v)
{
    return isfinite(v) && v >= 1.0 && v <= (double)PB_POLICY_POWER_ON_MAX_HOURS
        && floor(v) == v;
}

typedef enum {
    PB_MODE_OFF = 0,
    PB_MODE_POWER_ON,
    PB_MODE_AUTO,
    PB_MODE_DRYING,
    PB_MODE_FAN_ONLY,   // the blower alone, never heat (the fan_only mode of Home Assistant)
} pb_mode_t;

typedef enum {
    DB_SOURCE_BOOT = 0,
    DB_SOURCE_WEB,
    DB_SOURCE_KLIPPER,
    DB_SOURCE_BUTTON,
    DB_SOURCE_SAFETY,
    DB_SOURCE_WATCHDOG,
} db_source_t;

// What sets the chamber target that the control source gives to AUTO.
typedef enum {
    PB_SRC_TARGET_NONE = 0,         // no source target: bed preheat or idle
    PB_SRC_TARGET_FILAMENT_ZONE,    // the zone of the printing filament (0 = Off zone)
    PB_SRC_TARGET_PRINTER_CHAMBER,  // the printer's own chamber target (0 = no target)
} pb_src_target_t;

// Where the effective target of the current mode comes from (state JSON
// target.source).
typedef enum {
    PB_TARGET_SOURCE_NONE = 0,         // no heat target
    PB_TARGET_SOURCE_MANUAL,           // POWER_ON target
    PB_TARGET_SOURCE_DRYING,           // drying target
    PB_TARGET_SOURCE_FILAMENT_ZONE,    // AUTO: filament zone
    PB_TARGET_SOURCE_PRINTER_CHAMBER,  // AUTO: the printer's chamber target
    PB_TARGET_SOURCE_BED_PREHEAT,      // AUTO: bed preheat (params.auto_target_c)
} pb_target_source_t;

// The follow range for a printer chamber target (PB_SRC_TARGET_PRINTER_CHAMBER):
// a target below follow_min_c gives no heat, a target above follow_max_c heats to
// follow_max_c (clamp) or gives no heat (ignore). Persisted with the other params.
// The range can only reduce heat: follow_max_c never exceeds the heater maximum.
#define PB_POLICY_FOLLOW_LOWEST_C       30U   // the lowest target of a heat mode
#define PB_POLICY_FOLLOW_MIN_DEFAULT_C  40U
#define PB_POLICY_FOLLOW_MAX_DEFAULT_C  70U

typedef enum {
    PB_FOLLOW_NONE = 0,            // the target does not come from the printer chamber
    PB_FOLLOW_NO_TARGET,           // the printer target is 0 (no target, or no print)
    PB_FOLLOW_IN_RANGE,
    PB_FOLLOW_BELOW_MIN,           // no heat
    PB_FOLLOW_ABOVE_MAX_CLAMPED,   // heat to the maximum
    PB_FOLLOW_ABOVE_MAX_IGNORED,   // no heat
} pb_follow_status_t;

// True if min_c..max_c is a valid follow range for a heater maximum of
// heater_max_c: PB_POLICY_FOLLOW_LOWEST_C <= min_c <= max_c <= heater_max_c.
static inline bool pb_policy_follow_range_valid(uint32_t min_c, uint32_t max_c,
                                                float heater_max_c)
{
    return min_c >= PB_POLICY_FOLLOW_LOWEST_C && min_c <= max_c
        && (float)max_c <= heater_max_c;
}

// Fit a follow range under a heater maximum: max_c to at most the whole degrees
// of heater_max_c, min_c to at most max_c, both to at least
// PB_POLICY_FOLLOW_LOWEST_C. A 0 (not stored) becomes the default first.
static inline void pb_policy_follow_fit(uint8_t *min_c, uint8_t *max_c, float heater_max_c)
{
    unsigned ceiling = heater_max_c > 0.0f ? (unsigned)heater_max_c : 0U;
    unsigned mx = *max_c ? *max_c : PB_POLICY_FOLLOW_MAX_DEFAULT_C;
    if (mx > ceiling) mx = ceiling;
    if (mx < PB_POLICY_FOLLOW_LOWEST_C) mx = PB_POLICY_FOLLOW_LOWEST_C;
    unsigned mn = *min_c ? *min_c : PB_POLICY_FOLLOW_MIN_DEFAULT_C;
    if (mn > mx) mn = mx;
    if (mn < PB_POLICY_FOLLOW_LOWEST_C) mn = PB_POLICY_FOLLOW_LOWEST_C;
    *max_c = (uint8_t)mx;
    *min_c = (uint8_t)mn;
}

// True if a change from `old` to `now` must give one log line: a change into,
// out of, or between the warning statuses (below_min, above_max_*).
bool pb_follow_log_change(pb_follow_status_t old, pb_follow_status_t now);

// Apply the follow range to a printer chamber target (pure, host-tested).
// Returns the target to heat to (0 = no heat) and sets *status.
float pb_follow_apply(float printer_c, float min_c, float max_c, bool ignore_above,
                      pb_follow_status_t *status);
const char *pb_follow_status_str(pb_follow_status_t status);

typedef enum {
    PB_POLICY_OK = 0,
    PB_POLICY_INVALID,
    PB_POLICY_REVISION_CONFLICT,
    PB_POLICY_FAULT_LATCHED,
    PB_POLICY_INHIBITED,
    PB_POLICY_STALE_LEASE,
    PB_POLICY_PERSIST_FAILED,   // action succeeded in RAM path but NVS persist failed -> HTTP 500
    PB_POLICY_BUSY,             // rejected: the On button selects a run length only while unbound
} pb_policy_result_t;

typedef struct {
    char id[PB_POLICY_LEASE_ID_LEN + 1];
} pb_policy_lease_t;

// What the device does after a reboot, like the power-on behavior of a smart
// plug (Hue, Tapo, Zigbee StartUpOnOff). Only AUTO can come back: a Manual or
// Dry run has a time limit that a person started, so it never restarts with
// nobody present. A fault latch restored from flash blocks the arm. An inhibit
// (task watchdog) is set only after the boot apply, by the control task: its
// first tick then forces OFF before any heat, as for any other fault.
typedef enum {
    PB_BOOT_MODE_OFF = 0,    // always boot OFF (default)
    PB_BOOT_MODE_AUTO = 1,   // always arm AUTO at boot
    PB_BOOT_MODE_LAST = 2,   // arm AUTO only if AUTO was armed at the power loss
} pb_boot_mode_t;

// Remembered mode parameters: the values a mode is re-armed with when the
// caller does not supply its own (front-panel buttons) and the values the UI
// pre-fills from.  These are the ONLY policy state that survives a reboot --
// never a target, deadline, heating flag, or lease.  The one mode memory is
// auto_armed, and only pb_policy_apply_boot_mode() reads it.  See
// pb_policy_load_params(). Target parameters are clamped to the heater's live
// runtime-configured maximum when loaded.
typedef struct {
    float manual_target_c;        // last accepted POWER_ON target
    float auto_target_c;          // last accepted AUTO target
    float auto_bed_threshold_c;   // last accepted AUTO bed threshold
    float dry_target_c;           // last accepted drying target
    uint8_t dry_hours;            // last accepted drying duration
    float filter_temp_c;          // AUTO fan-only band: blower runs alone at bed>=this
    bool filter_auto_enable;      // enable the AUTO fan-only (filtration) band
    bool auto_follow_bed;         // preheat from printer bed setpoint before filament is reported
    uint8_t follow_min_c;         // follow range of a printer chamber target (°C)
    uint8_t follow_max_c;
    bool follow_ignore_above;     // above follow_max_c: false = clamp, true = no heat
    pb_boot_mode_t boot_mode;     // what the device does after a reboot
    bool auto_armed;              // AUTO was armed (or is the resume mode of a
                                  // Manual override) at the last mode change;
                                  // read by PB_BOOT_MODE_LAST
} pb_policy_params_t;

typedef struct {
    uint32_t state_revision;
    pb_mode_t mode;
    db_source_t source;

    float requested_target_c;
    float effective_target_c;
    pb_target_source_t target_source;
    pb_follow_status_t follow_status;   // NONE unless target_source is PRINTER_CHAMBER
    float follow_requested_c;           // the printer's chamber target
    float follow_applied_c;             // after the follow range (0 = no heat)
    bool heater_demand;
    bool heater_output;
    // The controller keeps the element off because the regulation temperature is
    // at the target (pb_heater_telemetry_t.holding). The v3 action "holding".
    bool heater_holding;
    // The printer chamber value that the heater regulates on (AUTO with a
    // connected source). NAN: the heater regulates on its own chamber sensor.
    float control_chamber_c;

    uint8_t effective_fan_percent;
    bool thermal_purge;

    float chamber_c;
    float ptc_c;
    pb_ntc_status_t chamber_status;
    pb_ntc_status_t ptc_status;

    bool moonraker_connected;
    float bed_c;          // measured printer bed temperature (display)
    float bed_target_c;   // commanded printer bed setpoint (AUTO/filter trigger)
    bool auto_engaged;
    bool auto_filtering;          // AUTO fan-only band active (blower on, no heat)
    bool klipper_helper_present;  // the Klipper [dragonbreath] helper is installed on
                                  // Moonraker (an active controller) — regardless of mode
    bool auto_blocked_by_helper;  // AUTO is armed but held off because the Klipper
                                  // [dragonbreath] helper is the active controller
    float auto_bed_threshold_c;
    float source_target_c;        // filament-zone target from the control source; 0 = none
    pb_policy_params_t params;

    bool drying;
    uint32_t drying_remaining_s;
    uint32_t power_on_remaining_s;   // time to the POWER_ON deadline; 0 = no deadline
                                     // (not POWER_ON, or a lease run)

    bool lease_active;
    char lease_id[PB_POLICY_LEASE_ID_LEN + 1];
    char lease_owner[PB_POLICY_OWNER_LEN + 1];
    uint32_t lease_expires_ms;

    bool fault_latched;
    bool inhibited;
    char fault_reason[64];

    pb_v3_boot_mode_result_t boot_mode_result;   // what the boot mode did at this boot
} pb_policy_snapshot_t;

esp_err_t pb_policy_init(void);

// Cache the persisted controller selection at boot. It only changes after the
// setup UI requests a restart, so policy/button paths need no NVS reads.
void pb_policy_set_control_source(dc_ctl_source_t source);

// Load the remembered mode parameters from NVS (namespace app_nvs) and start the
// persistence worker.  MUST be called AFTER nvs_init() -- pb_policy_init() only
// installs conservative defaults, since NVS is not up that early.  Values are
// clamped on read, and loading NEVER changes the mode or arms a target. Only
// pb_policy_apply_boot_mode() can arm AUTO after the load.
void pb_policy_load_params(void);

void pb_policy_get_params(pb_policy_params_t *out);

// Apply the persisted boot mode once, after pb_policy_load_params() and
// pb_heater_load_fault(), and before the control task starts. It arms AUTO from
// the remembered AUTO parameters (waiting, no heat until AUTO engages) when the
// boot mode asks for it and no fault is latched. Else the device stays OFF.
// A safety trip in AUTO (including an inhibit on the first tick) forgets AUTO,
// so with PB_BOOT_MODE_LAST the next boot stays OFF until a person arms AUTO.
// clean_reset: the caller gives true only for a power-on, a software restart or
// the reset pin. After a panic, a watchdog reset or a brownout the device stays
// OFF: if the cause stays, AUTO would heat, crash and re-arm in a loop.
void pb_policy_apply_boot_mode(bool clean_reset);

// The rule for clean_reset: true only for ESP_RST_POWERON, ESP_RST_SW (an
// action of a person: OTA, settings, factory reset) and ESP_RST_EXT. Every
// other reason (panic, watchdogs, brownout, USB host reset, unknown) is false.
bool pb_policy_reset_is_clean(esp_reset_reason_t reason);

// Set and save the boot mode in the call (not in the background worker), so a
// failed save is reported. Returns PB_POLICY_INVALID for an unknown value and
// PB_POLICY_PERSIST_FAILED if the save fails. Then RAM keeps the old value.
pb_policy_result_t pb_policy_set_boot_mode(pb_boot_mode_t mode);
pb_boot_mode_t pb_policy_get_boot_mode(void);
// Wire names "off", "auto", "last". parse returns false for any other text.
// Inline, so that the host test of the /settings parser needs no pb_policy.c.
static inline const char *pb_policy_boot_mode_str(pb_boot_mode_t mode)
{
    switch (mode) {
    case PB_BOOT_MODE_AUTO: return "auto";
    case PB_BOOT_MODE_LAST: return "last";
    case PB_BOOT_MODE_OFF:
    default:                return "off";
    }
}

static inline bool pb_policy_boot_mode_parse(const char *s, pb_boot_mode_t *out)
{
    if (!s || !out) return false;
    if (strcmp(s, "off") == 0)  { *out = PB_BOOT_MODE_OFF;  return true; }
    if (strcmp(s, "auto") == 0) { *out = PB_BOOT_MODE_AUTO; return true; }
    if (strcmp(s, "last") == 0) { *out = PB_BOOT_MODE_LAST; return true; }
    return false;
}

// Write any pending parameter change to NVS.  Returns true if a commit was
// attempted.  The persistence worker calls this in a loop; it is exposed so the
// host test can drive persistence synchronously without a scheduler.
bool pb_policy_persist_pending(void);

// Remote WEB/KLIPPER POWER_ON commands receive a device-issued lease.  A lease
// is RAM-only, changes on every accepted heat command, and is invalidated by
// OFF, another mode command, safety/watchdog action, or reboot.
pb_policy_result_t pb_policy_set_power_on(
    float target_c,
    db_source_t source,
    const char *owner,
    uint32_t expected_revision,
    pb_policy_lease_t *lease_out);

// Remote POWER_ON with a device deadline instead of a lease: the run needs no
// heartbeat and ends after `hours` (1..PB_POLICY_POWER_ON_MAX_HOURS) exactly as a
// front-panel run ends (OFF, or back to AUTO if it replaced AUTO). Any other
// command, OFF, a safety trip or a reboot also ends it.
pb_policy_result_t pb_policy_set_power_on_timed(
    float target_c,
    uint8_t hours,
    db_source_t source,
    uint32_t expected_revision);

// Front-panel On selection for an unbound device. Duration is restricted to
// the supported 6-hour steps (6, 12, 18, or 24 hours).
pb_policy_result_t pb_policy_set_button_power_on(
    float target_c, uint8_t hours, uint32_t expected_revision);

pb_policy_result_t pb_policy_set_auto(
    float target_c,
    float bed_threshold_c,
    bool follow_bed,
    db_source_t source,
    uint32_t expected_revision);

pb_policy_result_t pb_policy_start_drying(
    float target_c,
    uint8_t hours,
    db_source_t source,
    uint32_t expected_revision);

// OFF is deliberately unconditional: stale state must never prevent a caller
// from making the device safer.
void pb_policy_set_mode_off(db_source_t source);

// The automatic stop of a controller link (Klipper MQTT: the link drops, the
// lease ends, the printer powers off): OFF only if a heat mode (AUTO, Manual,
// Dry) is on. Fan only and OFF stay, with no new revision: they have no heat,
// and a person started fan only for the air. An explicit `off` command uses
// pb_policy_set_mode_off().
void pb_policy_end_heat(db_source_t source);
void pb_policy_stop_drying(db_source_t source);

// Mode FAN_ONLY: the blower runs and the heater never heats. It replaces the
// current mode, as each mode command does, and OFF ends it. It has no heat path,
// so it needs no revision and is accepted also with a latched fault (a fault edge
// still forces OFF). It has no deadline and does not survive a reboot.
// The cool-down after heat (pb_purge_decide) does not depend on the mode: during
// a cool-down this command changes the mode and the blower keeps running. No
// command ends the cool-down early. Already FAN_ONLY: no change, no new revision.
pb_policy_result_t pb_policy_set_fan_only(db_source_t source);

// AUTO fan-only filtration band (persisted): when enabled, AUTO runs the blower
// alone once the printer bed reaches filter_temp_c, before the heater engages at
// the (higher) auto bed threshold — mirroring the stock Panda's filtration band.
// Fan-only, so it never adds heat. Persists across reboot (a config setting).
#define PB_POLICY_FILTER_TEMP_MIN_C  20.0f
#define PB_POLICY_FILTER_TEMP_MAX_C  60.0f
#define PB_DEFAULT_FILTER_TEMP_C    30.0f
#define PB_DEFAULT_FILTER_AUTO_EN   false   // opt-in (diverges from stock, which
                                            // filters by default) — see OEM_PARITY.md
pb_policy_result_t pb_policy_set_filter_config(float filter_temp_c, bool enable);
float pb_policy_get_filter_temp_c(void);
bool  pb_policy_get_filter_auto_enable(void);

// Update printer environment used by AUTO.  This is observer input, not a
// control command, and therefore never creates or refreshes a control lease.
// Feed the printer environment for AUTO. bed_c is the measured bed temperature
// (display); bed_target_c is the commanded bed SETPOINT, which is what AUTO and the
// fan-only filtration band trigger on — heat/airflow engage as soon as the print
// COMMANDS a bed >= threshold, not when the bed physically reaches it (stock
// parity). Pass bed_target_c = 0 when unknown/disconnected.
//
// src_target_c is an optional source-requested chamber target (e.g. a Bambu filament
// zone while a print is active): when > 0 in AUTO mode it engages heat to that target
// directly, overriding the configured AUTO target and bypassing the bed threshold
// ("zone wins"). Pass 0 for the normal bed-threshold AUTO behaviour.
//
// chamber_src_c is an optional printer-reported chamber temperature. Pass NAN
// when unavailable. While the source is live, policy supplies a finite value to
// pb_heater for set-point regulation; the local chamber NTC and PTC remain
// authoritative for safety.
void pb_policy_set_env(
    float bed_c,
    float bed_target_c,
    bool source_connected,
    float src_target_c,
    float chamber_src_c
);

// Set true when the active filament resolves to a configured zone. This separate
// flag preserves an explicit Off (0 °C) zone, which must override bed preheat.
void pb_policy_set_source_zone_available(bool available);

// Set the follow range of a printer chamber target. Checks
// pb_policy_follow_range_valid() against the live heater maximum, else returns
// PB_POLICY_INVALID and changes nothing. Persists; never changes the mode.
pb_policy_result_t pb_policy_set_follow_range(uint8_t min_c, uint8_t max_c,
                                              bool ignore_above);

// Call after the heater maximum changes. Pulls the stored follow range down to
// the new maximum (pb_policy_follow_fit) and persists it, so the stored, reported
// and applied ranges agree. A higher maximum never raises the range.
void pb_policy_follow_fit_to_max(float heater_max_c);

// pb_policy_set_env() with the kind of src_target_c, in one locked update, so a
// snapshot never shows a target with the kind of the previous call.
// pb_policy_set_env() itself uses FILAMENT_ZONE if src_target_c > 0, else NONE.
// Each kind other than NONE replaces the bed preheat, also with a target of 0.
// PRINTER_CHAMBER: the printer reports its own chamber target (for example
// PrusaLink target_chamber), so AUTO follows the printer, not the zone table.
void pb_policy_set_env_target(
    float bed_c,
    float bed_target_c,
    bool source_connected,
    float src_target_c,
    pb_src_target_t src_kind,
    float chamber_src_c
);

// Report whether the Klipper `[dragonbreath]` helper is present on the printer's
// Moonraker (dc_moonraker's db_present). The helper is itself a manual chamber
// controller, so when it is installed AUTO must not also drive the heater — two
// controllers cannot own the target. While present, AUTO stays armed but never
// engages (surfaced as auto_blocked_by_helper), and the helper's commands own the
// chamber. Observer input only: never creates/refreshes a lease or changes mode.
// Pass false for every non-Klipper source (no helper concept applies).
void pb_policy_set_klipper_helper(bool present);

// Refresh exactly the active lease.  A stale/superseded lease cannot keep heat
// alive.
pb_policy_result_t pb_policy_heartbeat(const pb_policy_lease_t *lease);

// Clearing a fault changes authoritative state and therefore requires the
// caller's observed revision. Unlike OFF, stale state must not clear a newer
// fault or safety transition.
pb_policy_result_t pb_policy_clear_fault(
    db_source_t source,
    uint32_t expected_revision);

// Periodic control tick (call at ~1-2 Hz).  Computes the effective target,
// applies the heater/fan outputs, enforces deadlines, and synchronizes safety
// trips back into the authoritative state.
void pb_policy_tick(void);

// Pure, session-gated residual-heat purge decision (exposed for host testing).
// Returns whether the cooldown fan should run and updates *heated_this_session.
// It purges only after heat ran this session (never on temperature alone), with
// hysteresis around the user-configurable "cool down to" temperature `release_c`:
// engage at >= release_c + PB_PURGE_HYSTERESIS_C on either sensor, release only
// once BOTH are known below release_c.
bool pb_purge_decide(bool heat, bool *heated_this_session,
                     bool chamber_ok, float chamber_c,
                     bool ptc_ok, float ptc_c, bool prev_cooldown,
                     float release_c);

// Front-panel button handler.  Short presses toggle the button's labeled mode
// (re-arming from the remembered parameters); a 2 s long press latches a
// "panic-off", except a long press on Power while faulted attempts a fault
// clear.  Every button action is source=BUTTON, invalidates the remote lease,
// and bumps the revision -- so a physical action always wins over stale remote
// ownership.  Runs on the button task; must not be called holding any policy
// lock.
void pb_policy_on_button(pb_button_id_t id, pb_button_event_t ev);

// Latch heater + policy OFF from any task and attribute it to `source`.  Unlike
// the tick's generic safety sync, this stamps the transition itself (so a button
// panic-off reports source=BUTTON, not SAFETY) and invalidates the lease
// immediately.  The registered wake callback fires afterward so the control task
// drops the SSR without waiting for the next periodic tick.
void pb_policy_request_panic_off(db_source_t source, const char *reason);

// Callback invoked (outside any policy lock) whenever an accepted control
// command or safety transition needs the control task to run a tick promptly.
// Keep it ISR-light: a single task notification. Optional; if unset, the change
// is picked up on the next periodic tick.
typedef void (*pb_policy_wake_fn)(void);
void pb_policy_set_wake_cb(pb_policy_wake_fn fn);

void pb_policy_get_snapshot(pb_policy_snapshot_t *out);
pb_mode_t pb_policy_get_mode(void);
const char *pb_policy_mode_str(pb_mode_t mode);
const char *pb_policy_source_str(db_source_t source);
const char *pb_policy_target_source_str(pb_target_source_t source);
const char *pb_policy_result_str(pb_policy_result_t result);
