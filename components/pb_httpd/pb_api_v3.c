// SPDX-License-Identifier: MIT
// pb_api_v3 — the handlers of /api/v3 (api/openapi.yaml).
//
// The route table comes from the document (tools/gen_api_v3.py writes
// pb_api_v3_routes.h): each operation is a route, and its handler is
// pb_v3_ + the operationId in snake case. This file defines the handlers. It
// collects the inputs and calls the pure builders of pb_api_v3_json.c.
#include "pb_api_v3_json.h"
#include "pb_api_v3_printer.h"
#include "pb_api_v3_command.h"
#include "pb_api_v3_settings.h"
#include "pb_api_v3_device.h"
#include "dc_evlog.h"
#include "pb_httpd_replay.h"
#include "pb_api_v3_routes.h"   // generated
#include "pb_httpd.h"
#include "pb_httpd_internal.h"
#include "pb_heater.h"
#include "pb_ntc.h"
#include "pb_leds.h"
#include "dc_bambu.h"
#include "nvs.h"
#include "pb_policy.h"
#include "pb_metrics.h"
#include "esp_timer.h"
#include "dc_wifi.h"
#include "db_klipper_mqtt.h"
#include "pb_ha.h"

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/time.h>
#include <sys/socket.h>

// The top CMakeLists.txt defines both: DB_BUILD_RELEASE is 1 for a build of a
// vX.Y.Z tag, DB_UPDATE_REPO is a CMake cache value.
#if !defined(DB_BUILD_RELEASE) || !defined(DB_UPDATE_REPO)
#error "DB_BUILD_RELEASE and DB_UPDATE_REPO come from CMakeLists.txt"
#endif

static const char *TAG_V3 = "pb_api_v3";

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
        ESP_LOGW(TAG_V3, "%s: no memory for the response", req->uri);
        return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    }
    v3_headers(req);
    esp_err_t r = httpd_resp_sendstr(req, out);
    cJSON_free(out);
    return r;
}

// The printer, from the source of the setup page. A getter that fails gives
// "offline": the page never shows an old value as current.
void pb_api_v3_printer(pb_v3_printer_t *out, bool klipper_helper_present)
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

// The v3 codes have the order of the heater enums, so a cast maps them. The
// (int) casts keep -Wenum-compare quiet: the compare of two enums is the point.
_Static_assert((int)PB_FAULT__COUNT == (int)PB_V3_FAULT_CODE__COUNT &&
               (int)PB_FAULT_NONE == (int)PB_V3_FAULT_CODE_NONE &&
               (int)PB_FAULT_PTC_OVERTEMP == (int)PB_V3_FAULT_CODE_PTC_OVERTEMP &&
               (int)PB_FAULT_CHAMBER_OVERTEMP == (int)PB_V3_FAULT_CODE_CHAMBER_OVERTEMP &&
               (int)PB_FAULT_CHAMBER_SENSOR == (int)PB_V3_FAULT_CODE_CHAMBER_SENSOR &&
               (int)PB_FAULT_PTC_SENSOR == (int)PB_V3_FAULT_CODE_PTC_SENSOR &&
               (int)PB_FAULT_LINK_LOST == (int)PB_V3_FAULT_CODE_LINK_LOST &&
               (int)PB_FAULT_PANIC_OFF == (int)PB_V3_FAULT_CODE_PANIC_OFF &&
               (int)PB_FAULT_INHIBITED == (int)PB_V3_FAULT_CODE_INHIBITED &&
               (int)PB_FAULT_EMERGENCY == (int)PB_V3_FAULT_CODE_EMERGENCY &&
               (int)PB_FAULT_NVS_UNREADABLE == (int)PB_V3_FAULT_CODE_NVS_UNREADABLE &&
               (int)PB_FAULT_HEATER_NO_RISE == (int)PB_V3_FAULT_CODE_HEATER_NO_RISE &&
               (int)PB_FAULT_SENSOR_ROLES == (int)PB_V3_FAULT_CODE_SENSOR_ROLES,
               "FaultCode of api/openapi.yaml has the order of pb_fault_reason_t");
_Static_assert((int)ESP_RST_UNKNOWN == (int)PB_V3_RESET_REASON_UNKNOWN &&
               (int)ESP_RST_POWERON == (int)PB_V3_RESET_REASON_POWERON &&
               (int)ESP_RST_SW == (int)PB_V3_RESET_REASON_SW &&
               (int)ESP_RST_PANIC == (int)PB_V3_RESET_REASON_PANIC &&
               (int)ESP_RST_BROWNOUT == (int)PB_V3_RESET_REASON_BROWNOUT &&
               (int)ESP_RST_CPU_LOCKUP == (int)PB_V3_RESET_REASON_CPU_LOCKUP &&
               PB_V3_RESET_REASON__COUNT == (int)ESP_RST_CPU_LOCKUP + 1,
               "ResetReason of api/openapi.yaml has the order of esp_reset_reason_t");
_Static_assert((int)PB_FH_IDLE == (int)PB_V3_FIRST_HEAT_STATE_IDLE &&
               (int)PB_FH_ARMED == (int)PB_V3_FIRST_HEAT_STATE_ARMED &&
               (int)PB_FH_EVAL == (int)PB_V3_FIRST_HEAT_STATE_EVAL &&
               (int)PB_FH_PASS == (int)PB_V3_FIRST_HEAT_STATE_PASS &&
               (int)PB_FH_WRONG_ROLES == (int)PB_V3_FIRST_HEAT_STATE_WRONG_ROLES &&
               (int)PB_FH_NO_RISE == (int)PB_V3_FIRST_HEAT_STATE_NO_RISE &&
               (int)PB_FH_UNCERTAIN == (int)PB_V3_FIRST_HEAT_STATE_UNCERTAIN &&
               PB_V3_FIRST_HEAT_STATE__COUNT == 7,
               "FirstHeatState of api/openapi.yaml has the order of pb_fh_state_t");
_Static_assert((int)PB_FH_STORED_UNKNOWN == (int)PB_V3_FIRST_HEAT_STORED_UNKNOWN &&
               (int)PB_FH_STORED_PASS == (int)PB_V3_FIRST_HEAT_STORED_PASS &&
               (int)PB_FH_STORED_WRONG_ROLES == (int)PB_V3_FIRST_HEAT_STORED_WRONG_ROLES &&
               (int)PB_FH_STORED_NO_RISE == (int)PB_V3_FIRST_HEAT_STORED_NO_RISE &&
               PB_V3_FIRST_HEAT_STORED__COUNT == 4,
               "FirstHeatStored of api/openapi.yaml has the order of pb_fh_stored_t");
