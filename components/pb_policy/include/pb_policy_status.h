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

// The control band of "holding": the chamber is at most this far below the
// target, or above it. The bang-bang drive turns the relay on 1 °C
// (PB_HEATER_HYSTERESIS_C) below the target, and the PID drive approaches the
// target slowly. Thus a chamber that holds its target stays in a 2 °C band, and
// the action does not flip between "heating" and "holding" at each relay cycle.
#define PB_POLICY_STATUS_HOLD_BAND_C 2.0f

typedef struct {
    pb_v3_action_t action;
    bool has_reason;              // false while the heater heats, holds or dries
    pb_v3_heat_reason_t reason;
} pb_policy_status_t;

pb_policy_status_t pb_policy_status(const pb_policy_snapshot_t *s,
                                    pb_v3_printer_state_t printer);

// The v3 code of a policy value.
pb_v3_mode_t pb_v3_mode_of(pb_mode_t mode);
pb_v3_target_source_t pb_v3_target_source_of(pb_target_source_t source);
pb_v3_follow_status_t pb_v3_follow_of(pb_follow_status_t follow);
