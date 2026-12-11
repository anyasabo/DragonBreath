// SPDX-License-Identifier: MIT
// Host test of pb_policy_status(): each action and each reason of the v3 state.
#include "pb_policy_status.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int s_fail;

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); s_fail++; } } while (0)

static pb_policy_snapshot_t base(void)
{
    pb_policy_snapshot_t s = {0};
    s.mode = PB_MODE_OFF;
    s.source = DB_SOURCE_WEB;
    s.chamber_c = 25.0f;
    s.control_chamber_c = NAN;   // the heater regulates on its chamber sensor
    s.ptc_c = 25.0f;
    s.chamber_status = PB_NTC_OK;
    s.ptc_status = PB_NTC_OK;
    return s;
}

static void expect(const char *name, const pb_policy_snapshot_t *s, pb_v3_printer_state_t printer,
                   pb_v3_action_t action, const char *reason)
{
    pb_policy_status_t st = pb_policy_status(s, printer);
    const char *got_reason = st.has_reason ? pb_v3_heat_reason_str(st.reason) : "null";
    if (st.action != action || strcmp(got_reason, reason) != 0) {
        fprintf(stderr, "%s: got %s/%s, want %s/%s\n", name, pb_v3_action_str(st.action),
                got_reason, pb_v3_action_str(action), reason);
        s_fail++;
    }
}