_Static_assert((int)PB_FH_STOCK_NONE == (int)PB_V3_STOCK_HINT_NONE &&
               (int)PB_FH_STOCK_UNKNOWN == (int)PB_V3_STOCK_HINT_UNKNOWN &&
               (int)PB_FH_STOCK_CROSSED == (int)PB_V3_STOCK_HINT_CROSSED &&
               (int)PB_FH_STOCK_NORMAL == (int)PB_V3_STOCK_HINT_NORMAL &&
               (int)PB_FH_STOCK_INVALID == (int)PB_V3_STOCK_HINT_INVALID &&
               PB_V3_STOCK_HINT__COUNT == 5,
               "StockHint of api/openapi.yaml has the order of pb_fh_stock_hint_t");
_Static_assert((int)PB_HEATER_CONSTRAINT_OFF == (int)PB_V3_HEATER_CONSTRAINT_OFF &&
               (int)PB_HEATER_CONSTRAINT_NONE == (int)PB_V3_HEATER_CONSTRAINT_NONE &&
               (int)PB_HEATER_CONSTRAINT_APPROACH_LIMIT == (int)PB_V3_HEATER_CONSTRAINT_APPROACH_LIMIT &&
               (int)PB_HEATER_CONSTRAINT_TARGET_REACHED == (int)PB_V3_HEATER_CONSTRAINT_TARGET_REACHED &&
               (int)PB_HEATER_CONSTRAINT_LOCAL_FOLDBACK == (int)PB_V3_HEATER_CONSTRAINT_LOCAL_FOLDBACK &&
               (int)PB_HEATER_CONSTRAINT_ELEMENT_FOLDBACK == (int)PB_V3_HEATER_CONSTRAINT_ELEMENT_FOLDBACK &&
               (int)PB_HEATER_CONSTRAINT_PID_ERROR == (int)PB_V3_HEATER_CONSTRAINT_PID_ERROR &&
               PB_V3_HEATER_CONSTRAINT__COUNT == 7,
               "HeaterConstraint of api/openapi.yaml has the order of pb_heater_constraint_t");

// Safety and the first-heat check. A value out of range (a corrupt stored
// code) gives the generic code: "emergency", "unknown", "invalid".
pb_v3_fault_code_t pb_api_v3_fault_code(void)
{
    pb_fault_reason_t code = pb_heater_fault_code();
    return (unsigned)code < PB_FAULT__COUNT ? (pb_v3_fault_code_t)code : PB_V3_FAULT_CODE_EMERGENCY;
}

static void heater_now(pb_v3_heater_t *out)
{
    pb_fault_reason_t code = (pb_fault_reason_t)pb_api_v3_fault_code();
    *out = (pb_v3_heater_t){ .code = (pb_v3_fault_code_t)code, .limit_c = NAN };
    switch (code) {
    case PB_FAULT_PTC_OVERTEMP:     out->limit_c = PB_HEATER_PTC_CUTOFF_C; break;
    case PB_FAULT_CHAMBER_OVERTEMP: out->limit_c = PB_HEATER_CHAMBER_MAX_C; break;
    case PB_FAULT_HEATER_NO_RISE:   out->limit_c = PB_FH_NO_RISE_DC / 10.0f; break;
    case PB_FAULT_LINK_LOST:        out->timeout_s = pb_heater_get_comms_timeout_ms() / 1000u; break;
    default: break;
    }
    pb_heater_first_heat_t fh;
    pb_heater_get_first_heat(&fh);
    out->fh_state = (unsigned)fh.state < PB_V3_FIRST_HEAT_STATE__COUNT
        ? (pb_v3_first_heat_state_t)fh.state : PB_V3_FIRST_HEAT_STATE_IDLE;
    out->fh_stored = (unsigned)fh.stored < PB_V3_FIRST_HEAT_STORED__COUNT
        ? (pb_v3_first_heat_stored_t)fh.stored : PB_V3_FIRST_HEAT_STORED_UNKNOWN;
    out->fh_stock_hint = (unsigned)fh.stock_hint < PB_V3_STOCK_HINT__COUNT
        ? (pb_v3_stock_hint_t)fh.stock_hint : PB_V3_STOCK_HINT_INVALID;
    out->fh_ptc_rise_dc = fh.ptc_rise_dc;
    out->fh_chamber_rise_dc = fh.ch_rise_dc;
    pb_heater_telemetry_t tel;
    pb_heater_get_telemetry(&tel);
    out->duty = tel.commanded_duty;
    // A value out of range gives "off": the heater has no valid control output.
    out->constraint = (unsigned)tel.constraint < PB_V3_HEATER_CONSTRAINT__COUNT
        ? (pb_v3_heater_constraint_t)tel.constraint : PB_V3_HEATER_CONSTRAINT_OFF;
}

// The state document of a snapshot: GET /api/v3/state, the events and the
// command responses. NULL if an allocation failed.
static cJSON *state_doc(const pb_policy_snapshot_t *snap)
{
    pb_v3_state_in_t in = {
        .device_id = pb_httpd_device_id(),
        .boot_id = pb_httpd_boot_id(),
        .firmware = esp_app_get_description()->version,
        .max_target_c = pb_heater_get_max_target_c(),
        .uptime_s = (uint32_t)(esp_timer_get_time() / 1000000),
    };
    // ResetReason of api/openapi.yaml has the order of esp_reset_reason_t.
    unsigned rr = pb_metrics_reset_reason();
    in.reset_reason = rr < PB_V3_RESET_REASON__COUNT ? (pb_v3_reset_reason_t)rr
                                                     : PB_V3_RESET_REASON_UNKNOWN;
    in.snap = *snap;
    pb_api_v3_printer(&in.printer, in.snap.klipper_helper_present);
    heater_now(&in.heater);
    return pb_v3_state_json(&in);
}

static cJSON *state_now(void)
{
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    return state_doc(&snap);
}

esp_err_t pb_v3_get_state(httpd_req_t *req)
{
    return v3_send(req, state_now());
}

