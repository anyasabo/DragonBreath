// SPDX-License-Identifier: MIT
// pb_httpd — authoritative DragonBreath HTTP/JSON API v2.
//
//   GET  /api/v2/info
//   GET  /api/v2/state
//   GET  /api/v2/events       Server-Sent Events: state + telemetry snapshots
//   GET  /api/v2/health
//   POST /api/v2/command      revision-aware mode/control command
//   POST /api/v2/heartbeat    refresh exactly one device-issued lease
//   GET  /metrics             Prometheus text format (read-only, open)
//
// The alpha /status, /target, /heartbeat, and /reset contract is deliberately
// removed. Read-only requests have no control side effects. A remote POWER_ON
// session stays alive only when its exact device-issued lease is heartbeated.
//
// CSRF / control gate: every mutating endpoint (command, heartbeat, and
// the portal's STA-mode /save) requires the custom header "X-DragonBreath-Auth".
// A cross-origin HTML form cannot set a custom header and we never enable CORS,
// so an ordinary drive-by page cannot command the heater or rewrite its Wi-Fi
// config. Read-only API routes stay open. This is CSRF hardening for a
// trusted LAN, not transport security.
#pragma once
#include "esp_err.h"
#include "esp_http_server.h"
#include <stddef.h>
#include <stdbool.h>

#define PB_AUTH_HEADER "X-DragonBreath-Auth"

// Register DragonBreath's product API on the HTTP server owned by dc_portal.
// Device/boot identity is initialized here before any request can be served.
esp_err_t pb_httpd_register(httpd_handle_t server);

// The device ID ("dragonbreath-" and the last 3 bytes of the MAC address). It is empty
// until pb_httpd_register() runs. The v3 state and the mDNS TXT records (db_mdns.h) use it.
const char *pb_httpd_device_id(void);

// Register a product route. Use this function, not httpd_register_uri_handler().
// If the handler did not read all of the body, and the body is at most
// PB_HTTPD_BODY_MAX bytes, the wrapper reads the rest with the limits of a body read,
// so that the answer reaches the client. A larger body, a slow client or a closed
// socket gives ESP_FAIL: httpd then
// closes the socket. httpd itself discards a rest with no time limit, and a slow
// client stops the server. See pb_httpd_body_finish().
// The function keeps a copy of the route, so uri can be a local variable.
esp_err_t pb_httpd_register_route(httpd_handle_t server, const httpd_uri_t *uri);

// Read exactly len bytes of the request body into buf. Return false if the
// client closed the socket, stalled, or was too slow (see pb_httpd_body.h).
// Use this function for each body read, because pb_httpd_register_route()
// counts the bytes that it reads.
bool pb_httpd_read_body(httpd_req_t *req, char *buf, size_t len);

// True if the request carries a valid PB_AUTH_HEADER. If a control token is
// configured (NVS app_nvs/"ctl_token"), the header must equal it (constant-time
// compare); otherwise any non-empty value passes (presence-only CSRF gate).
// CONFIG_DB_REQUIRE_CONTROL_TOKEN: with no token, it passes only for a request
// that arrived on the setup AP while the Wi-Fi station is not associated. CONFIG_DB_AUTH_LOCKOUT: after
// repeated wrong tokens, it fails for a short time. See pb_auth.h.
bool pb_httpd_auth_ok(httpd_req_t *req);

// True if the request has the cookie of a live session (POST /api/v3/session).
bool pb_httpd_signed_in(httpd_req_t *req);

// Run the same check. On failure, send the API v2 error (403 auth_failed or
// token_required, 429 auth_locked) and return true. Then the handler must stop
// and return ESP_FAIL. The route wrapper reads a small unread body first, so that
// the client gets the answer, and httpd then closes the socket.
bool pb_httpd_auth_reject(httpd_req_t *req);

// Store the control token in NVS (NULL or "" erases it). A token must pass
// pb_auth_token_valid() (1-64 printable ASCII characters, no spaces).
esp_err_t pb_httpd_set_ctl_token(const char *token);

// Copy the configured control token into out ("" if none). For device-side use
// only: the served pages never contain the token. The dashboard asks the user
// for it and keeps it in the browser (localStorage).
void pb_httpd_ctl_token(char *out, size_t outsz);
