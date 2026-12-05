#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

// Register GET /next: the web UI of web/ (roadmap B7), until it replaces the old page (phase R).
// The route has no read gate: the page has no data, and it must load to show the sign-in.
esp_err_t db_ui_register(httpd_handle_t server);