// ---- POST /api/v3/command ---------------------------------------------------------------

// The responses of the commands, for a retry. The httpd task serves one request
// at a time, and only this handler uses the cache, so it needs no lock.
static void v3_replay_free(void *p) { cJSON_free(p); }
static pb_replay_t s_v3_replay = { .free_fn = v3_replay_free };

// dragonbreath_commands_total. Only the httpd task changes the table and copies it.
static pb_metrics_commands_t s_v3_commands;

void pb_api_v3_command_stats(pb_metrics_commands_t *out) { *out = s_v3_commands; }

// Send a command error with the state: {"error", "request_id", "state"}.
// command: the command name, or "unknown" if the body did not parse.
static esp_err_t command_error(httpd_req_t *req, const char *status, pb_v3_error_code_t code,
                               const char *command, const char *request_id)
{
    ESP_LOGI(TAG_V3, "command %s: %s", request_id ? request_id : "-", pb_v3_error_code_str(code));
    pb_metrics_commands_record(&s_v3_commands, command, pb_v3_error_code_str(code));
    cJSON *o = pb_v3_error_json(code, request_id, state_now());
    char *out = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    if (!out) return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    httpd_resp_set_status(req, status);
    v3_headers(req);
    esp_err_t r = httpd_resp_sendstr(req, out);
    cJSON_free(out);
    return r;
}

// Run the command through the policy functions, which have the safety checks.
static pb_policy_result_t run_command(const pb_v3_command_t *c)
{
    switch (c->name) {
    case PB_V3_COMMAND_NAME_OFF:
        pb_policy_set_mode_off(c->source);   // also ends a Dry run
        return PB_POLICY_OK;
    case PB_V3_COMMAND_NAME_FAN_ONLY:
        return pb_policy_set_fan_only(c->source);   // stops the heat, never heats
    case PB_V3_COMMAND_NAME_AUTO: {
        // Without bed_preheat, AUTO keeps its remembered values. The policy
        // also needs the bed threshold: the remembered one (D27, v3 does not
        // show it).
        pb_policy_params_t p;
        pb_policy_get_params(&p);
        float target = c->has_bed_preheat ? c->target_c : p.auto_target_c;
        bool follow_bed = c->has_bed_preheat ? c->bed_preheat_enabled : p.auto_follow_bed;
        return pb_policy_set_auto(target, p.auto_bed_threshold_c, follow_bed, c->source,
                                  c->revision);
    }
    case PB_V3_COMMAND_NAME_HEAT:
        return pb_policy_set_power_on_timed(c->target_c, c->hours, c->source, c->revision);
    case PB_V3_COMMAND_NAME_DRY:
        return pb_policy_start_drying(c->target_c, c->hours, c->source, c->revision);
    case PB_V3_COMMAND_NAME_CLEAR_FAULT:
        return pb_policy_clear_fault(c->source, c->revision);
    default:
        return PB_POLICY_INVALID;
    }
}

// The auth check of a write, the same check as v2. On a failure it sends the
// error and returns true: the handler then returns ESP_FAIL. The route wrapper
// reads a small unread body, then httpd closes the socket (pb_httpd.h).
static bool v3_auth_reject(httpd_req_t *req)
{
    pb_auth_result_t auth = pb_httpd_auth_check(req);
    if (auth == PB_AUTH_OK) return false;
    if (auth == PB_AUTH_LOCKED)
        v3_error(req, "429 Too Many Requests", PB_V3_ERROR_CODE_AUTH_LOCKED);
    else if (auth == PB_AUTH_TOKEN_REQUIRED)
        v3_error(req, "403 Forbidden", PB_V3_ERROR_CODE_TOKEN_REQUIRED);
    else
        v3_error(req, "403 Forbidden", PB_V3_ERROR_CODE_AUTH_FAILED);
    return true;
}

esp_err_t pb_v3_post_command(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    cJSON *root = pb_httpd_recv_json(req);
    pb_v3_command_t c;
    bool parsed = pb_v3_command_parse(root, &c);
    cJSON_Delete(root);
    if (!parsed)
        return command_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND, "unknown",
                             c.request_id[0] ? c.request_id : NULL);

    // A retry: the first response if the state did not change since, else a
    // conflict. The rule of v2.
    bool cacheable = pb_v3_command_cacheable(c.name);
    const pb_replay_entry_t *prior = cacheable ? pb_replay_find(&s_v3_replay, c.actor_id, c.request_id)
                                               : NULL;
    if (prior) {
        pb_policy_snapshot_t snap;
        pb_policy_get_snapshot(&snap);
        if (snap.state_revision != prior->revision)
            return command_error(req, "409 Conflict", PB_V3_ERROR_CODE_REVISION_CONFLICT,
                                 pb_v3_command_name_str(c.name), c.request_id);
        pb_metrics_commands_record(&s_v3_commands, pb_v3_command_name_str(c.name), "ok");   // a replay
        v3_headers(req);
        return httpd_resp_sendstr(req, prior->response);
    }

    pb_policy_result_t result = run_command(&c);
    if (result != PB_POLICY_OK) {
        const char *status;
        pb_v3_error_code_t code = pb_v3_policy_error(result, &status);
        return command_error(req, status, code, pb_v3_command_name_str(c.name), c.request_id);
    }
    ESP_LOGI(TAG_V3, "command %s: %s ok", c.request_id, pb_v3_command_name_str(c.name));
    pb_metrics_commands_record(&s_v3_commands, pb_v3_command_name_str(c.name), "ok");

    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    cJSON *o = pb_v3_command_response_json(c.request_id, state_doc(&snap));
    char *out = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    if (!out) {
        // The command ran. A retry gets a revision conflict, and the client
        // reads the state.
        ESP_LOGW(TAG_V3, "command %s: no memory for the response", c.request_id);
        return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    }
    v3_headers(req);
    esp_err_t r = httpd_resp_sendstr(req, out);
    if (cacheable)
        pb_replay_store(&s_v3_replay, c.actor_id, c.request_id, snap.state_revision, out);  // takes out
    else
        cJSON_free(out);
    return r;
}

// ---- /api/v3/settings and /api/v3/first-heat -------------------------------------------

