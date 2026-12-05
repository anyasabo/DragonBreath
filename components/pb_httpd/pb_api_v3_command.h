// SPDX-License-Identifier: MIT
// pb_api_v3_command — the body of POST /api/v3/command (api/openapi.yaml,
// CommandRequest).
//
// A pure parser: it reads a cJSON tree and fills a struct. It calls no getter
// and changes no state, so the host test (tests/pb_api_v3_command_host_test.c)
// covers each command and each error. pb_api_v3.c runs the command through the
// same pb_policy functions as v2, so v3 has the same safety checks.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cJSON.h"
#include "pb_api_v3_codes.h"   // generated from api/openapi.yaml
#include "pb_policy.h"

#define PB_V3_REQUEST_ID_MAX 64

typedef struct {
    char request_id[PB_V3_REQUEST_ID_MAX + 1];
    db_source_t source;                       // from actor.kind
    char actor_id[PB_POLICY_OWNER_LEN + 1];
    bool has_revision;
    uint32_t revision;                        // expected_revision, if has_revision
    pb_v3_command_name_t name;
    float target_c;                           // auto (with bed_preheat), heat, dry
    uint8_t hours;                            // heat, dry
    bool has_bed_preheat;                     // auto
    bool bed_preheat_enabled;
    bool filter_on;                           // filter
} pb_v3_command_t;

// Parse the body. Return true and fill *out, or return false: the error is
// invalid_command. A command that can start heat (auto, heat, dry) and
// clear_fault need expected_revision. off and filter do not: a stale client
// can always stop the heat.
bool pb_v3_command_parse(const cJSON *root, pb_v3_command_t *out);

// Some commands send no response from the replay cache: off and filter are
// idempotent and safe, so a retry runs them again.
static inline bool pb_v3_command_cacheable(pb_v3_command_name_t name)
{
    return name != PB_V3_COMMAND_NAME_OFF && name != PB_V3_COMMAND_NAME_FILTER;
}

// The v3 error code and the HTTP status of a policy result (not PB_POLICY_OK).
pb_v3_error_code_t pb_v3_policy_error(pb_policy_result_t r, const char **status);
