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
#include "pb_policy_status.h"

#define PB_API_V3_VERSION 3

// The printer, from the source (pb_api_v3_printer.h).
typedef struct {
    pb_v3_printer_state_t state;
    pb_v3_printer_source_t source;
    bool source_connected;
    float chamber_target_c;       // NAN: the printer sends no chamber target
    float chamber_c;              // NAN: the printer measures no chamber temperature
    float bed_target_c;           // NAN: not connected, or no bed
    char material[24];            // "": none
    bool klipper_helper_present;
} pb_v3_printer_t;

// Safety and the first-heat check (pb_heater). pb_api_v3.c fills it.
typedef struct {
    pb_v3_fault_code_t code;
    float limit_c;                // NAN: the code has no temperature limit
    uint32_t timeout_s;           // 0: the code has no timeout
    pb_v3_first_heat_state_t fh_state;
    pb_v3_first_heat_stored_t fh_stored;
    pb_v3_stock_hint_t fh_stock_hint;
    int32_t fh_ptc_rise_dc;       // the rises of the last first-heat check, tenths of a degree
    int32_t fh_chamber_rise_dc;
    float duty;                   // the duty of the control, 0..1 (pb_heater_get_telemetry())
    pb_v3_heater_constraint_t constraint;
} pb_v3_heater_t;

// Inputs of GET /api/v3/state.
typedef struct {
    const char *device_id;
    const char *boot_id;
    const char *firmware;
    float max_target_c;           // pb_heater_get_max_target_c()
    pb_policy_snapshot_t snap;
    pb_v3_printer_t printer;
    pb_v3_heater_t heater;
    pb_v3_reset_reason_t reset_reason;
    uint32_t uptime_s;
} pb_v3_state_in_t;

// Inputs of GET /api/v3/info.
typedef struct {
    const char *device_id;
    const char *firmware;
    bool release_build;           // a build of a vX.Y.Z tag (CMakeLists.txt)
    const char *update_repo;      // GitHub owner/repo of the releases
    bool ap_mode;                 // the setup access point serves the portal
    int rref_kohm;                // pb_ntc_rref_kohm()
    bool inactive_valid;          // the other OTA slot has an image
    const char *inactive_project;
    const char *inactive_version;
    const char *inactive_label;
} pb_v3_info_in_t;

cJSON *pb_v3_state_json(const pb_v3_state_in_t *in);
cJSON *pb_v3_info_json(const pb_v3_info_in_t *in);

// The response of a command: {request_id, state}. It takes state (from
// pb_v3_state_json). NULL if state is NULL or an allocation failed.
cJSON *pb_v3_command_response_json(const char *request_id, cJSON *state);

// An error: {error, request_id, state}. request_id and state can be NULL, then
// the document does not have them. It takes state. NULL if an allocation failed.
cJSON *pb_v3_error_json(pb_v3_error_code_t code, const char *request_id, cJSON *state);