_Static_assert((int)PB_BOOT_MODE_OFF == (int)PB_V3_BOOT_MODE_OFF &&
               (int)PB_BOOT_MODE_AUTO == (int)PB_V3_BOOT_MODE_AUTO &&
               (int)PB_BOOT_MODE_LAST == (int)PB_V3_BOOT_MODE_LAST &&
               PB_V3_BOOT_MODE__COUNT == 3, "BootMode of api/openapi.yaml has the order of pb_boot_mode_t");
_Static_assert((int)PB_HEATER_METHOD_BANGBANG == (int)PB_V3_HEATER_METHOD_BANGBANG &&
               (int)PB_HEATER_METHOD_PID == (int)PB_V3_HEATER_METHOD_PID &&
               PB_V3_HEATER_METHOD__COUNT == 2,
               "HeaterMethod of api/openapi.yaml has the order of pb_heater_method_t");

// The settings of the web UI. The device only stores them, in the namespace of
// the control token. A missing or bad value gives the default.
#define UI_NVS_NS     "app_nvs"
#define UI_KEY_UPDATE "ui_upd"
#define UI_KEY_UNIT   "ui_unit"

static void ui_prefs_get(bool *update_check, pb_v3_temperature_unit_t *unit)
{
    *update_check = PB_V3_UI_UPDATE_DEF;
    *unit = PB_V3_UI_UNIT_DEF;
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t v;
    if (nvs_get_u8(h, UI_KEY_UPDATE, &v) == ESP_OK) *update_check = v != 0;
    if (nvs_get_u8(h, UI_KEY_UNIT, &v) == ESP_OK && v < PB_V3_TEMPERATURE_UNIT__COUNT)
        *unit = (pb_v3_temperature_unit_t)v;
    nvs_close(h);
}

static esp_err_t ui_prefs_set(const char *key, uint8_t v)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(UI_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(h, key, v);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void settings_now(pb_v3_settings_t *s, pb_v3_settings_limits_t *l)
{
    pb_policy_params_t pp;
    pb_policy_get_params(&pp);
    *s = (pb_v3_settings_t){
        .max_target_c = pb_heater_get_max_target_c(),
        .comms_timeout_s = pb_heater_get_comms_timeout_ms() / 1000u,
        .cool_release_c = pb_heater_get_cool_release_c(),
        .foldback_cut_c = pb_heater_get_fb_cut_c(),
        .filter_temp_c = pb_policy_get_filter_temp_c(),
        .filter_auto = pb_policy_get_filter_auto_enable(),
        .follow_min_c = pp.follow_min_c,
        .follow_max_c = pp.follow_max_c,
        .follow_above = pp.follow_ignore_above ? PB_V3_FOLLOW_ABOVE_IGNORE : PB_V3_FOLLOW_ABOVE_CLAMP,
        .boot_mode = (unsigned)pp.boot_mode < PB_V3_BOOT_MODE__COUNT
            ? (pb_v3_boot_mode_t)pp.boot_mode : PB_V3_BOOT_MODE_OFF,
        .leds_enabled = pb_leds_get_enabled(),
        .swap_thermistors = pb_ntc_get_swap_thermistors(),
        .chamber_offset_c = pb_ntc_get_offset_c(PB_NTC_CHAMBER),
        .ptc_offset_c = pb_ntc_get_offset_c(PB_NTC_PTC),
        .heater_method = pb_heater_get_method() == PB_HEATER_METHOD_PID
            ? PB_V3_HEATER_METHOD_PID : PB_V3_HEATER_METHOD_BANGBANG,
        .read_auth = pb_httpd_read_auth(),
    };
    ui_prefs_get(&s->ui_update_check, &s->ui_temperature_unit);

    float fb_cut, fb_resume;
    pb_heater_foldback_thresholds(pb_ntc_rref_kohm(), &fb_cut, &fb_resume);
    *l = (pb_v3_settings_limits_t){
        .max_target_c = { PB_HEATER_MIN_TARGET_C, PB_HEATER_ABS_MAX_TARGET_C,
                          PB_HEATER_MAX_TARGET_C_DEFAULT },
        .comms_timeout_s = { PB_HEATER_COMMS_TIMEOUT_MS_MIN / 1000, PB_HEATER_COMMS_TIMEOUT_MS_MAX / 1000,
                             PB_HEATER_COMMS_TIMEOUT_MS_DEFAULT / 1000 },
        .cool_release_c = { PB_HEATER_COOL_RELEASE_MIN_C, PB_HEATER_COOL_RELEASE_MAX_C,
                            PB_HEATER_COOL_RELEASE_C_DEFAULT },
        .foldback_cut_c = { PB_HEATER_FB_CUT_MIN_C, PB_HEATER_FB_CUT_MAX_C, 0.0f },
        .foldback_auto_c = fb_cut,
        .filter_temp_c = { PB_POLICY_FILTER_TEMP_MIN_C, PB_POLICY_FILTER_TEMP_MAX_C,
                           PB_DEFAULT_FILTER_TEMP_C },
        .filter_auto_def = PB_DEFAULT_FILTER_AUTO_EN,
        .follow_lowest_c = PB_POLICY_FOLLOW_LOWEST_C,
        .follow_min_def = PB_POLICY_FOLLOW_MIN_DEFAULT_C,
        .follow_max_def = PB_POLICY_FOLLOW_MAX_DEFAULT_C,
        .offset_max_c = PB_NTC_OFFSET_MAX_C,
        .swap_active = pb_ntc_get_swap_thermistors_active(),
        .ptc_cutoff_c = PB_HEATER_PTC_CUTOFF_C,
        .chamber_cutoff_c = PB_HEATER_CHAMBER_MAX_C,
    };
}

static esp_err_t v3_settings_send(httpd_req_t *req)
{
    pb_v3_settings_t s;
    pb_v3_settings_limits_t l;
    settings_now(&s, &l);
    return v3_send(req, pb_v3_settings_json(&s, &l));
}

esp_err_t pb_v3_get_settings(httpd_req_t *req)
{
    return v3_settings_send(req);
}

static esp_err_t persist_failed(httpd_req_t *req, const char *what)
{
    ESP_LOGW(TAG_V3, "settings: could not save %s", what);
    return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_PERSIST_FAILED);
}

