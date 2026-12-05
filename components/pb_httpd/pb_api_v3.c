// SPDX-License-Identifier: MIT
// pb_api_v3 — the handlers of /api/v3 (api/openapi.yaml).
//
// The route table comes from the document (tools/gen_api_v3.py writes
// pb_api_v3_routes.h): each operation is a route, and its handler is
// pb_v3_ + the operationId in snake case. This file defines the handlers. It
// collects the inputs and calls the pure builders of pb_api_v3_json.c.
// It does not change the v2 handlers of pb_httpd.c: both call the same policy.
#include "pb_api_v3_json.h"
#include "pb_api_v3_printer.h"
#include "pb_api_v3_routes.h"   // generated
#include "pb_httpd.h"
#include "pb_httpd_internal.h"
#include "pb_heater.h"
#include "pb_policy.h"
#include "dc_wifi.h"
#include "db_klipper_mqtt.h"
#include "pb_ha.h"

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

#include <stdio.h>

// The top CMakeLists.txt defines both: DB_BUILD_RELEASE is 1 for a build of a
// vX.Y.Z tag, DB_UPDATE_REPO is a CMake cache value.
#if !defined(DB_BUILD_RELEASE) || !defined(DB_UPDATE_REPO)
#error "DB_BUILD_RELEASE and DB_UPDATE_REPO come from CMakeLists.txt"
#endif

static const char *TAG = "pb_api_v3";

// The headers of each v3 response: the body is the live state, so no cache
// keeps it, and a browser never reads JSON as another type.
static void v3_headers(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
}

// An error body: {"error": CODE}. A static text, so it needs no heap.
static esp_err_t v3_error(httpd_req_t *req, const char *status, pb_v3_error_code_t code)
{
    char body[48];
    snprintf(body, sizeof body, "{\"error\":\"%s\"}", pb_v3_error_code_str(code));
    httpd_resp_set_status(req, status);
    v3_headers(req);
    return httpd_resp_sendstr(req, body);
}

// Send a document and free it. NULL (the builder had no memory) gives 500
// "internal": never a part of a document.
static esp_err_t v3_send(httpd_req_t *req, cJSON *o)
{
    char *out = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    if (!out) {
        ESP_LOGW(TAG, "%s: no memory for the response", req->uri);
        return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    }
    v3_headers(req);
    esp_err_t r = httpd_resp_sendstr(req, out);
    cJSON_free(out);
    return r;
}

// The printer, from the source of the setup page. A getter that fails gives
// "offline": the page never shows an old value as current.
static void collect_printer(pb_v3_printer_t *out, bool klipper_helper_present)
{
    dc_ctl_source_t src = dc_source_get();
    switch (src) {
    case DC_SRC_PRUSA: {
        dc_prusa_status_t ps;
        if (dc_prusa_get_status(&ps) == ESP_OK) pb_v3_printer_from_prusa(&ps, out);
        else pb_v3_printer_from_link(src, true, false, out);
        break;
    }
    case DC_SRC_KLIPPER: {
        dc_moonraker_status_t st;
        if (dc_moonraker_get_status(&st) == ESP_OK) pb_v3_printer_from_moonraker(&st, out);
        else pb_v3_printer_from_link(src, true, false, out);
        break;
    }
    case DC_SRC_BAMBU: {
        dc_bambu_status_t bs;
        if (dc_bambu_get_status(&bs) == ESP_OK) pb_v3_printer_from_bambu(&bs, out);
        else pb_v3_printer_from_link(src, true, false, out);
        break;
    }
    case DC_SRC_HA: {
        pb_ha_status_t hs;
        bool ok = pb_ha_get_status(&hs) == ESP_OK;
        pb_v3_printer_from_link(src, !ok || hs.state != PB_HA_DISABLED, ok && hs.connected, out);
        break;
    }
    case DC_SRC_KLIPPER_MQTT: {
        db_km_status_t ks;
        bool ok = db_klipper_mqtt_get_status(&ks) == ESP_OK;
        pb_v3_printer_from_link(src, !ok || ks.conn != DB_KM_DISABLED, ok && ks.connected, out);
        break;
    }
    case DC_SRC_NONE:
    default:
        pb_v3_printer_from_link(DC_SRC_NONE, false, false, out);
        break;
    }
    out->klipper_helper_present = klipper_helper_present;
}

esp_err_t pb_v3_get_state(httpd_req_t *req)
{
    pb_v3_state_in_t in = {
        .device_id = pb_httpd_device_id(),
        .boot_id = pb_httpd_boot_id(),
        .firmware = esp_app_get_description()->version,
        .max_target_c = pb_heater_get_max_target_c(),
    };
    pb_policy_get_snapshot(&in.snap);
    collect_printer(&in.printer, in.snap.klipper_helper_present);
    return v3_send(req, pb_v3_state_json(&in));
}

esp_err_t pb_v3_get_info(httpd_req_t *req)
{
    pb_v3_info_in_t in = {
        .device_id = pb_httpd_device_id(),
        .firmware = esp_app_get_description()->version,
        .release_build = DB_BUILD_RELEASE,
        .update_repo = DB_UPDATE_REPO,
        .ap_mode = dc_wifi_state() == DC_WIFI_STATE_AP_PORTAL,
    };
    const esp_partition_t *inactive = esp_ota_get_next_update_partition(NULL);
    esp_app_desc_t desc;
    if (inactive && esp_ota_get_partition_description(inactive, &desc) == ESP_OK) {
        in.inactive_valid = true;
        in.inactive_project = desc.project_name;
        in.inactive_version = desc.version;
        in.inactive_label = inactive->label;
    }
    return v3_send(req, pb_v3_info_json(&in));
}

// A /api/v3 path or method that the document does not have.
static esp_err_t v3_not_found(httpd_req_t *req)
{
    return v3_error(req, "404 Not Found", PB_V3_ERROR_CODE_NOT_FOUND);
}

esp_err_t pb_api_v3_register(httpd_handle_t server)
{
    for (size_t i = 0; i < PB_V3_ROUTE_COUNT; i++) {
        esp_err_t err = pb_httpd_register_route(server, &pb_v3_routes[i]);
        if (err != ESP_OK) return err;
    }
    // Last: httpd matches the routes in the order of registration, so these
    // only answer the paths that no route above has.
    static const httpd_uri_t not_found[] = {
        { .uri = "/api/v3/*", .method = HTTP_GET,  .handler = v3_not_found },
        { .uri = "/api/v3/*", .method = HTTP_POST, .handler = v3_not_found },
    };
    for (size_t i = 0; i < sizeof not_found / sizeof not_found[0]; i++) {
        esp_err_t err = pb_httpd_register_route(server, &not_found[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
