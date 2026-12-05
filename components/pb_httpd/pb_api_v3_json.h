// SPDX-License-Identifier: MIT
// pb_api_v3_json — the JSON documents of API v3 (api/openapi.yaml).
//
// Pure builders: each function takes a struct with all of its inputs and makes a
// cJSON tree. They call no getter, take no lock and do no I/O, so the host test
// (tests/pb_api_v3_host_test.c) builds each document from fixed inputs and checks
// it against the schema of api/openapi.yaml. pb_api_v3.c collects the inputs on
// the device.
//
// v3 sends codes, not sentences. Each code comes from a table that the build
// generates from api/openapi.yaml (pb_api_v3_codes.h), so the firmware cannot send
// a code that the document does not list.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cJSON.h"
#include "pb_api_v3_codes.h"   // generated from api/openapi.yaml (tools/gen_api_v3.py)
#include "pb_policy.h"

#define PB_API_V3_VERSION 3

// Inputs of GET /api/v3/state.
typedef struct {
    const char *device_id;
    const char *boot_id;
    const char *firmware;
    float max_target_c;           // pb_heater_get_max_target_c()
    pb_policy_snapshot_t snap;
} pb_v3_state_in_t;

// Inputs of GET /api/v3/info.
typedef struct {
    const char *device_id;
    const char *firmware;
    bool release_build;           // a build of a vX.Y.Z tag (CMakeLists.txt)
    const char *update_repo;      // GitHub owner/repo of the releases
    bool ap_mode;                 // the setup access point serves the portal
    bool inactive_valid;          // the other OTA slot has an image
    const char *inactive_project;
    const char *inactive_version;
    const char *inactive_label;
} pb_v3_info_in_t;

cJSON *pb_v3_state_json(const pb_v3_state_in_t *in);
cJSON *pb_v3_info_json(const pb_v3_info_in_t *in);

// The v3 code of a firmware value. pb_v3_mode_str() and the other generated
// functions give the string.
pb_v3_mode_t pb_v3_mode_of(pb_mode_t mode);
pb_v3_target_source_t pb_v3_target_source_of(pb_target_source_t source);