static esp_err_t setting_error(httpd_req_t *req, const pb_v3_setting_error_t *err)
{
    ESP_LOGI(TAG_V3, "settings: %s: %s", err->field, pb_v3_setting_constraint_str(err->constraint));
    cJSON *o = pb_v3_setting_error_json(err);
    httpd_resp_set_status(req, "400 Bad Request");
    return v3_send(req, o);
}

// Apply the checked changes with the setters of v2, in the order of v2
// (pb_httpd.c settings_post). The setters clamp again and persist.
static esp_err_t settings_apply(httpd_req_t *req, const pb_v3_settings_t *n, uint32_t c)
{
    if (c & PB_V3_SET_MAX_TARGET) {
        pb_heater_set_max_target_c(n->max_target_c);
        pb_policy_follow_fit_to_max(pb_heater_get_max_target_c());
    }
    if (c & PB_V3_SET_COMMS) pb_heater_set_comms_timeout_ms(n->comms_timeout_s * 1000u);
    if (c & PB_V3_SET_COOL_RELEASE) pb_heater_set_cool_release_c(n->cool_release_c);
    if (c & PB_V3_SET_FOLDBACK) pb_heater_set_fb_cut_c(n->foldback_cut_c);
    if ((c & (PB_V3_SET_FILTER_TEMP | PB_V3_SET_FILTER_AUTO))
            && pb_policy_set_filter_config(n->filter_temp_c, n->filter_auto) != PB_POLICY_OK)
        return persist_failed(req, "the filtration band");
    if ((c & PB_V3_SET_FOLLOW)
            && pb_policy_set_follow_range(n->follow_min_c, n->follow_max_c,
                                          n->follow_above == PB_V3_FOLLOW_ABOVE_IGNORE)
               != PB_POLICY_OK)
        return persist_failed(req, "the follow range");
    if ((c & PB_V3_SET_LEDS) && pb_leds_set_enabled(n->leds_enabled) != ESP_OK)
        return persist_failed(req, "the LED setting");
    if ((c & PB_V3_SET_BOOT_MODE)
            && pb_policy_set_boot_mode((pb_boot_mode_t)n->boot_mode) != PB_POLICY_OK)
        return persist_failed(req, "the boot mode");
    if ((c & PB_V3_SET_SWAP) && pb_ntc_set_swap_thermistors(n->swap_thermistors) != ESP_OK)
        return persist_failed(req, "the thermistor mapping");
    if ((c & PB_V3_SET_CHAMBER_OFF) && pb_ntc_set_offset_c(PB_NTC_CHAMBER, n->chamber_offset_c) != ESP_OK)
        return persist_failed(req, "the chamber offset");
    if ((c & PB_V3_SET_PTC_OFF) && pb_ntc_set_offset_c(PB_NTC_PTC, n->ptc_offset_c) != ESP_OK)
        return persist_failed(req, "the PTC offset");
    if ((c & PB_V3_SET_METHOD)
            && pb_heater_set_method(n->heater_method == PB_V3_HEATER_METHOD_PID
                                    ? PB_HEATER_METHOD_PID : PB_HEATER_METHOD_BANGBANG) != ESP_OK)
        return persist_failed(req, "the heater method");
    if ((c & PB_V3_SET_READ_AUTH) && pb_httpd_set_read_auth(n->read_auth) != ESP_OK)
        return persist_failed(req, "read_auth");
    if ((c & PB_V3_SET_UI_UPDATE) && ui_prefs_set(UI_KEY_UPDATE, n->ui_update_check) != ESP_OK)
        return persist_failed(req, "ui.update_check");
    if ((c & PB_V3_SET_UI_UNIT) && ui_prefs_set(UI_KEY_UNIT, (uint8_t)n->ui_temperature_unit) != ESP_OK)
        return persist_failed(req, "ui.temperature_unit");
    ESP_LOGI(TAG_V3, "settings: changed 0x%04lx", (unsigned long)c);
    return v3_settings_send(req);
}

esp_err_t pb_v3_patch_settings(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    cJSON *body = pb_httpd_recv_json(req);
    if (!body) return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
    pb_v3_settings_t cur, next;
    pb_v3_settings_limits_t lim;
    settings_now(&cur, &lim);
    uint32_t changed;
    pb_v3_setting_error_t err;
    bool ok = pb_v3_settings_patch(body, &cur, &lim, &next, &changed, &err);
    cJSON_Delete(body);
    if (!ok) return setting_error(req, &err);
    return settings_apply(req, &next, changed);
}

esp_err_t pb_v3_post_first_heat(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    cJSON *body = pb_httpd_recv_json(req);
    pb_v3_first_heat_action_t action;
    bool ok = pb_v3_first_heat_parse(body, &action);
    cJSON_Delete(body);
    if (!ok) return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
    if (action == PB_V3_FIRST_HEAT_ACTION_APPLY_SWAP) {
        // The swap is right only if the plugs are crossed: a wrong_roles result
        // can also be a PTC sensor off the element (advice_code). The firmware
        // never swaps by itself.
        pb_heater_first_heat_t fh;
        pb_heater_get_first_heat(&fh);
        if (fh.stored != PB_FH_STORED_WRONG_ROLES)
            return v3_error(req, "409 Conflict", PB_V3_ERROR_CODE_NO_WRONG_ROLES_RESULT);
        if (pb_ntc_set_swap_thermistors(!pb_ntc_get_swap_thermistors_active()) != ESP_OK)
            return persist_failed(req, "the thermistor mapping");
    } else if (pb_heater_first_heat_rerun() != ESP_OK) {
        return persist_failed(req, "the first-heat re-run");
    }
    ESP_LOGI(TAG_V3, "first-heat: %s", pb_v3_first_heat_action_str(action));
    return v3_settings_send(req);
}

// ---- /api/v3/zones ----------------------------------------------------------------------

_Static_assert(DC_BAMBU_ZONE_MAX <= PB_V3_ZONES_MAX, "a PUT can name each zone");

static unsigned zones_now(pb_v3_zone_t *out)
{
    dc_bambu_zone_t z[DC_BAMBU_ZONE_MAX];
    int n = dc_bambu_zone_get_all(z, DC_BAMBU_ZONE_MAX);
    unsigned k = 0;
    for (int i = 0; i < n && k < PB_V3_ZONES_MAX; i++, k++) {
        out[k] = (pb_v3_zone_t){ .target_c = z[i].target_c, .default_c = z[i].default_c,
                                 .custom = z[i].custom };
        snprintf(out[k].name, sizeof out[k].name, "%.*s", PB_V3_ZONE_NAME_MAX, z[i].name);
    }
    return k;
}

