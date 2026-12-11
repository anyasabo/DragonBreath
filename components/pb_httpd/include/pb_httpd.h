// SPDX-License-Identifier: MIT
// pb_httpd — the DragonBreath HTTP API: the routes of API v3 (pb_api_v3.c,
// api/openapi.yaml) and GET /metrics (Prometheus text format, read-only).
// R3 of docs/ui-roadmap.md removed API v2 and the old page.
//
// CSRF / control gate: every mutating endpoint (the v3 writes and the portal's
// STA-mode writes) requires the custom header "X-DragonBreath-Auth".
// A cross-origin HTML form cannot set a custom header and we never enable CORS,
// so an ordinary drive-by page cannot command the heater or rewrite its Wi-Fi
// config. Read-only API routes stay open, unless read_auth is on. This is CSRF
// hardening for a trusted LAN, not transport security.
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

// Register a page: as pb_httpd_register_route(), but with no read gate of read_auth. The page
// has no data, and it must load to show the sign-in.
esp_err_t pb_httpd_register_page(httpd_handle_t server, const httpd_uri_t *uri);

// Run handler(req) and add the request to http_server_request_duration_seconds, with route
// as the http_route label (static storage) and the status code that the socket sent. The
// routes of pb_httpd_register_route() use it. db_portal.c gives it to dc_portal as run_route,
// so the built-in routes of dc_portal ("/", "/setup", the catch-all, /api/v1) are counted
// too. It adds no read gate and no body handling: the caller does them. Call it only on the
// httpd task.
esp_err_t pb_httpd_measure(httpd_req_t *req, const char *route,
                           esp_err_t (*handler)(httpd_req_t *req));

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

// Store the control token in NVS (NULL or "" erases it). A token must pass
// pb_auth_token_valid() (1-64 printable ASCII characters, no spaces).
esp_err_t pb_httpd_set_ctl_token(const char *token);

// Copy the configured control token into out ("" if none). For device-side use
// only: the served pages never contain the token. The dashboard asks the user
// for it and keeps it in the browser (localStorage).
void pb_httpd_ctl_token(char *out, size_t outsz);
