// SPDX-License-Identifier: MIT
// pb_policy_status — what the heater does now and why. See the header.
#include "pb_policy_status.h"

#include <math.h>

pb_v3_mode_t pb_v3_mode_of(pb_mode_t mode)
{
    switch (mode) {
    case PB_MODE_AUTO:     return PB_V3_MODE_AUTO;
    case PB_MODE_POWER_ON: return PB_V3_MODE_HEAT;
    case PB_MODE_DRYING:   return PB_V3_MODE_DRY;
    case PB_MODE_FAN_ONLY: return PB_V3_MODE_FAN_ONLY;
    case PB_MODE_OFF:
    default:               return PB_V3_MODE_OFF;
    }
}

pb_v3_target_source_t pb_v3_target_source_of(pb_target_source_t t)
{
    switch (t) {
    case PB_TARGET_SOURCE_MANUAL:          return PB_V3_TARGET_SOURCE_MANUAL;
    case PB_TARGET_SOURCE_DRYING:          return PB_V3_TARGET_SOURCE_DRYING;
    case PB_TARGET_SOURCE_FILAMENT_ZONE:   return PB_V3_TARGET_SOURCE_FILAMENT_ZONE;
    case PB_TARGET_SOURCE_PRINTER_CHAMBER: return PB_V3_TARGET_SOURCE_PRINTER_CHAMBER;
    case PB_TARGET_SOURCE_BED_PREHEAT:     return PB_V3_TARGET_SOURCE_BED_PREHEAT;
    case PB_TARGET_SOURCE_NONE:
    default:                               return PB_V3_TARGET_SOURCE_NONE;
    }
}

pb_v3_follow_status_t pb_v3_follow_of(pb_follow_status_t f)
{
    switch (f) {
    case PB_FOLLOW_NO_TARGET:         return PB_V3_FOLLOW_STATUS_NO_TARGET;
    case PB_FOLLOW_IN_RANGE:          return PB_V3_FOLLOW_STATUS_IN_RANGE;
    case PB_FOLLOW_BELOW_MIN:         return PB_V3_FOLLOW_STATUS_BELOW_MIN;
    case PB_FOLLOW_ABOVE_MAX_CLAMPED: return PB_V3_FOLLOW_STATUS_ABOVE_MAX_CLAMPED;
    case PB_FOLLOW_ABOVE_MAX_IGNORED: return PB_V3_FOLLOW_STATUS_ABOVE_MAX_IGNORED;
    case PB_FOLLOW_NONE:
    default:                          return PB_V3_FOLLOW_STATUS_NONE;
    }
}

// Why AUTO does not heat, in the order of the AUTO tick (pb_policy.c): the
// Klipper helper blocks AUTO first, then the source, then the printer target.
static pb_v3_heat_reason_t auto_reason(const pb_policy_snapshot_t *s, pb_v3_printer_state_t printer)
{
    if (s->klipper_helper_present || s->auto_blocked_by_helper)
        return PB_V3_HEAT_REASON_KLIPPER_HELPER_OWNS_HEAT;
    if (printer == PB_V3_PRINTER_STATE_NOT_CONFIGURED)
        return PB_V3_HEAT_REASON_SOURCE_NOT_CONFIGURED;
    if (printer == PB_V3_PRINTER_STATE_OFFLINE)
        return PB_V3_HEAT_REASON_PRINTER_OFFLINE;
    if (s->target_source == PB_TARGET_SOURCE_PRINTER_CHAMBER) {
        if (s->follow_status == PB_FOLLOW_BELOW_MIN)
            return PB_V3_HEAT_REASON_TARGET_BELOW_FOLLOW_MIN;
        if (s->follow_status == PB_FOLLOW_ABOVE_MAX_IGNORED)
            return PB_V3_HEAT_REASON_TARGET_ABOVE_FOLLOW_MAX;
    }
    if (printer == PB_V3_PRINTER_STATE_PRINTING || printer == PB_V3_PRINTER_STATE_PAUSED)
        return PB_V3_HEAT_REASON_NO_PRINTER_TARGET;
    // HA and Klipper MQTT do not send the print state, and PrusaLink BUSY or
    // ATTENTION is not a print state. "no_print" would be a guess.
    if (printer == PB_V3_PRINTER_STATE_UNKNOWN)
        return PB_V3_HEAT_REASON_NO_TARGET;
    return PB_V3_HEAT_REASON_NO_PRINT;
}

float pb_policy_regulation_c(const pb_policy_snapshot_t *s, pb_v3_regulation_source_t *source)
{
    bool printer = isfinite(s->control_chamber_c);
    if (source)
        *source = printer ? PB_V3_REGULATION_SOURCE_PRINTER : PB_V3_REGULATION_SOURCE_CHAMBER_SENSOR;
    if (printer) return s->control_chamber_c;
    return s->chamber_status == PB_NTC_OK ? s->chamber_c : NAN;
}

pb_policy_status_t pb_policy_status(const pb_policy_snapshot_t *s, pb_v3_printer_state_t printer)
{
    if (s->fault_latched || s->inhibited)
        return (pb_policy_status_t){
            .action = PB_V3_ACTION_FAULT,
            .has_reason = true,
            .reason = s->inhibited ? PB_V3_HEAT_REASON_INHIBITED : PB_V3_HEAT_REASON_FAULT_LATCHED,
        };

    if (s->heater_demand) {
        // The controller (pb_heater) tells if it drives the element, on the
        // temperature that it regulates on. A band of the local chamber sensor
        // was wrong when AUTO regulates on the printer chamber value.
        pb_v3_action_t action = PB_V3_ACTION_HEATING;
        if (s->mode == PB_MODE_DRYING)
            action = PB_V3_ACTION_DRYING;
        else if (s->heater_holding)
            action = PB_V3_ACTION_HOLDING;
        return (pb_policy_status_t){ .action = action };
    }

    pb_policy_status_t st = { .has_reason = true };
    switch (s->mode) {
    case PB_MODE_OFF:
        // The watchdog turns the mode off at the deadline of a run (and at the
        // end of a v2 lease).
        st.reason = s->source == DB_SOURCE_WATCHDOG ? PB_V3_HEAT_REASON_RUN_ENDED
                                                    : PB_V3_HEAT_REASON_MODE_OFF;
        st.action = PB_V3_ACTION_OFF;
        break;
    case PB_MODE_AUTO:
        st.reason = auto_reason(s, printer);
        st.action = PB_V3_ACTION_WAITING;
        break;
    case PB_MODE_FAN_ONLY:
        st.reason = PB_V3_HEAT_REASON_MODE_FAN_ONLY;
        st.action = PB_V3_ACTION_FILTERING;
        break;
    case PB_MODE_POWER_ON:
    case PB_MODE_DRYING:
    default:
        // A Manual or Dry run always has a target until its end. With no
        // target, the run ended and the policy did not change the mode yet.
        st.reason = PB_V3_HEAT_REASON_RUN_ENDED;
        st.action = PB_V3_ACTION_IDLE;
        break;
    }
    // The blower can run with no heat. That action wins over off, waiting and idle.
    // The cool-down after heat also wins over fan only: it tells that the blower
    // cannot stop yet.
    if (s->thermal_purge)
        st.action = PB_V3_ACTION_COOLING_DOWN;
    else if (s->auto_filtering)
        st.action = PB_V3_ACTION_FILTERING;
    return st;
}