int main(void)
{
    // The test of the roadmap (C4): mode Off, the printer prints with a target.
    pb_policy_snapshot_t s = base();
    s.follow_requested_c = 60.0f;
    expect("off_while_printing", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_OFF, "mode_off");

    // Off: a run that ended, the cooldown, the filter.
    s = base();
    s.source = DB_SOURCE_WATCHDOG;
    expect("run_ended", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_OFF, "run_ended");
    s = base();
    s.thermal_purge = true;
    s.effective_fan_percent = 100;
    expect("cooling_down", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_COOLING_DOWN, "mode_off");

    // Fan only: the blower runs with no heat. The cool-down after heat wins.
    s = base();
    s.mode = PB_MODE_FAN_ONLY;
    s.effective_fan_percent = 100;
    expect("fan_only", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_FILTERING, "mode_fan_only");
    s.thermal_purge = true;
    expect("fan_only_cooling_down", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_COOLING_DOWN,
           "mode_fan_only");

    // Heat: the action comes from the controller (pb_heater), not from a band of
    // the local chamber sensor. The device case: AUTO regulates on the printer
    // chamber value (56.1 C) against 55 C, the relay is off, and the local sensor
    // reads 51.0 C. That is "holding".
    s = base();
    s.mode = PB_MODE_AUTO;
    s.effective_target_c = 55.0f;
    s.heater_demand = true;
    s.chamber_c = 51.0f;
    s.control_chamber_c = 56.1f;
    s.heater_holding = true;
    expect("holding_on_the_printer_value", &s, PB_V3_PRINTER_STATE_PRINTING,
           PB_V3_ACTION_HOLDING, "null");
    pb_v3_regulation_source_t src;
    CHECK(pb_policy_regulation_c(&s, &src) == 56.1f && src == PB_V3_REGULATION_SOURCE_PRINTER);
    s.control_chamber_c = NAN;
    CHECK(pb_policy_regulation_c(&s, &src) == 51.0f && src == PB_V3_REGULATION_SOURCE_CHAMBER_SENSOR);
    s.control_chamber_c = 56.1f;
    // The controller drives the element: "heating", also far above the target
    // on the local sensor.
    s.heater_holding = false;
    s.chamber_c = 70.0f;
    expect("heating", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_HEATING, "null");
    // With no chamber value the controller still decides.
    s.chamber_status = PB_NTC_OPEN;
    s.chamber_c = NAN;
    expect("heating_no_sensor", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_HEATING, "null");

    // Dry.
    s = base();
    s.mode = PB_MODE_DRYING;
    s.drying = true;
    s.effective_target_c = 55.0f;
    s.heater_demand = true;
    s.chamber_c = 55.0f;
    expect("drying", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_DRYING, "null");
    // A Dry run at its target stays "drying": the run is the information.
    s.heater_holding = true;
    expect("drying_at_target", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_DRYING, "null");

    // A heat mode with no target (not a normal state).
    s = base();
    s.mode = PB_MODE_POWER_ON;
    expect("idle", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_IDLE, "run_ended");

    // AUTO armed: each reason of the wait.
    s = base();
    s.mode = PB_MODE_AUTO;
    s.moonraker_connected = true;
    expect("auto_no_print", &s, PB_V3_PRINTER_STATE_IDLE, PB_V3_ACTION_WAITING, "no_print");
    expect("auto_paused_no_target", &s, PB_V3_PRINTER_STATE_PAUSED, PB_V3_ACTION_WAITING, "no_printer_target");
    expect("auto_printing_no_target", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_WAITING, "no_printer_target");
    // The source does not tell if the printer prints (HA, Klipper MQTT, PrusaLink BUSY):
    // never "no_print", a state that the firmware does not know.
    expect("auto_unknown", &s, PB_V3_PRINTER_STATE_UNKNOWN, PB_V3_ACTION_WAITING, "no_target");
    expect("auto_offline", &s, PB_V3_PRINTER_STATE_OFFLINE, PB_V3_ACTION_WAITING, "printer_offline");
    expect("auto_not_configured", &s, PB_V3_PRINTER_STATE_NOT_CONFIGURED, PB_V3_ACTION_WAITING,
           "source_not_configured");
    s.target_source = PB_TARGET_SOURCE_PRINTER_CHAMBER;
    s.follow_status = PB_FOLLOW_BELOW_MIN;
    expect("auto_below_min", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_WAITING, "target_below_follow_min");
    s.follow_status = PB_FOLLOW_ABOVE_MAX_IGNORED;
    expect("auto_above_max", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_WAITING, "target_above_follow_max");
    s.follow_status = PB_FOLLOW_NO_TARGET;
    expect("auto_target_0", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_WAITING, "no_printer_target");
    s.klipper_helper_present = true;
    s.auto_blocked_by_helper = true;
    expect("auto_helper", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_WAITING, "klipper_helper_owns_heat");

    // AUTO heats, and AUTO filtration (no heat).
    s = base();
    s.mode = PB_MODE_AUTO;
    s.auto_engaged = true;
    s.heater_demand = true;
    s.effective_target_c = 60.0f;
    s.chamber_c = 40.0f;
    expect("auto_heating", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_HEATING, "null");
    s = base();
    s.mode = PB_MODE_AUTO;
    s.auto_filtering = true;
    s.effective_fan_percent = 100;
    expect("auto_filtering", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_FILTERING, "no_printer_target");

    // Safety wins over each mode.
    s = base();
    s.mode = PB_MODE_AUTO;
    s.fault_latched = true;
    s.effective_fan_percent = 100;
    expect("fault", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_FAULT, "fault_latched");
    s.inhibited = true;
    expect("inhibited", &s, PB_V3_PRINTER_STATE_PRINTING, PB_V3_ACTION_FAULT, "inhibited");

    // Each policy value has a v3 code.
    for (int m = PB_MODE_OFF; m <= PB_MODE_FAN_ONLY; m++)
        CHECK(pb_v3_mode_str(pb_v3_mode_of((pb_mode_t)m)) != NULL);
    CHECK(pb_v3_mode_of(PB_MODE_POWER_ON) == PB_V3_MODE_HEAT);
    CHECK(pb_v3_mode_of(PB_MODE_DRYING) == PB_V3_MODE_DRY);
    CHECK(pb_v3_mode_of(PB_MODE_FAN_ONLY) == PB_V3_MODE_FAN_ONLY);
    for (int f = PB_FOLLOW_NONE; f <= PB_FOLLOW_ABOVE_MAX_IGNORED; f++)
        for (int g = f + 1; g <= PB_FOLLOW_ABOVE_MAX_IGNORED; g++)
            CHECK(pb_v3_follow_of((pb_follow_status_t)f) != pb_v3_follow_of((pb_follow_status_t)g));

    // The action does not depend on the printer state: only the reason does. pb_ha
    // (pb_ha_fmt.c) publishes the action with no printer input, so this must stay true.
    for (int mode = PB_MODE_OFF; mode <= PB_MODE_FAN_ONLY; mode++)
        for (int bits = 0; bits < 64; bits++) {
            pb_policy_snapshot_t s = base();
            s.mode = (pb_mode_t)mode;
            s.heater_demand = bits & 1;
            s.fault_latched = bits & 2;
            s.inhibited = bits & 4;
            s.thermal_purge = bits & 8;
            s.auto_filtering = bits & 16;
            s.effective_target_c = (bits & 32) ? 60.0f : 0.0f;
            pb_v3_action_t want = pb_policy_status(&s, PB_V3_PRINTER_STATE_UNKNOWN).action;
            for (int p = 0; p < PB_V3_PRINTER_STATE__COUNT; p++)
                CHECK(pb_policy_status(&s, (pb_v3_printer_state_t)p).action == want);
        }

    if (s_fail) {
        fprintf(stderr, "pb_policy_status host test: %d failures\n", s_fail);
        return 1;
    }
    printf("pb_policy_status host test: PASS\n");
    return 0;
}