static esp_err_t v3_zones_send(httpd_req_t *req)
{
    pb_v3_zone_t z[PB_V3_ZONES_MAX];
    unsigned n = zones_now(z);
    return v3_send(req, pb_v3_zones_json(z, n, (unsigned)PB_HEATER_ABS_MAX_TARGET_C,
                                         DC_BAMBU_CUSTOM_MAX));
}

esp_err_t pb_v3_get_zones(httpd_req_t *req)
{
    return v3_zones_send(req);
}

esp_err_t pb_v3_put_zones(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    cJSON *body = pb_httpd_recv_json(req);
    if (!body) return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
    pb_v3_zone_t z[PB_V3_ZONES_MAX];
    unsigned n = zones_now(z);
    // The put struct is about 600 bytes: keep it off the httpd stack.
    static pb_v3_zones_put_t put;
    pb_v3_setting_error_t err;
    bool ok = pb_v3_zones_put_parse(body, z, n, (unsigned)PB_HEATER_ABS_MAX_TARGET_C,
                                    DC_BAMBU_CUSTOM_MAX, &put, &err);
    cJSON_Delete(body);
    if (!ok) return setting_error(req, &err);
    // Remove first: a removed custom zone frees its place for a new one.
    for (unsigned i = 0; i < put.n_remove; i++)
        if (dc_bambu_zone_remove(put.remove[i]) != ESP_OK)
            return persist_failed(req, "a zone");
    for (unsigned i = 0; i < put.n_set; i++)
        if (dc_bambu_zone_set(put.set[i].name, put.set[i].target_c) != ESP_OK)
            return persist_failed(req, "a zone");
    ESP_LOGI(TAG_V3, "zones: %u set, %u removed", put.n_set, put.n_remove);
    return v3_zones_send(req);
}

// ---- /api/v3/bambu (the discovery of the setup page) -------------------------------------

// POST /api/v3/bambu/scan: start a one-shot LAN scan. Only a person on the setup page
// starts it: the device never scans by itself.
esp_err_t pb_v3_post_bambu_scan(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    if (dc_bambu_scan_start() != ESP_OK)
        return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    cJSON *o = cJSON_CreateObject();
    if (o && !cJSON_AddBoolToObject(o, "scanning", dc_bambu_scanning())) {
        cJSON_Delete(o);
        o = NULL;
    }
    return v3_send(req, o);
}

// GET /api/v3/bambu/discovered: the printers of the last scan, for the setup picker.
esp_err_t pb_v3_get_bambu_discovered(httpd_req_t *req)
{
    dc_bambu_found_t found[DC_BAMBU_DISCOVER_MAX];
    int n = dc_bambu_discover_get(found, DC_BAMBU_DISCOVER_MAX);
    return v3_send(req, pb_v3_bambu_discovered_json(dc_bambu_scanning(), found,
                                                    n > 0 ? (unsigned)n : 0));
}

// ---- /api/v3/session and /api/v3/token ---------------------------------------------------

#define SESSION_COOKIE_ATTRS "; HttpOnly; SameSite=Strict; Path=/"

#ifdef CONFIG_DB_SESSION_COOKIE_SECURE
#define COOKIE_SECURE_ALWAYS true
#else
#define COOKIE_SECURE_ALWAYS false
#endif

// The device serves plain HTTP (esp_http_server), so tls is false. With
// esp_https_server, pass true for a request on the TLS server.
static bool session_cookie_secure(httpd_req_t *req)
{
    char proto[8] = {0};
    size_t n = httpd_req_get_hdr_value_len(req, "X-Forwarded-Proto");
    bool has = n > 0 && n < sizeof proto
        && httpd_req_get_hdr_value_str(req, "X-Forwarded-Proto", proto, sizeof proto) == ESP_OK;
    return pb_auth_cookie_secure(false, COOKIE_SECURE_ALWAYS, has ? proto : NULL);
}

esp_err_t pb_v3_post_session(httpd_req_t *req)
{
    cJSON *body = pb_httpd_recv_json(req);
    const cJSON *t = cJSON_IsObject(body) ? cJSON_GetObjectItemCaseSensitive(body, "token") : NULL;
    if (!cJSON_IsString(t) || !t->valuestring[0] || strlen(t->valuestring) > PB_AUTH_TOKEN_MAX) {
        cJSON_Delete(body);
        return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
    }
    char id[PB_AUTH_SESSION_ID_LEN * 2 + 1];
    pb_auth_result_t r = pb_httpd_login(req, t->valuestring, id);
    cJSON_Delete(body);
    if (r == PB_AUTH_LOCKED)
        return v3_error(req, "429 Too Many Requests", PB_V3_ERROR_CODE_AUTH_LOCKED);
    if (r == PB_AUTH_TOKEN_REQUIRED)
        return v3_error(req, "409 Conflict", PB_V3_ERROR_CODE_TOKEN_REQUIRED);
    if (r != PB_AUTH_OK)
        return v3_error(req, "403 Forbidden", PB_V3_ERROR_CODE_AUTH_FAILED);
    // The header value must live until the response is sent.
    char cookie[sizeof PB_AUTH_SESSION_COOKIE "=" + sizeof id + sizeof SESSION_COOKIE_ATTRS
                + sizeof "; Secure"];
    snprintf(cookie, sizeof cookie, PB_AUTH_SESSION_COOKIE "=%s" SESSION_COOKIE_ATTRS "%s", id,
             session_cookie_secure(req) ? "; Secure" : "");
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, NULL, 0);
}

#ifdef CONFIG_DB_REQUIRE_CONTROL_TOKEN
#define V3_REQUIRE_TOKEN true
#else
#define V3_REQUIRE_TOKEN false
#endif

// Open, as POST: a login already tells if a token is set (409 token_required). The page
// needs it to show the sign-in or the sign-out, and the token form (F7).
esp_err_t pb_v3_get_session(httpd_req_t *req)
{
    char tok[PB_AUTH_TOKEN_MAX + 1] = {0};
    pb_httpd_ctl_token(tok, sizeof tok);
    cJSON *o = pb_v3_session_json(tok[0] != '\0', V3_REQUIRE_TOKEN, pb_httpd_signed_in(req));
    memset(tok, 0, sizeof tok);
    return v3_send(req, o);
}

