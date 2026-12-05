// SPDX-License-Identifier: MIT
// pb_api_v3_device — GET /api/v3/logs and the device actions of /api/v3/device
// (api/openapi.yaml).
//
// Pure: host-tested in tests/pb_api_v3_host_test.c. pb_api_v3.c collects the
// inputs (the event ring, the clock, the policy) and runs the action.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"
#include "pb_api_v3_codes.h"   // generated from api/openapi.yaml

// Check a device action. true: run it. false: *status and *code tell the error.
// The rule of v2: no action while the device is armed (a mode other than Off,
// or the relay on). boot_inactive also needs no latch that a rollback can lose.
// factory_reset needs the confirmation.
bool pb_v3_device_check(pb_v3_device_action_t action, bool armed, bool rollback_can_lose_latch,
                        bool confirmed, const char **status, pb_v3_error_code_t *code);

// One entry of the event ring (dc_evlog): the uptime and the text.
typedef struct {
    uint32_t ms;
    const char *text;
} pb_v3_log_entry_t;

// The log document with the field names of the Elastic Common Schema (D26).
// e is in the order of dc_evlog_snapshot(): newest first. The document is
// oldest first, as the contract says.
// now_ms is the uptime now. wall_now_ms is the Unix time now in ms, or 0 if the
// clock is not set: then each @timestamp is null. NULL if an allocation failed.
cJSON *pb_v3_logs_json(const pb_v3_log_entry_t *e, size_t n, uint32_t now_ms,
                       int64_t wall_now_ms);
