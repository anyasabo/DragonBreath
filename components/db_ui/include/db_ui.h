#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

// The web UI of web/ (roadmap R1). The routes have no read gate: the page has no data, and it
// must load to show the sign-in.

// Serve the page. db_portal.c gives it to dc_portal as serve_page: dc_portal then serves the
// page at "/", "/setup" and the catch-all GET route (the captive portal of the setup access
// point).
esp_err_t db_ui_page_get(httpd_req_t *req, void *ctx);

// Register GET /next (the address of the page before R1, for old links and bookmarks) and
// GET /classic (the old page of dc_ui, until R3 removes it).
esp_err_t db_ui_register(httpd_handle_t server);