esp_err_t pb_v3_delete_session(httpd_req_t *req)
{
    if (req->content_len > 0) return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
    pb_httpd_logout(req);
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_set_hdr(req, "Set-Cookie", session_cookie_secure(req)
        ? PB_AUTH_SESSION_COOKIE "=; Max-Age=0" SESSION_COOKIE_ATTRS "; Secure"
        : PB_AUTH_SESSION_COOKIE "=; Max-Age=0" SESSION_COOKIE_ATTRS);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, NULL, 0);
}

// A valid token, and a build that requires a token never clears it.
esp_err_t pb_v3_post_token(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    cJSON *body = pb_httpd_recv_json(req);
    const cJSON *t = cJSON_IsObject(body) ? cJSON_GetObjectItemCaseSensitive(body, "token") : NULL;
    bool valid = cJSON_IsNull(t) || (cJSON_IsString(t)
                 && (!t->valuestring[0] || pb_auth_token_valid(t->valuestring)));
    const char *tok = cJSON_IsString(t) && t->valuestring[0] ? t->valuestring : NULL;
    if (!valid) {
        cJSON_Delete(body);
        return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
    }
    if (V3_REQUIRE_TOKEN && !tok) {
        cJSON_Delete(body);
        return v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_TOKEN_REQUIRED);
    }
    esp_err_t err = pb_httpd_set_ctl_token(tok);   // also ends all sessions
    cJSON_Delete(body);
    if (err != ESP_OK) return persist_failed(req, "the token");
    ESP_LOGI(TAG_V3, "token: %s", tok ? "set" : "cleared");
    char body_out[24];
    snprintf(body_out, sizeof body_out, "{\"token_set\":%s}", tok ? "true" : "false");
    v3_headers(req);
    return httpd_resp_sendstr(req, body_out);
}

// ---- /api/v3/logs and /api/v3/device ----------------------------------------------------

// The Unix time now in ms, or 0 if SNTP has not set the clock (a time before
// 2024 is the clock of a fresh boot).
static int64_t wall_now_ms(void)
{
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0 || tv.tv_sec < 1704067200) return 0;
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

esp_err_t pb_v3_get_logs(httpd_req_t *req)
{
    dc_evlog_entry_t *raw = calloc(DC_EVLOG_MAX_ENTRIES, sizeof *raw);
    pb_v3_log_entry_t *e = calloc(DC_EVLOG_MAX_ENTRIES, sizeof *e);
    if (!raw || !e) {
        free(raw);
        free(e);
        return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    }
    size_t n = dc_evlog_snapshot(raw, DC_EVLOG_MAX_ENTRIES);
    for (size_t i = 0; i < n; i++) e[i] = (pb_v3_log_entry_t){ raw[i].ms, raw[i].text };
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    cJSON *o = pb_v3_logs_json(e, n, now_ms, wall_now_ms());
    free(e);
    free(raw);
    return v3_send(req, o);
}

static void v3_reboot_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1200));   // the response flushes first
    esp_restart();
}

// Check, then send 202 {"action"} and restart from a task, as v2.
static esp_err_t device_action(httpd_req_t *req, pb_v3_device_action_t action, bool confirmed)
{
    const char *status;
    pb_v3_error_code_t code;
    if (!pb_v3_device_check(action, pb_httpd_device_armed(), pb_heater_rollback_can_lose_latch(),
                            confirmed, &status, &code)) {
        ESP_LOGI(TAG_V3, "device %s: %s", pb_v3_device_action_str(action), pb_v3_error_code_str(code));
        return v3_error(req, status, code);
    }
    if (action == PB_V3_DEVICE_ACTION_BOOT_INACTIVE) {
        const esp_partition_t *inact = esp_ota_get_next_update_partition(NULL);
        esp_app_desc_t d;
        if (!inact || esp_ota_get_partition_description(inact, &d) != ESP_OK)
            return v3_error(req, "409 Conflict", PB_V3_ERROR_CODE_EMPTY_SLOT);
        if (esp_ota_set_boot_partition(inact) != ESP_OK)
            return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
        ESP_LOGW(TAG_V3, "boot-inactive: %s (%s %s)", inact->label, d.project_name, d.version);
    } else if (action == PB_V3_DEVICE_ACTION_FACTORY_RESET) {
        // Fail closed, as v2: restart only after the erase and the commit.
        nvs_handle_t h;
        esp_err_t err = nvs_open("app_nvs", NVS_READWRITE, &h);
        if (err == ESP_OK) {
            err = nvs_erase_all(h);
            if (err == ESP_OK) err = nvs_commit(h);
            nvs_close(h);
        }
        if (err != ESP_OK) return persist_failed(req, "the factory reset (no restart)");
        ESP_LOGW(TAG_V3, "factory reset: app_nvs erased");
    }
    ESP_LOGW(TAG_V3, "device %s: restart in 1.2 s", pb_v3_device_action_str(action));
    // The task names tell the fuzz target that a restart starts. Create the
    // task first: a 202 promises a restart. The delay of the task lets the
    // response go out.
    static const char *const names[] = { "db_restart", "db_bootother", "db_factory" };
    if (xTaskCreate(v3_reboot_task, names[action], 2048, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG_V3, "device %s: no restart task", pb_v3_device_action_str(action));
        return v3_error(req, "500 Internal Server Error", PB_V3_ERROR_CODE_INTERNAL);
    }
    char body[48];
    snprintf(body, sizeof body, "{\"action\":\"%s\"}", pb_v3_device_action_str(action));
    httpd_resp_set_status(req, "202 Accepted");
    v3_headers(req);
    return httpd_resp_sendstr(req, body);
}

esp_err_t pb_v3_post_device_restart(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    return device_action(req, PB_V3_DEVICE_ACTION_RESTART, false);
}

esp_err_t pb_v3_post_device_boot_inactive(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    return device_action(req, PB_V3_DEVICE_ACTION_BOOT_INACTIVE, false);
}

