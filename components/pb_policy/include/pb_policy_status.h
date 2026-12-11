// SPDX-License-Identifier: MIT
// pb_policy_status — what the heater does now and why, in the codes of API v3
// (api/openapi.yaml, generated into pb_api_v3_codes.h). The v3 state, the
// metrics and the logs use these functions, so they always agree.
//
// Pure: each function reads only its arguments. tests/pb_policy_status_host_test.c
// covers each action and each reason.
#pragma once

#include "pb_api_v3_codes.h"   // generated (components/pb_api)
#include "pb_policy.h"

// "heating" and "holding" come from the controller (pb_heater_telemetry_t.holding):
// "heating" while it drives the element, "holding" while it keeps the element off
// at the target. Thus the action follows the heat cycles of the bang-bang drive:
// holding from the target down to 1 C below it (PB_HEATER_HYSTERESIS_C), then
// heating up to the target.

typedef struct {
    pb_v3_action_t action;
    bool has_reason;              // false while the heater heats, holds or dries
    pb_v3_heat_reason_t reason;
} pb_policy_status_t;

pb_policy_status_t pb_policy_status(const pb_policy_snapshot_t *s,
                                    pb_v3_printer_state_t printer);

// The temperature that the controller regulates on, and its source: the printer
// value (control_chamber_c) if it is finite, else the chamber sensor of the
// heater. The same source as pb_heater_pid_process_variable(). For the chamber
// sensor, the value is the smoothed reading of the snapshot: the controller uses
// the instantaneous reading, so the two can differ by a few tenths of a degree.
// NAN if the chamber sensor has no reading. The v3 state, the metrics and Home Assistant
// use it.
float pb_policy_regulation_c(const pb_policy_snapshot_t *s, pb_v3_regulation_source_t *source);

// The v3 code of a policy value.
pb_v3_mode_t pb_v3_mode_of(pb_mode_t mode);
pb_v3_target_source_t pb_v3_target_source_of(pb_target_source_t source);
pb_v3_follow_status_t pb_v3_follow_of(pb_follow_status_t follow);
