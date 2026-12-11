// SPDX-License-Identifier: MIT
// pb_httpd_internal — what pb_httpd.c shares with the v3 module (pb_api_v3.c).
// Not a public interface: only the files of this component include it.
#pragma once

#include "esp_err.h"
#include "esp_http_server.h"
#include "pb_api_v3_json.h"
#include "pb_auth.h"
#include "pb_metrics_fmt.h"

// The device ID ("dragonbreath-a060ac") and the random ID of this boot (32 hex
// digits). pb_httpd_register() sets both before it registers a route.
const char *pb_httpd_boot_id(void);

// Register the /api/v3 routes (pb_api_v3.c). pb_httpd_register() calls it after
// the v2 routes.
esp_err_t pb_api_v3_register(httpd_handle_t server);

// The fault code of the heater latch. An out-of-range code gives emergency. The
// v3 state and the metric dragonbreath_fault use it.
pb_v3_fault_code_t pb_api_v3_fault_code(void);

// The printer, from the source of the setup page (pb_api_v3.c). The v3 state
// and the metrics read it.
void pb_api_v3_printer(pb_v3_printer_t *out, bool klipper_helper_present);

// The auth check of the control token (the same check as v2). It counts a
// wrong token for the lockout.
pb_auth_result_t pb_httpd_auth_check(httpd_req_t *req);

// Read the body (at most the v2 limit, with the v2 time limits) and parse it.
// NULL if the body is empty, too long, slow or not JSON.
cJSON *pb_httpd_recv_json(httpd_req_t *req);

// One client limit for the event streams of v2 and v3. Take a slot before a
// stream starts. false: the limit is full. Give the slot back at the end.
bool pb_httpd_sse_slot_take(void);
void pb_httpd_sse_slot_give(void);

// True if the device is armed (a mode other than Off) or the relay is on. A
// device action (restart, boot-inactive, factory reset) is refused then.
bool pb_httpd_device_armed(void);

// The setting read_auth (NVS, cached in RAM). If it is on and a token is set,
// each read needs a session or the token.
bool pb_httpd_read_auth(void);
esp_err_t pb_httpd_set_read_auth(bool on);

// Check the token and start a session (pb_auth_login_decide). PB_AUTH_OK:
// cookie has the session ID (32 hex digits). PB_AUTH_MISSING: the request has
// no X-DragonBreath-Auth header (the CSRF gate). A wrong token counts for the
// lockout. PB_AUTH_TOKEN_REQUIRED: no token is set, so a session has no use.
pb_auth_result_t pb_httpd_login(httpd_req_t *req, const char *token,
                                char cookie[PB_AUTH_SESSION_ID_LEN * 2 + 1]);
// End the session of the cookie of the request, if it has one.
void pb_httpd_logout(httpd_req_t *req);

// An events handler calls it after it gave the socket to its stream task (metrics: 200).
void pb_httpd_stream_started(void);
// Copies of the series tables for /metrics (httpd task only).
void pb_httpd_http_stats(pb_metrics_http_t *out);
void pb_api_v3_command_stats(pb_metrics_commands_t *out);