esp_err_t pb_v3_post_device_factory_reset(httpd_req_t *req)
{
    if (v3_auth_reject(req)) return ESP_FAIL;
    cJSON *body = pb_httpd_recv_json(req);
    const cJSON *c = cJSON_IsObject(body) ? cJSON_GetObjectItemCaseSensitive(body, "confirm") : NULL;
    bool confirmed = cJSON_IsString(c) && strcmp(c->valuestring, "factory-reset") == 0;
    cJSON_Delete(body);
    return device_action(req, PB_V3_DEVICE_ACTION_FACTORY_RESET, confirmed);
}

_Static_assert(PB_V3_DEVICE_ACTION_RESTART == 0 && PB_V3_DEVICE_ACTION_BOOT_INACTIVE == 1 &&
               PB_V3_DEVICE_ACTION_FACTORY_RESET == 2 && PB_V3_DEVICE_ACTION__COUNT == 3,
               "the task names of device_action()");

// ---- GET /api/v3/events -----------------------------------------------------------------

#define EVENTS_TELEMETRY_US 2000000

static esp_err_t event_send(httpd_req_t *req, const char *event, uint32_t id,
                            const pb_policy_snapshot_t *snap)
{
    cJSON *o = state_doc(snap);
    char *json = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    if (!json) return ESP_ERR_NO_MEM;
    char head[64];
    int n = id == UINT32_MAX
        ? snprintf(head, sizeof head, "event: %s\n", event)
        : snprintf(head, sizeof head, "event: %s\nid: %lu\n", event, (unsigned long)id);
    esp_err_t r = httpd_resp_send_chunk(req, head, n);
    if (r == ESP_OK) r = httpd_resp_send_chunk(req, "data: ", 6);
    if (r == ESP_OK) r = httpd_resp_send_chunk(req, json, strlen(json));
    if (r == ESP_OK) r = httpd_resp_send_chunk(req, "\n\n", 2);
    cJSON_free(json);
    return r;
}

// The loop of the event stream.
static void events_task(void *arg)
{
    httpd_req_t *req = arg;
    int sockfd = httpd_req_to_sockfd(req);
    uint32_t last_revision = UINT32_MAX;
    int64_t last_telemetry_us = 0;
    for (;;) {
        // A client that closed or reset the stream frees its slot now. A live
        // client never sends on the stream, so MSG_PEEK reads nothing.
        if (sockfd >= 0) {
            char probe;
            int pk = recv(sockfd, &probe, 1, MSG_DONTWAIT | MSG_PEEK);
            if (pk == 0 || (pk < 0 && errno != EWOULDBLOCK && errno != EAGAIN))
                break;
        }
        pb_policy_snapshot_t snap;
        pb_policy_get_snapshot(&snap);
        int64_t now = esp_timer_get_time();
        esp_err_t r = ESP_OK;
        if (snap.state_revision != last_revision) {
            r = event_send(req, "state", snap.state_revision, &snap);
            last_revision = snap.state_revision;
            last_telemetry_us = now;
        } else if (now - last_telemetry_us >= EVENTS_TELEMETRY_US) {
            r = event_send(req, "telemetry", UINT32_MAX, &snap);
            last_telemetry_us = now;
        }
        if (r != ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    httpd_req_async_handler_complete(req);
    pb_httpd_sse_slot_give();
    vTaskDelete(NULL);
}

esp_err_t pb_v3_get_events(httpd_req_t *req)
{
    // The stream task takes the socket, so refuse a body before the stream starts.
    if (req->content_len > 0) {
        v3_error(req, "400 Bad Request", PB_V3_ERROR_CODE_INVALID_COMMAND);
        return ESP_FAIL;
    }
    if (!pb_httpd_sse_slot_take())
        return v3_error(req, "503 Service Unavailable", PB_V3_ERROR_CODE_BUSY);
    httpd_req_t *async_req = NULL;
    if (httpd_req_async_handler_begin(req, &async_req) != ESP_OK) {
        pb_httpd_sse_slot_give();
        return v3_error(req, "503 Service Unavailable", PB_V3_ERROR_CODE_BUSY);
    }
    httpd_resp_set_type(async_req, "text/event-stream");
    httpd_resp_set_hdr(async_req, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(async_req, "X-Content-Type-Options", "nosniff");
    // The stack of the old v2 stream task. The fuzz target and a stack check on the
    // device (the high-water mark in /metrics) cover the v3 document.
    if (xTaskCreate(events_task, "db_sse3", 6144, async_req, 3, NULL) != pdPASS) {
        v3_error(async_req, "503 Service Unavailable", PB_V3_ERROR_CODE_BUSY);
        httpd_req_async_handler_complete(async_req);
        pb_httpd_sse_slot_give();
        return ESP_OK;
    }
    pb_httpd_stream_started();
    return ESP_OK;
}

esp_err_t pb_v3_get_info(httpd_req_t *req)
{
    pb_v3_info_in_t in = {
        .device_id = pb_httpd_device_id(),
        .firmware = esp_app_get_description()->version,
        .release_build = DB_BUILD_RELEASE,
        .update_repo = DB_UPDATE_REPO,
        .ap_mode = dc_wifi_state() == DC_WIFI_STATE_AP_PORTAL,
        .rref_kohm = pb_ntc_rref_kohm(),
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

// A /api path or method that no route has: a /api/v3 path or method that the document does
// not have, or a path of a removed version (/api/v2). The v3 error body tells an API client
// that the path does not exist. Without this route, the catch-all GET route of dc_portal
// sends the page with 200, and a client reads HTML.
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
    // only answer the paths that no route above has. The /api/v1 routes of dc_portal
    // come before all product routes, and the catch-all GET "/*" of dc_portal (the page
    // and the captive portal) comes after them. Thus a page path still gets the page.
    static const httpd_uri_t not_found[] = {
        { .uri = "/api/?*", .method = HTTP_GET,  .handler = v3_not_found },
        { .uri = "/api/?*", .method = HTTP_POST, .handler = v3_not_found },
        { .uri = "/api/?*", .method = HTTP_PUT, .handler = v3_not_found },
        { .uri = "/api/?*", .method = HTTP_PATCH, .handler = v3_not_found },
        { .uri = "/api/?*", .method = HTTP_DELETE, .handler = v3_not_found },
    };
    for (size_t i = 0; i < sizeof not_found / sizeof not_found[0]; i++) {
        esp_err_t err = pb_httpd_register_route(server, &not_found[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
