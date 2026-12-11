// SPDX-License-Identifier: MIT
#include "pb_httpd.h"
#include "pb_httpd_metrics.h"
#include "pb_httpd_internal.h"
#include "pb_metrics.h"
#include "pb_metrics_fmt.h"
#include "pb_auth.h"
#include "pb_httpd_replay.h"
#include "pb_heater.h"
#include "pb_ntc.h"
#include "pb_leds.h"
#include "pb_policy.h"
#include "pb_httpd_input.h"
#include "pb_httpd_follow.h"
#include "dc_source.h"
#include "dc_bambu.h"
#include "dc_moonraker.h"
#include "dc_prusa.h"
#include "dc_evlog.h"
#include "pb_httpd_body.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "cJSON.h"
#include "nvs.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include <errno.h>
#include <sys/socket.h>
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"   // recv(), MSG_DONTWAIT/MSG_PEEK for SSE FIN detection
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const char *TAG = "pb_httpd";
static httpd_handle_t s_server;
static char s_device_id[32];
static char s_boot_id[33];
static portMUX_TYPE s_sse_mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned s_sse_clients;

const char *pb_httpd_device_id(void) { return s_device_id; }
const char *pb_httpd_boot_id(void) { return s_boot_id; }

#define API_VERSION 2
#define API_BODY_MAX PB_HTTPD_BODY_MAX
#define SSE_MAX_CLIENTS 2

void pb_httpd_ctl_token(char *out, size_t outsz)
{
    if (!out || outsz == 0) return;
    out[0] = '\0';
    nvs_handle_t h;
    if (nvs_open("app_nvs", NVS_READONLY, &h) != ESP_OK) return;
    size_t sz = outsz;
    nvs_get_str(h, "ctl_token", out, &sz);   // leaves out="" on any error
    out[outsz - 1] = '\0';
    nvs_close(h);
}

#ifdef CONFIG_DB_REQUIRE_CONTROL_TOKEN
#define REQUIRE_TOKEN true
#else
#define REQUIRE_TOKEN false
#endif

#ifdef CONFIG_DB_AUTH_LOCKOUT
static const pb_auth_lockout_cfg_t s_lockout_cfg = {
    .max_fails  = CONFIG_DB_AUTH_LOCKOUT_MAX_FAILS,
    .window_ms  = CONFIG_DB_AUTH_LOCKOUT_WINDOW_S * 1000u,
    .lockout_ms = CONFIG_DB_AUTH_LOCKOUT_DURATION_S * 1000u,
};
static pb_auth_lockout_t s_lockout;
static portMUX_TYPE s_lockout_mux = portMUX_INITIALIZER_UNLOCKED;
#endif

// Sessions of POST /api/v3/session (RAM only: a reboot ends them) and the
// setting read_auth. The httpd task and the portal handlers read them.
static pb_auth_sessions_t s_sessions;
static portMUX_TYPE s_session_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_read_auth;
#define READ_AUTH_KEY "read_auth"

// True if the Wi-Fi station is associated, so LAN clients can reach the API.
static bool sta_associated(void)
{
    wifi_ap_record_t ap;
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
}

// True if the request's TCP connection ends on the setup AP address. lwIP
// accepts a packet for any local address on any interface, so this alone does
// not prove the interface: auth_check also requires an unassociated station.
static bool request_on_setup_ap(httpd_req_t *req)
{
    esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    esp_netif_ip_info_t info = {0};
    if (!ap || esp_netif_get_ip_info(ap, &info) != ESP_OK) return false;

    uint8_t ap_ip[4];   // network byte order, as stored in info.ip.addr
    memcpy(ap_ip, &info.ip.addr, sizeof ap_ip);

    struct sockaddr_storage local = {0};
    socklen_t len = sizeof local;
    if (getsockname(httpd_req_to_sockfd(req), (struct sockaddr *)&local, &len) != 0) return false;
    if (local.ss_family == AF_INET)
        return pb_auth_local_addr_is(false,
            (const uint8_t *)&((const struct sockaddr_in *)&local)->sin_addr, ap_ip);
    if (local.ss_family == AF_INET6)   // dual-stack socket: IPv4 peers show as ::ffff:a.b.c.d
        return pb_auth_local_addr_is(true,
            ((const struct sockaddr_in6 *)&local)->sin6_addr.s6_addr, ap_ip);
    return false;
}

// The session ID of the db_session cookie of the request, if it is a live
// session. A Cookie header longer than the buffer gives no session.
static bool request_session(httpd_req_t *req, uint8_t id[PB_AUTH_SESSION_ID_LEN])
{
    char c[256];
    size_t clen = httpd_req_get_hdr_value_len(req, "Cookie");
    if (clen >= sizeof c) {
        ESP_LOGW(TAG, "auth: a Cookie header of %u bytes is too long: no session", (unsigned)clen);
        return false;
    }
    if (clen == 0 || httpd_req_get_hdr_value_str(req, "Cookie", c, sizeof c) != ESP_OK
            || !pb_auth_cookie_session(c, id))
        return false;
    taskENTER_CRITICAL(&s_session_mux);
    bool live = pb_auth_session_find(&s_sessions, id);
    taskEXIT_CRITICAL(&s_session_mux);
    return live;
}

static pb_auth_result_t auth_check_kind(httpd_req_t *req, bool is_read)
{
    if (is_read && !s_read_auth) return PB_AUTH_OK;   // reads are open, as in v2
    // Zero-filled: the compare reads only up to each length, but keep both clean.
    char tok[PB_AUTH_TOKEN_MAX + 1] = {0};
    pb_httpd_ctl_token(tok, sizeof tok);

    // Read the custom header. Its mere presence defeats cross-origin HTML forms
    // (which cannot set custom headers); a configured token additionally pins the
    // value. Absent header, or one too long to be a valid (<=64 char) token, fails.
    char hv[PB_AUTH_TOKEN_MAX + 1] = {0};
    size_t hlen = httpd_req_get_hdr_value_len(req, PB_AUTH_HEADER);
    bool present = hlen > 0 && hlen < sizeof hv &&
        httpd_req_get_hdr_value_str(req, PB_AUTH_HEADER, hv, sizeof hv) == ESP_OK &&
        hv[0] != '\0';

    // Authorization: Bearer TOKEN, for a client with no custom header
    // (Prometheus). A form cannot set it, so it is also a CSRF gate.
    char authz[PB_AUTH_TOKEN_MAX + 16] = {0};
    char bearer[PB_AUTH_TOKEN_MAX + 1] = {0};
    size_t alen = httpd_req_get_hdr_value_len(req, "Authorization");
    bool bearer_present = alen > 0 && alen < sizeof authz &&
        httpd_req_get_hdr_value_str(req, "Authorization", authz, sizeof authz) == ESP_OK &&
        pb_auth_bearer(authz, bearer, sizeof bearer);
    uint8_t sid[PB_AUTH_SESSION_ID_LEN];

    pb_auth_input_t in = {
        .header_present = present,
        .token_set = tok[0] != '\0',
        .token_match = tok[0] != '\0' &&
            ((present && pb_auth_token_equal(hv, strlen(hv), tok, strlen(tok)))
             || (bearer_present && pb_auth_token_equal(bearer, strlen(bearer), tok, strlen(tok)))),
        .require_token = REQUIRE_TOKEN,
        .bearer_present = bearer_present,
        .session_valid = request_session(req, sid),
        .is_read = is_read,
        .read_auth = s_read_auth,
    };
    if (REQUIRE_TOKEN && tok[0] == '\0') {
        // Only needed for the require-token decision. Else keep the strict values.
        in.lan_reachable = sta_associated();
        in.on_setup_ap = request_on_setup_ap(req);
    } else {
        in.lan_reachable = true;
    }
#ifdef CONFIG_DB_AUTH_LOCKOUT
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    taskENTER_CRITICAL(&s_lockout_mux);
    in.locked_out = pb_auth_lockout_active(&s_lockout, &s_lockout_cfg, now_ms);
    taskEXIT_CRITICAL(&s_lockout_mux);
#endif
    pb_auth_result_t r = pb_auth_decide(&in);
#ifdef CONFIG_DB_AUTH_LOCKOUT
    if (r == PB_AUTH_MISMATCH) {
        taskENTER_CRITICAL(&s_lockout_mux);
        bool started = pb_auth_lockout_fail(&s_lockout, &s_lockout_cfg, now_ms);
        taskEXIT_CRITICAL(&s_lockout_mux);
        if (started)
            ESP_LOGW(TAG, "auth: %d wrong tokens in %d s; all auth checks fail for %d s",
                     CONFIG_DB_AUTH_LOCKOUT_MAX_FAILS, CONFIG_DB_AUTH_LOCKOUT_WINDOW_S,
                     CONFIG_DB_AUTH_LOCKOUT_DURATION_S);
    }
#endif
    if (r != PB_AUTH_OK) {
        // One line for each refusal. A refused request leaves no other trace on the device.
        // "cookie=1" with "missing": the browser sent a session that the device does not
        // know, for example after a restart (the sessions are in RAM).
        ESP_LOGI(TAG, "auth: %s %s refused: %s cookie=%d", http_method_str(req->method), req->uri,
                 pb_auth_result_str(r), httpd_req_get_hdr_value_len(req, "Cookie") > 0);
    }
    return r;
}

static pb_auth_result_t auth_check(httpd_req_t *req)
{
    return auth_check_kind(req, false);
}

pb_auth_result_t pb_httpd_auth_check(httpd_req_t *req)
{
    return auth_check(req);
}

bool pb_httpd_read_auth(void)
{
    return s_read_auth;
}

esp_err_t pb_httpd_set_read_auth(bool on)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("app_nvs", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(h, READ_AUTH_KEY, on);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) s_read_auth = on;
    return err;
}

static void read_auth_load(void)
{
    s_read_auth = false;
    nvs_handle_t h;
    if (nvs_open("app_nvs", NVS_READONLY, &h) != ESP_OK) return;
    uint8_t v;
    if (nvs_get_u8(h, READ_AUTH_KEY, &v) == ESP_OK) s_read_auth = v != 0;
    nvs_close(h);
}

pb_auth_result_t pb_httpd_login(httpd_req_t *req, const char *token,
                                char cookie[PB_AUTH_SESSION_ID_LEN * 2 + 1])
{
    char tok[PB_AUTH_TOKEN_MAX + 1] = {0};
    pb_httpd_ctl_token(tok, sizeof tok);
    bool locked = false;
#ifdef CONFIG_DB_AUTH_LOCKOUT
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    taskENTER_CRITICAL(&s_lockout_mux);
    locked = pb_auth_lockout_active(&s_lockout, &s_lockout_cfg, now_ms);
    taskEXIT_CRITICAL(&s_lockout_mux);
#endif
    const char *t = token ? token : "";
    pb_auth_result_t r = pb_auth_login_decide(
        httpd_req_get_hdr_value_len(req, PB_AUTH_HEADER) > 0, tok[0] != '\0', locked,
        pb_auth_token_equal(t, strlen(t), tok, strlen(tok)));
    if (r == PB_AUTH_MISMATCH) {
#ifdef CONFIG_DB_AUTH_LOCKOUT
        taskENTER_CRITICAL(&s_lockout_mux);
        (void)pb_auth_lockout_fail(&s_lockout, &s_lockout_cfg, now_ms);
        taskEXIT_CRITICAL(&s_lockout_mux);
#endif
        ESP_LOGW(TAG, "auth: login with a wrong token");
    }
    if (r != PB_AUTH_OK) return r;
    uint8_t id[PB_AUTH_SESSION_ID_LEN];
    for (size_t i = 0; i < sizeof id; i += 4) {
        uint32_t r = esp_random();   // the hardware RNG: Wi-Fi is on
        memcpy(id + i, &r, 4);
    }
    taskENTER_CRITICAL(&s_session_mux);
    pb_auth_session_add(&s_sessions, id);
    taskEXIT_CRITICAL(&s_session_mux);
    pb_auth_session_hex(id, cookie);
    ESP_LOGI(TAG, "auth: a new session");
    return PB_AUTH_OK;
}

void pb_httpd_logout(httpd_req_t *req)
{
    uint8_t id[PB_AUTH_SESSION_ID_LEN];
    if (!request_session(req, id)) return;
    taskENTER_CRITICAL(&s_session_mux);
    pb_auth_session_remove(&s_sessions, id);
    taskEXIT_CRITICAL(&s_session_mux);
}

bool pb_httpd_signed_in(httpd_req_t *req)
{
    uint8_t id[PB_AUTH_SESSION_ID_LEN];
    return request_session(req, id);
}

bool pb_httpd_auth_ok(httpd_req_t *req)
{
    return auth_check(req) == PB_AUTH_OK;
}

esp_err_t pb_httpd_set_ctl_token(const char *token)
{
    if (token && token[0] && !pb_auth_token_valid(token)) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open("app_nvs", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = (token && token[0])
        ? nvs_set_str(h, "ctl_token", token)
        : nvs_erase_key(h, "ctl_token");
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;   // clearing an already-empty token
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        // A new token or no token: the sessions of the old token end.
        taskENTER_CRITICAL(&s_session_mux);
        pb_auth_sessions_clear(&s_sessions);
        taskEXIT_CRITICAL(&s_session_mux);
    }
    return err;
}

// Reject a mutating request lacking a valid PB_AUTH_HEADER (403), with no token
// in a build that requires one (403), or during an auth lockout (429). Returns
// true when the caller should stop (already responded). The caller must then
// return ESP_FAIL: see pb_httpd.h.
bool pb_httpd_auth_reject(httpd_req_t *req)
{
    pb_auth_result_t r = auth_check(req);
    if (r == PB_AUTH_OK) return false;
    httpd_resp_set_type(req, "application/json");
    if (r == PB_AUTH_TOKEN_REQUIRED) {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_sendstr(req,
            "{\"ok\":false,\"error\":\"token_required\","
            "\"message\":\"no control token is set: set a token first, from the setup AP "
            "(setup form or POST /api/v2/token)\"}");
    } else if (r == PB_AUTH_LOCKED) {
        httpd_resp_set_status(req, "429 Too Many Requests");
        httpd_resp_sendstr(req,
            "{\"ok\":false,\"error\":\"auth_locked\","
            "\"message\":\"too many wrong tokens: auth is locked for a short time\"}");
    } else {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_sendstr(req,
            "{\"ok\":false,\"error\":\"auth_failed\","
            "\"message\":\"missing/invalid " PB_AUTH_HEADER " header\"}");
    }
    return true;
}

static const char *ntc_status_str(pb_ntc_status_t s)
{
    switch (s) {
        case PB_NTC_OK:    return "ok";
        case PB_NTC_OPEN:  return "open";
        case PB_NTC_SHORT: return "short";
        default:           return "uninit";
    }
}

// Add a number rounded to 1 decimal (as a raw JSON literal so cJSON doesn't emit
// full float precision), or JSON null when the value is non-finite.
static void add_num1(cJSON *o, const char *key, float v)
{
    if (!isfinite(v)) { cJSON_AddNullToObject(o, key); return; }
    char b[16];
    snprintf(b, sizeof b, "%.1f", (double)v);
    cJSON_AddRawToObject(o, key, b);
}

// Add integer tenths of a degree as a 1-decimal JSON number (no float math).
static void add_dc(cJSON *o, const char *key, int32_t dc)
{
    char b[16];
    int32_t a = dc < 0 ? -dc : dc;
    snprintf(b, sizeof b, "%s%ld.%ld", dc < 0 ? "-" : "", (long)(a / 10), (long)(a % 10));
    cJSON_AddRawToObject(o, key, b);
}

static void add_num3(cJSON *o, const char *key, float v)
{
    char b[20];
    snprintf(b, sizeof b, "%.3f", (double)v);
    cJSON_AddRawToObject(o, key, b);
}

static const char *fan_reason(const pb_policy_snapshot_t *s)
{
    if (s->fault_latched || s->inhibited) return "fault";
    if (s->thermal_purge) return "thermal_purge";
    if (s->heater_demand) return "heater";
    if (s->auto_filtering) return "auto_filter";   // AUTO fan-only band (no heat)
    if (s->effective_fan_percent) return "requested";
    return "off";
}

static cJSON *state_json(const pb_policy_snapshot_t *s)
{
    cJSON *o = cJSON_CreateObject();
    if (!o) return NULL;
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    cJSON_AddStringToObject(o, "device_id", s_device_id);
    cJSON_AddStringToObject(o, "boot_id", s_boot_id);
    cJSON_AddStringToObject(o, "firmware", esp_app_get_description()->version);
    cJSON_AddStringToObject(o, "reset_reason",
                            pb_metrics_reset_reason_str(pb_metrics_reset_reason()));
    cJSON_AddNumberToObject(o, "state_revision", s->state_revision);
    cJSON_AddStringToObject(o, "mode", pb_policy_mode_str(s->mode));
    cJSON_AddStringToObject(o, "source", pb_policy_source_str(s->source));

    cJSON *target = cJSON_AddObjectToObject(o, "target");
    add_num1(target, "requested_c", s->requested_target_c);
    add_num1(target, "effective_c", s->effective_target_c);
    add_num1(target, "maximum_c", pb_heater_get_max_target_c());
    cJSON_AddStringToObject(target, "source",
                            pb_policy_target_source_str(s->target_source));
    // The follow range result of a printer chamber target; null for other sources.
    if (s->follow_status != PB_FOLLOW_NONE) {
        cJSON *follow = cJSON_AddObjectToObject(target, "follow");
        add_num1(follow, "requested_c", s->follow_requested_c);
        add_num1(follow, "applied_c", s->follow_applied_c);
        cJSON_AddStringToObject(follow, "status", pb_follow_status_str(s->follow_status));
    } else {
        cJSON_AddNullToObject(target, "follow");
    }

    cJSON *config = cJSON_AddObjectToObject(o, "config");
    add_num1(config, "max", pb_heater_get_max_target_c());
    add_num1(config, "max_abs", PB_HEATER_ABS_MAX_TARGET_C);
    cJSON_AddNumberToObject(
        config, "comms_ms", pb_heater_get_comms_timeout_ms());

    cJSON *heater = cJSON_AddObjectToObject(o, "heater");
    pb_heater_telemetry_t heater_telemetry;
    pb_heater_get_telemetry(&heater_telemetry);
    cJSON_AddBoolToObject(heater, "demand", s->heater_demand);
    cJSON_AddBoolToObject(heater, "output", s->heater_output);
    add_num3(heater, "commanded_duty", heater_telemetry.commanded_duty);
    add_num3(heater, "approach_limit", heater_telemetry.approach_limit);
    cJSON_AddStringToObject(
        heater, "constraint",
        pb_heater_constraint_str(heater_telemetry.constraint));
    cJSON_AddStringToObject(
        heater, "method",
        pb_heater_get_method() == PB_HEATER_METHOD_PID ? "pid" : "bangbang");

    cJSON *fan = cJSON_AddObjectToObject(o, "fan");
    cJSON_AddNumberToObject(fan, "requested_percent", s->requested_fan_percent);
    cJSON_AddNumberToObject(fan, "effective_percent", s->effective_fan_percent);
    cJSON_AddStringToObject(fan, "reason", fan_reason(s));

    cJSON *sensors = cJSON_AddObjectToObject(o, "sensors");
    cJSON *chamber = cJSON_AddObjectToObject(sensors, "chamber");
    add_num1(chamber, "temperature_c", s->chamber_c);
    cJSON_AddStringToObject(chamber, "status", ntc_status_str(s->chamber_status));
    cJSON *ptc = cJSON_AddObjectToObject(sensors, "ptc");
    add_num1(ptc, "temperature_c", s->ptc_c);
    cJSON_AddStringToObject(ptc, "status", ntc_status_str(s->ptc_status));

    cJSON *environment = cJSON_AddObjectToObject(o, "environment");
    // Active control source (klipper/bambu/ha). Read from NVS; since /setup reboots
    // on save, this matches the running source except for the sub-second window
    // between a save and the reboot. Lets the dashboard label the printer/source row.
    dc_ctl_source_t ctl_src = dc_source_get();
    cJSON_AddStringToObject(environment, "control_source", dc_source_str(ctl_src));
    // Source capability: filament-aware (AUTO follows the filament zone) vs bed-follow
    // (AUTO follows the bed setpoint). The dashboard's AUTO card keys off this.
    cJSON_AddBoolToObject(environment, "source_has_filament", dc_source_has_filament(ctl_src));

    if (ctl_src == DC_SRC_BAMBU) {
        // Surface the active print's filament so the dashboard status card can show
        // "Filament: PETG" while a Bambu print runs (Bambu-only; Klipper drives the
        // chamber via macros and reports no filament here).
        dc_bambu_status_t bs;
        if (dc_bambu_get_status(&bs) == ESP_OK) {
            cJSON_AddBoolToObject(environment, "bambu_printing", bs.printing);
            if (bs.printing && bs.filament[0])
                cJSON_AddStringToObject(environment, "bambu_filament", bs.filament);

            // Diagnostic view of the printer's own chamber sensor. dc_bambu
            // invalidates chamber_temp when its sample is stale, so the API emits
            // JSON null rather than letting an old value masquerade as live data.
            // The local DragonBreath NTC/PTC remain the safety-authoritative sensors.
            add_num1(environment, "printer_chamber_temperature_c", bs.chamber_temp);
            if (bs.chamber_temp_age_ms == UINT32_MAX)
                cJSON_AddNullToObject(environment, "printer_chamber_age_ms");
            else
                cJSON_AddNumberToObject(environment, "printer_chamber_age_ms",
                                        bs.chamber_temp_age_ms);
        }
    } else if (ctl_src == DC_SRC_KLIPPER) {
        // Klipper now follows filament zones too: surface Moonraker's active-print
        // material so the dashboard shows "Filament: ABS" and which zone AUTO follows.
        // Show it whenever Moonraker has resolved it (it's only set during a print),
        // not gated on the strict PRINTING sub-state.
        dc_moonraker_status_t ms;
        if (dc_moonraker_get_status(&ms) == ESP_OK && ms.material[0])
            cJSON_AddStringToObject(environment, "material", ms.material);
    } else if (ctl_src == DC_SRC_PRUSA) {
        // PrusaLink's loaded filament (set only while a print is active), same
        // "material" field as Klipper so the dashboard shows "Filament: PETG"
        // and which zone AUTO follows.
        dc_prusa_status_t ps;
        if (dc_prusa_get_status(&ps) == ESP_OK && ps.material[0])
            cJSON_AddStringToObject(environment, "material", ps.material);
    }
    cJSON_AddBoolToObject(environment, "moonraker_connected", s->moonraker_connected);
    add_num1(environment, "bed_temperature_c", s->bed_c);
    add_num1(environment, "bed_target_c", s->bed_target_c);
    cJSON_AddBoolToObject(environment, "auto_engaged", s->auto_engaged);
    cJSON_AddBoolToObject(environment, "auto_filtering", s->auto_filtering);
    // The Klipper [dragonbreath] helper is installed (mode-independent) so the
    // dashboard can warn AUTO is unavailable before arming; auto_blocked_by_helper
    // is the narrower "AUTO armed but held off right now" case.
    cJSON_AddBoolToObject(environment, "klipper_helper_present", s->klipper_helper_present);
    cJSON_AddBoolToObject(environment, "auto_blocked_by_helper", s->auto_blocked_by_helper);
    add_num1(environment, "auto_bed_threshold_c", s->auto_bed_threshold_c);

    cJSON *drying = cJSON_AddObjectToObject(o, "drying");
    cJSON_AddBoolToObject(drying, "active", s->drying);
    cJSON_AddNumberToObject(drying, "remaining_seconds", s->drying_remaining_s);

    // Time to the end of a POWER_ON run with a deadline (a timed web run or a
    // front-panel run). 0: no deadline (not POWER_ON, or a lease run).
    cJSON *power_on = cJSON_AddObjectToObject(o, "power_on");
    cJSON_AddNumberToObject(power_on, "remaining_seconds", s->power_on_remaining_s);

    cJSON *control = cJSON_AddObjectToObject(o, "control");
    cJSON *lease = cJSON_AddObjectToObject(control, "lease");
    cJSON_AddBoolToObject(lease, "active", s->lease_active);
    if (s->lease_active) {
        cJSON_AddStringToObject(lease, "owner", s->lease_owner);
        cJSON_AddNumberToObject(lease, "expires_in_ms", s->lease_expires_ms);
    } else {
        cJSON_AddNullToObject(lease, "owner");
        cJSON_AddNumberToObject(lease, "expires_in_ms", 0);
    }

    // Remembered mode parameters: what a mode is re-armed with when the caller
    // supplies no values of its own (front-panel buttons), and what the UI
    // pre-fills from. These persist across reboot; active state never does.
    cJSON *pj = cJSON_AddObjectToObject(o, "params");
    add_num1(pj, "manual_target_c", s->params.manual_target_c);
    add_num1(pj, "auto_target_c", s->params.auto_target_c);
    add_num1(pj, "auto_bed_threshold_c", s->params.auto_bed_threshold_c);
    add_num1(pj, "dry_target_c", s->params.dry_target_c);
    cJSON_AddNumberToObject(pj, "dry_hours", s->params.dry_hours);
    add_num1(pj, "filter_temp_c", s->params.filter_temp_c);
    cJSON_AddBoolToObject(pj, "filter_auto_enable", s->params.filter_auto_enable);
    cJSON_AddBoolToObject(pj, "auto_follow_bed", s->params.auto_follow_bed);
    cJSON_AddNumberToObject(pj, "follow_min_c", s->params.follow_min_c);
    cJSON_AddNumberToObject(pj, "follow_max_c", s->params.follow_max_c);
    cJSON_AddStringToObject(pj, "follow_above_max",
                            s->params.follow_ignore_above ? "ignore" : "clamp");

    // First-heat check (docs/SAFETY.md). `state` is this session, `stored` the
    // NVS result, `stock_hint` the stock firmware's ntc_bit (never applied).
    pb_heater_first_heat_t fh;
    pb_heater_get_first_heat(&fh);
    cJSON *first_heat = cJSON_AddObjectToObject(o, "first_heat");
    cJSON_AddStringToObject(first_heat, "state", pb_heater_first_heat_state_str(fh.state));
    add_dc(first_heat, "ptc_rise_c", fh.ptc_rise_dc);
    add_dc(first_heat, "ch_rise_c", fh.ch_rise_dc);
    cJSON_AddNumberToObject(first_heat, "on_ms", fh.on_ms);
    cJSON_AddStringToObject(first_heat, "stored", pb_heater_first_heat_stored_str(fh.stored));
    cJSON_AddStringToObject(first_heat, "stock_hint", pb_heater_first_heat_stock_str(fh.stock_hint));
    cJSON_AddNumberToObject(first_heat, "restarts", fh.restarts);
    cJSON_AddNumberToObject(first_heat, "skipped", fh.skipped);
    cJSON_AddNumberToObject(first_heat, "uncertain_streak", fh.uncertain_streak);
    cJSON_AddBoolToObject(first_heat, "enforced", fh.enforced);
    // A "wrong_roles" result has two causes. Only one of them is fixed by a swap.
    if (fh.stored == PB_FH_STORED_WRONG_ROLES)
        cJSON_AddStringToObject(first_heat, "advice",
            "Check the plugs first. Apply the swap only if the chamber and PTC plugs are "
            "crossed. If the PTC sensor is loose or not on the element, repair it instead.");
    else
        cJSON_AddNullToObject(first_heat, "advice");
    cJSON_AddStringToObject(pj, "boot_mode", pb_policy_boot_mode_str(s->params.boot_mode));

    cJSON *safety = cJSON_AddObjectToObject(o, "safety");
    cJSON_AddBoolToObject(safety, "fault_latched", s->fault_latched);
    cJSON_AddBoolToObject(safety, "inhibited", s->inhibited);
    if (s->fault_reason[0])
        cJSON_AddStringToObject(safety, "reason", s->fault_reason);
    else
        cJSON_AddNullToObject(safety, "reason");
    return o;
}

static esp_err_t send_json(httpd_req_t *req, cJSON *o)
{
    char *out = cJSON_PrintUnformatted(o);
    if (!out) {
        cJSON_Delete(o);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t r = httpd_resp_sendstr(req, out);
    cJSON_free(out);
    cJSON_Delete(o);
    return r;
}

static esp_err_t api_error(
    httpd_req_t *req,
    const char *status,
    const char *code,
    const char *message,
    const char *request_id)
{
    cJSON *o = cJSON_CreateObject();
    if (!o) return ESP_FAIL;
    cJSON_AddBoolToObject(o, "ok", false);
    cJSON_AddStringToObject(o, "error", code);
    cJSON_AddStringToObject(o, "message", message);
    if (request_id) cJSON_AddStringToObject(o, "request_id", request_id);
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    cJSON_AddItemToObject(o, "state", state_json(&snap));
    httpd_resp_set_status(req, status);
    return send_json(req, o);
}

// Body bytes that the handler of the current request read. The httpd task
// serves one request at a time, so one counter is enough.
static size_t s_body_read;

_Static_assert(PB_HTTPD_BODY_RECV_TIMEOUT == HTTPD_SOCK_ERR_TIMEOUT, "timeout code");

static int body_recv(void *ctx, char *buf, size_t len)
{
    int got = httpd_req_recv((httpd_req_t *)ctx, buf, len);
    if (got > 0) s_body_read += (size_t)got;
    return got;
}

bool pb_httpd_read_body(httpd_req_t *req, char *buf, size_t len)
{
    return pb_httpd_read_body_bounded(body_recv, esp_timer_get_time, req, buf, len,
                                      PB_HTTPD_BODY_LIMITS);
}

// The handlers of the routes from pb_httpd_register_route(). ROUTES_MAX must
// be at least the number of product routes: 27 on upstream main, 28 on the
// fork (anya adds /metrics), and the /api/v3 routes. The margin is for new
// routes. tests/check_openapi_routes.py fails if fewer than 4 are free.
#define ROUTES_MAX 64
typedef struct {
    esp_err_t (*handler)(httpd_req_t *req);
    void *user_ctx;
    const char *uri;   // the registered pattern: the http_route label
} route_t;
static route_t s_routes[ROUTES_MAX];
static size_t s_route_count;

// The read gate of read_auth, for each product route. 403 or 429, in the
// error format of the API version of the path.
static bool read_reject(httpd_req_t *req)
{
    if (req->method != HTTP_GET || !s_read_auth) return false;
    pb_auth_result_t r = auth_check_kind(req, true);
    if (r == PB_AUTH_OK) return false;
    bool v3 = strncmp(req->uri, "/api/v3/", 8) == 0;
    const char *code = pb_v3_error_code_str(r == PB_AUTH_LOCKED ? PB_V3_ERROR_CODE_AUTH_LOCKED
                                                                 : PB_V3_ERROR_CODE_AUTH_FAILED);
    char body[160];
    if (v3) snprintf(body, sizeof body, "{\"error\":\"%s\"}", code);
    else snprintf(body, sizeof body, "{\"ok\":false,\"error\":\"%s\",\"message\":\"read_auth is on: "
                  "send a session cookie or the token\"}", code);
    httpd_resp_set_status(req, r == PB_AUTH_LOCKED ? "429 Too Many Requests" : "403 Forbidden");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_sendstr(req, body);
    return true;
}

_Static_assert(PB_HTTPD_RESULT_OK == ESP_OK && PB_HTTPD_RESULT_FAIL == ESP_FAIL, "handler results");

// The result for httpd: a small unread rest is read first, so that a refusal reaches the
// client (pb_httpd_body_finish()). start_us: the start of the request.
static esp_err_t route_finish(httpd_req_t *req, esp_err_t err, int64_t start_us)
{
    return pb_httpd_body_finish(err, req->content_len, s_body_read, API_BODY_MAX,
                                esp_timer_get_time() - start_us, body_recv, esp_timer_get_time, req,
                                PB_HTTPD_BODY_LIMITS);
}

// http_server_request_duration_seconds. Only the httpd task changes the table and copies
// it for /metrics, so it needs no lock.
static pb_metrics_http_t s_http;

void pb_httpd_http_stats(pb_metrics_http_t *out) { *out = s_http; }

// The status code of the response of the current request. 0: nothing sent yet. httpd keeps
// the status in a private struct and has no getter, so the send function of the socket
// reads it from the status line. The send function stays on the socket for the session,
// and the event stream tasks also send through it. Thus only a send on the socket of the
// current request (s_status_fd) counts. Atomics: the stream tasks read s_status_fd.
static uint16_t s_resp_status;
static int s_status_fd = -1;
// An events handler gave its socket to a stream task, which sends the 200 later.
static bool s_stream_started;

void pb_httpd_stream_started(void) { s_stream_started = true; }

// The send function of a socket with a route of pb_httpd_register_route(). It is the body
// of httpd_default_send() and httpd_sock_err() of ESP-IDF v6.1.1 (httpd_txrx.c L776-810),
// which ESP-IDF does not export, plus the status capture. If a TLS server comes, this
// override replaces its send function: then this approach does not work.
// https://github.com/espressif/esp-idf/blob/v6.1.1/components/esp_http_server/src/httpd_txrx.c#L776-L810
static int status_capture_send(httpd_handle_t hd, int sockfd, const char *buf, size_t len, int flags)
{
    (void)hd;
    if (buf == NULL) return HTTPD_SOCK_ERR_INVALID;
    int ret = send(sockfd, buf, len, flags);
    uint16_t cur = __atomic_load_n(&s_resp_status, __ATOMIC_RELAXED);
    uint16_t next = pb_metrics_http_capture(cur, __atomic_load_n(&s_status_fd, __ATOMIC_RELAXED),
                                            sockfd, buf, len, ret);
    if (next != cur) __atomic_store_n(&s_resp_status, next, __ATOMIC_RELAXED);
    if (ret >= 0) return ret;
    ESP_LOGW(TAG, "error in send : %d", errno);
    switch (errno) {
    case EAGAIN:
    case EINTR:
        return HTTPD_SOCK_ERR_TIMEOUT;
    case EINVAL:
    case EBADF:
    case EFAULT:
    case ENOTSOCK:
        return HTTPD_SOCK_ERR_INVALID;
    default:
        return HTTPD_SOCK_ERR_FAIL;
    }
}

static esp_err_t route_handler(httpd_req_t *req)
{
    const int64_t start_us = esp_timer_get_time();
    s_body_read = 0;
    const int fd = httpd_req_to_sockfd(req);
    __atomic_store_n(&s_resp_status, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&s_status_fd, fd, __ATOMIC_RELAXED);
    s_stream_started = false;
    httpd_sess_set_send_override(req->handle, fd, status_capture_send);
    const route_t *route = req->user_ctx;
    esp_err_t err;
    if (read_reject(req)) {
        err = route_finish(req, ESP_FAIL, start_us);
    } else {
        req->user_ctx = route->user_ctx;
        err = route_finish(req, route->handler(req), start_us);
    }
    __atomic_store_n(&s_status_fd, -1, __ATOMIC_RELAXED);
    uint16_t status = __atomic_load_n(&s_resp_status, __ATOMIC_RELAXED);
    // A stream: the duration is the time to the handoff, and the 200 comes from the task.
    if (status == 0 && s_stream_started && err == ESP_OK) status = 200;
    pb_metrics_http_record(&s_http, route->uri, http_method_str(req->method), status,
                           (uint64_t)(esp_timer_get_time() - start_us));
    return err;
}

esp_err_t pb_httpd_register_route(httpd_handle_t server, const httpd_uri_t *uri)
{
    if (s_route_count >= ROUTES_MAX) {
        ESP_LOGE(TAG, "register %s: no free route slot", uri->uri);
        return ESP_ERR_NO_MEM;
    }
    route_t *route = &s_routes[s_route_count];
    *route = (route_t){ .handler = uri->handler, .user_ctx = uri->user_ctx, .uri = uri->uri };
    httpd_uri_t wrapped = *uri;
    wrapped.handler = route_handler;
    wrapped.user_ctx = route;
    esp_err_t err = httpd_register_uri_handler(server, &wrapped);
    if (err == ESP_OK) s_route_count++;
    return err;
}

static cJSON *recv_json(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > API_BODY_MAX) return NULL;
    char body[API_BODY_MAX + 1];
    if (!pb_httpd_read_body(req, body, req->content_len)) return NULL;
    body[req->content_len] = '\0';
    return cJSON_ParseWithLength(body, req->content_len);
}

cJSON *pb_httpd_recv_json(httpd_req_t *req)
{
    return recv_json(req);
}

static bool json_number(const cJSON *o, const char *key, double *out)
{
    cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble)) return false;
    *out = v->valuedouble;
    return true;
}

static esp_err_t info_get(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    cJSON_AddStringToObject(o, "device_id", s_device_id);
    cJSON_AddStringToObject(o, "boot_id", s_boot_id);
    cJSON_AddStringToObject(o, "firmware", esp_app_get_description()->version);
    cJSON_AddStringToObject(o, "project", esp_app_get_description()->project_name);
    cJSON *ui = cJSON_AddObjectToObject(o, "ui");
    cJSON_AddNumberToObject(ui, "schema", 1);
    cJSON_AddStringToObject(ui, "product", "dragonbreath");
    cJSON_AddStringToObject(ui, "display_name", "DragonBreath");
    // Divider reference resistor resolved from the GPIO19 strap (diagnostic): 82 or
    // 33 kOhm; a board whose strap floats comes up at the fail-safe 33 kOhm default.
    cJSON_AddNumberToObject(o, "rref_kohm", pb_ntc_rref_kohm());
    // Inactive OTA slot contents — lets the UI offer "Boot inactive slot" (revert to
    // stock if it holds a panda_breath image, or roll back to a previous DragonBreath
    // version). null if the slot is empty/unreadable.
    const esp_partition_t *inact = esp_ota_get_next_update_partition(NULL);
    esp_app_desc_t idesc;
    if (inact && esp_ota_get_partition_description(inact, &idesc) == ESP_OK) {
        cJSON *is = cJSON_AddObjectToObject(o, "inactive_slot");
        cJSON_AddStringToObject(is, "project", idesc.project_name);
        cJSON_AddStringToObject(is, "version", idesc.version);
        cJSON_AddStringToObject(is, "label", inact->label);
    } else {
        cJSON_AddNullToObject(o, "inactive_slot");
    }
    // Release repo for the shared UI's update check (dc_ui reads update.repo +
    // update.asset_prefix, queries GitHub's latest release, and notifies if newer).
    cJSON *upd = cJSON_AddObjectToObject(o, "update");
    cJSON_AddStringToObject(upd, "repo", "plastikman/DragonBreath");
    cJSON_AddStringToObject(upd, "asset_prefix", "dragonbreath-");
    cJSON *cap = cJSON_AddArrayToObject(o, "capabilities");
    cJSON_AddItemToArray(cap, cJSON_CreateString("power_on"));
    cJSON_AddItemToArray(cap, cJSON_CreateString("auto"));
    cJSON_AddItemToArray(cap, cJSON_CreateString("drying"));
    cJSON_AddItemToArray(cap, cJSON_CreateString("lease_heartbeat"));
    cJSON_AddItemToArray(cap, cJSON_CreateString("timed_power_on"));
    cJSON_AddItemToArray(cap, cJSON_CreateString("auto_follow_range"));
    cJSON_AddItemToArray(cap, cJSON_CreateString("sse"));
    return send_json(req, o);
}

static esp_err_t state_get(httpd_req_t *req)
{
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    return send_json(req, state_json(&snap));
}

_Static_assert(PB_REPLAY_ACTOR_LEN == PB_POLICY_OWNER_LEN, "replay actor id length");

// The replay cache keeps its responses on the heap (about 1-2 KB each, only
// after a command). The old static cache used 6.4 KB of RAM at all times.
static void replay_free(void *p) { cJSON_free(p); }
static pb_replay_t s_replay = { .free_fn = replay_free };

static esp_err_t send_command_success(
    httpd_req_t *req,
    const char *actor_id,
    const char *request_id,
    const char *lease_id,
    bool cache)
{
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddStringToObject(o, "request_id", request_id);
    if (lease_id && lease_id[0])
        cJSON_AddStringToObject(o, "lease_id", lease_id);
    cJSON_AddItemToObject(o, "state", state_json(&snap));
    char *out = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!out) return api_error(req, "500 Internal Server Error", "internal", "out of memory", request_id);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t r = httpd_resp_sendstr(req, out);
    if (cache)
        pb_replay_store(&s_replay, actor_id, request_id, snap.state_revision, out);  // takes out
    else
        cJSON_free(out);
    return r;
}

static esp_err_t policy_error(
    httpd_req_t *req,
    pb_policy_result_t result,
    const char *request_id)
{
    const char *status, *message;
    if (result == PB_POLICY_INVALID) {
        status = "400 Bad Request";
        message = "command rejected by authoritative policy";
    } else if (result == PB_POLICY_BUSY) {
        status = "409 Conflict";
        message = "manual filtration is idle-only; the heater is heating or cooling down";
    } else if (result == PB_POLICY_PERSIST_FAILED) {
        status = "500 Internal Server Error";
        message = "fault cleared in RAM but persisting it failed; the latch remains";
    } else {
        status = "409 Conflict";
        message = "command rejected by authoritative policy";
    }
    const char *code = result == PB_POLICY_INVALID
        ? "invalid_command" : pb_policy_result_str(result);
    return api_error(req, status, code, message, request_id);
}

static esp_err_t command_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    cJSON *root = recv_json(req);
    if (!root)
        return api_error(req, "400 Bad Request", "invalid_command", "invalid JSON body", NULL);

    cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "api_version");
    cJSON *rid = cJSON_GetObjectItemCaseSensitive(root, "request_id");
    cJSON *actor = cJSON_GetObjectItemCaseSensitive(root, "actor");
    cJSON *command = cJSON_GetObjectItemCaseSensitive(root, "command");
    cJSON *kind = cJSON_IsObject(actor)
        ? cJSON_GetObjectItemCaseSensitive(actor, "kind") : NULL;
    cJSON *actor_id = cJSON_IsObject(actor)
        ? cJSON_GetObjectItemCaseSensitive(actor, "id") : NULL;
    cJSON *name = cJSON_IsObject(command)
        ? cJSON_GetObjectItemCaseSensitive(command, "name") : NULL;

    char request_id_buf[65] = {0};
    const char *request_id = NULL;
    if (cJSON_IsString(rid) && rid->valuestring[0]
            && strlen(rid->valuestring) <= 64) {
        snprintf(request_id_buf, sizeof request_id_buf, "%s", rid->valuestring);
        request_id = request_id_buf;
    }
    if (!cJSON_IsNumber(version) || version->valuedouble != API_VERSION) {
        cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "unsupported_api_version",
                         "api_version must be 2", request_id);
    }
    if (!request_id
            || !cJSON_IsString(kind) || !cJSON_IsString(actor_id)
            || !actor_id->valuestring[0] || strlen(actor_id->valuestring) > PB_POLICY_OWNER_LEN
            || !cJSON_IsString(name)) {
        cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "invalid_command",
                         "request_id, actor.kind, actor.id, and command.name are required",
                         request_id);
    }
    char actor_id_buf[PB_POLICY_OWNER_LEN + 1];
    snprintf(actor_id_buf, sizeof actor_id_buf, "%s", actor_id->valuestring);
    db_source_t source;
    if (strcmp(kind->valuestring, "klipper") == 0) source = DB_SOURCE_KLIPPER;
    else if (strcmp(kind->valuestring, "web") == 0) source = DB_SOURCE_WEB;
    else {
        cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "invalid_command",
                         "actor.kind must be web or klipper", request_id);
    }

    const char *cmd = name->valuestring;
    bool cacheable = strcmp(cmd, "off") != 0
        && strcmp(cmd, "drying_stop") != 0
        && strcmp(cmd, "filter") != 0;
    const pb_replay_entry_t *prior = cacheable
        ? pb_replay_find(&s_replay, actor_id_buf, request_id) : NULL;
    if (prior) {
        pb_policy_snapshot_t snap;
        pb_policy_get_snapshot(&snap);
        cJSON_Delete(root);
        if (snap.state_revision == prior->revision) {
            httpd_resp_set_type(req, "application/json");
            httpd_resp_set_hdr(req, "Cache-Control", "no-store");
            return httpd_resp_sendstr(req, prior->response);
        }
        return api_error(req, "409 Conflict", "revision_conflict",
                         "request_id was already applied to an older state", request_id);
    }

    cJSON *expected = cJSON_GetObjectItemCaseSensitive(root, "expected_revision");
    uint32_t revision = PB_POLICY_REVISION_ANY;
    bool revision_valid = cJSON_IsNumber(expected) && expected->valuedouble >= 0
            && expected->valuedouble < UINT32_MAX
            && floor(expected->valuedouble) == expected->valuedouble;
    if (revision_valid)
        revision = (uint32_t)expected->valuedouble;

    pb_policy_result_t result = PB_POLICY_INVALID;
    double target = 0.0, threshold = 0.0, hours = 0.0, fan_percent = 0.0;
    cJSON *follow_bed_item = NULL;
    pb_policy_lease_t issued_lease = {0};
    if (strcmp(cmd, "off") == 0) {
        pb_policy_set_mode_off(source);
        result = PB_POLICY_OK; // revision intentionally ignored for safer action
    } else if (strcmp(cmd, "filter") == 0
            && json_number(command, "percent", &fan_percent)) {
        // Fan-only filtration: safe (no heat), idempotent, revision-independent.
        if (fan_percent < 0.0) fan_percent = 0.0;
        if (fan_percent > 100.0) fan_percent = 100.0;
        result = pb_policy_set_fan((uint8_t)(fan_percent + 0.5), source);
    } else if (!revision_valid) {
        result = PB_POLICY_INVALID;
    } else if (strcmp(cmd, "power_on") == 0
            && json_number(command, "target_c", &target)) {
        // Without "hours": a remote lease that the caller must heartbeat. With
        // "hours": a run that ends at a device deadline, with no lease. A present
        // but bad "hours" is rejected; it never falls back to the lease run.
        if (!cJSON_GetObjectItemCaseSensitive(command, "hours")) {
            result = pb_policy_set_power_on(
                (float)target, source, actor_id_buf, revision, &issued_lease);
        } else if (json_number(command, "hours", &hours)
                && pb_policy_power_on_hours_valid(hours)) {
            result = pb_policy_set_power_on_timed(
                (float)target, (uint8_t)hours, source, revision);
        }
    } else if (strcmp(cmd, "auto") == 0
            && json_number(command, "target_c", &target)
            && json_number(command, "bed_threshold_c", &threshold)) {
        follow_bed_item = cJSON_GetObjectItemCaseSensitive(command, "follow_bed");
        result = pb_policy_set_auto(
            (float)target, (float)threshold,
            cJSON_IsTrue(follow_bed_item), source, revision);
    } else if (strcmp(cmd, "drying_start") == 0
            && json_number(command, "target_c", &target)
            && json_number(command, "hours", &hours)
            && hours >= 1 && hours <= 12 && floor(hours) == hours) {
        result = pb_policy_start_drying(
            (float)target, (uint8_t)hours, source, revision);
    } else if (strcmp(cmd, "drying_stop") == 0) {
        pb_policy_stop_drying(source); // safer action, like OFF
        result = PB_POLICY_OK;
    } else if (strcmp(cmd, "clear_fault") == 0) {
        result = pb_policy_clear_fault(source, revision);
    }

    cJSON_Delete(root);
    if (result != PB_POLICY_OK) return policy_error(req, result, request_id);
    return send_command_success(
        req,
        actor_id_buf,
        request_id,
        issued_lease.id[0] ? issued_lease.id : NULL,
        cacheable);
}

static esp_err_t heartbeat_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    cJSON *root = recv_json(req);
    cJSON *version = root ? cJSON_GetObjectItemCaseSensitive(root, "api_version") : NULL;
    cJSON *lease_id = root ? cJSON_GetObjectItemCaseSensitive(root, "lease_id") : NULL;
    if (!root || !cJSON_IsNumber(version) || version->valuedouble != API_VERSION
            || !cJSON_IsString(lease_id)
            || strlen(lease_id->valuestring) != PB_POLICY_LEASE_ID_LEN) {
        if (root) cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "invalid_command",
                         "api_version 2 and exact lease_id are required", NULL);
    }
    pb_policy_lease_t lease = {0};
    memcpy(lease.id, lease_id->valuestring, PB_POLICY_LEASE_ID_LEN);
    cJSON_Delete(root);
    pb_policy_result_t result = pb_policy_heartbeat(&lease);
    if (result != PB_POLICY_OK) return policy_error(req, result, NULL);

    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddNumberToObject(o, "expires_in_ms", snap.lease_expires_ms);
    cJSON_AddNumberToObject(o, "state_revision", snap.state_revision);
    return send_json(req, o);
}

static esp_err_t health_get(httpd_req_t *req)
{
    wifi_ap_record_t ap = {0};
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    cJSON_AddStringToObject(o, "boot_id", s_boot_id);
    cJSON_AddNumberToObject(o, "uptime_ms", esp_timer_get_time() / 1000);
    cJSON_AddNumberToObject(o, "free_heap_bytes", esp_get_free_heap_size());
    cJSON_AddNumberToObject(o, "minimum_free_heap_bytes", esp_get_minimum_free_heap_size());
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        cJSON_AddNumberToObject(o, "wifi_rssi_dbm", ap.rssi);
        cJSON_AddNumberToObject(o, "wifi_channel", ap.primary);
    } else {
        cJSON_AddNullToObject(o, "wifi_rssi_dbm");
        cJSON_AddNullToObject(o, "wifi_channel");
    }
    portENTER_CRITICAL(&s_sse_mux);
    unsigned clients = s_sse_clients;
    portEXIT_CRITICAL(&s_sse_mux);
    cJSON_AddNumberToObject(o, "sse_clients", clients);
    return send_json(req, o);
}

static esp_err_t sse_send(
    httpd_req_t *req,
    const char *event,
    uint32_t id,
    const pb_policy_snapshot_t *snap)
{
    cJSON *o = state_json(snap);
    if (!o) return ESP_ERR_NO_MEM;
    char *json = cJSON_PrintUnformatted(o);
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

static void sse_task(void *arg)
{
    httpd_req_t *req = arg;
    int sockfd = httpd_req_to_sockfd(req);
    uint32_t last_revision = UINT32_MAX;
    int64_t last_telemetry_us = 0;
    for (;;) {
        // Detect a client that closed the stream (FIN) or reset it, so the SSE
        // slot is freed promptly instead of waiting for a telemetry send to fail.
        // A live client never sends on this stream, so MSG_PEEK is non-destructive:
        // 0 = peer closed, <0 with a real error = reset, EWOULDBLOCK = still alive.
        // (Keepalive, set on the httpd socket, backstops a peer that vanishes with
        // no FIN by erroring the socket after ~25 s of unacked traffic.)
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
            r = sse_send(req, "state", snap.state_revision, &snap);
            last_revision = snap.state_revision;
            last_telemetry_us = now;
        } else if (now - last_telemetry_us >= 2000000) {
            r = sse_send(req, "telemetry", UINT32_MAX, &snap);
            last_telemetry_us = now;
        }
        if (r != ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(250));
    }
    httpd_req_async_handler_complete(req);
    portENTER_CRITICAL(&s_sse_mux);
    s_sse_clients--;
    portEXIT_CRITICAL(&s_sse_mux);
    vTaskDelete(NULL);
}

bool pb_httpd_sse_slot_take(void)
{
    portENTER_CRITICAL(&s_sse_mux);
    bool full = s_sse_clients >= SSE_MAX_CLIENTS;
    if (!full) s_sse_clients++;
    portEXIT_CRITICAL(&s_sse_mux);
    return !full;
}

void pb_httpd_sse_slot_give(void)
{
    portENTER_CRITICAL(&s_sse_mux);
    s_sse_clients--;
    portEXIT_CRITICAL(&s_sse_mux);
}

static esp_err_t events_get(httpd_req_t *req)
{
    // The stream task takes the socket. route_handler() must not close it for
    // an unread body, so refuse a body here, before the stream starts.
    if (req->content_len > 0) {
        api_error(req, "400 Bad Request", "invalid_command", "an event stream request has no body", NULL);
        return ESP_FAIL;
    }
    portENTER_CRITICAL(&s_sse_mux);
    bool full = s_sse_clients >= SSE_MAX_CLIENTS;
    if (!full) s_sse_clients++;
    portEXIT_CRITICAL(&s_sse_mux);
    if (full)
        return api_error(req, "503 Service Unavailable", "busy",
                         "event stream client limit reached", NULL);

    httpd_req_t *async_req = NULL;
    if (httpd_req_async_handler_begin(req, &async_req) != ESP_OK) {
        portENTER_CRITICAL(&s_sse_mux);
        s_sse_clients--;
        portEXIT_CRITICAL(&s_sse_mux);
        return api_error(req, "503 Service Unavailable", "busy",
                         "cannot start event stream", NULL);
    }
    httpd_resp_set_type(async_req, "text/event-stream");
    httpd_resp_set_hdr(async_req, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(async_req, "Connection", "keep-alive");
    if (xTaskCreate(sse_task, "db_sse", 6144, async_req, 3, NULL) != pdPASS) {
        api_error(async_req, "503 Service Unavailable", "busy",
                  "cannot start event stream task", NULL);
        httpd_req_async_handler_complete(async_req);
        portENTER_CRITICAL(&s_sse_mux);
        s_sse_clients--;
        portEXIT_CRITICAL(&s_sse_mux);
        return ESP_OK;
    }
    pb_httpd_stream_started();
    return ESP_OK;
}

// Emit the current settings + their bounds as JSON (shared by GET /settings and
// the response to a successful POST /settings).
static esp_err_t settings_send(httpd_req_t *req)
{
    // Board's per-Rref foldback-cut default (shown as the slider's "auto" value).
    float fbdef_cut, fbdef_resume;
    pb_heater_foldback_thresholds(pb_ntc_rref_kohm(), &fbdef_cut, &fbdef_resume);
    pb_heater_first_heat_t fh;
    pb_heater_get_first_heat(&fh);
    pb_policy_params_t pp;
    pb_policy_get_params(&pp);
    char buf[920];
    int n = snprintf(buf, sizeof buf,
        "{\"max\":%.1f,\"max_min\":%.1f,\"max_abs\":%.1f,"
        "\"comms_ms\":%u,\"comms_ms_min\":%u,\"comms_ms_max\":%u,"
        "\"cool_release\":%.1f,\"cool_release_min\":%.1f,\"cool_release_max\":%.1f,"
        "\"fb_cut\":%.1f,\"fb_cut_default\":%.1f,\"fb_cut_min\":%.1f,\"fb_cut_max\":%.1f,"
        "\"filter_temp\":%.1f,\"filter_temp_min\":%.1f,\"filter_temp_max\":%.1f,"
        "\"filter_auto\":%s,"
        "\"follow_min\":%u,\"follow_max\":%u,\"follow_above\":\"%s\",\"follow_lowest\":%u,"
        "\"leds_enabled\":%s,"
        "\"boot_mode\":\"%s\","
        "\"swap_thermistors\":%s,\"swap_thermistors_active\":%s,"
        "\"first_heat_stored\":\"%s\",\"first_heat_stock_hint\":\"%s\"}",
        (double)pb_heater_get_max_target_c(),
        (double)PB_HEATER_MIN_TARGET_C,
        (double)PB_HEATER_ABS_MAX_TARGET_C,
        (unsigned)pb_heater_get_comms_timeout_ms(),
        (unsigned)PB_HEATER_COMMS_TIMEOUT_MS_MIN,
        (unsigned)PB_HEATER_COMMS_TIMEOUT_MS_MAX,
        (double)pb_heater_get_cool_release_c(),
        (double)PB_HEATER_COOL_RELEASE_MIN_C,
        (double)PB_HEATER_COOL_RELEASE_MAX_C,
        (double)pb_heater_get_fb_cut_c(),      // 0 = auto (using fb_cut_default below)
        (double)fbdef_cut,
        (double)PB_HEATER_FB_CUT_MIN_C,
        (double)PB_HEATER_FB_CUT_MAX_C,
        (double)pb_policy_get_filter_temp_c(),
        (double)PB_POLICY_FILTER_TEMP_MIN_C,
        (double)PB_POLICY_FILTER_TEMP_MAX_C,
        pb_policy_get_filter_auto_enable() ? "true" : "false",
        (unsigned)pp.follow_min_c, (unsigned)pp.follow_max_c,
        pp.follow_ignore_above ? "ignore" : "clamp",
        (unsigned)PB_POLICY_FOLLOW_LOWEST_C,
        pb_leds_get_enabled() ? "true" : "false",
        pb_policy_boot_mode_str(pp.boot_mode),
        pb_ntc_get_swap_thermistors() ? "true" : "false",
        pb_ntc_get_swap_thermistors_active() ? "true" : "false",
        pb_heater_first_heat_stored_str(fh.stored),
        pb_heater_first_heat_stock_str(fh.stock_hint));
    if (n < 0 || n >= (int)sizeof buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "settings too long");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, n);
}

// GET /settings — current runtime-configurable safety settings + their bounds.
// Read-only, no auth (same as /status).
static esp_err_t settings_get(httpd_req_t *req)
{
    return settings_send(req);
}

// POST /settings?max=<C>&comms_ms=<ms>&cool_release=<C>&fb_cut=<C>&leds_enabled=<0|1>&boot_mode=<off|auto|last>&swap_thermistors=<0|1>
//      &first_heat_rerun=1&first_heat_apply_swap=1 —
// update any subset. Auth-gated. Each field is optional; the safety values are
// clamped to the safe envelope by pb_heater's setters (the ceiling can never
// exceed 70 C; the comms deadman stays within [10s, 5min]; cool_release within
// [30, 65]). leds_enabled toggles the status-LED master enable. At least one
// recognized field must be present.
static esp_err_t settings_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;

    // The query of all fields is about 250 bytes. A longer query is an error,
    // not a silent cut: a cut can drop the last field or leave a half value.
    char q[384];
    esp_err_t qe = httpd_req_get_url_query_str(req, q, sizeof q);
    if (qe == ESP_ERR_HTTPD_RESULT_TRUNC) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "settings query too long");
        return ESP_FAIL;
    }
    if (qe != ESP_OK) {
        // Fall back to a query-style body ("max=60&comms_ms=30000"). Read all of
        // it: a part of the body can end in a part of a value ("max=6").
        size_t len = req->content_len;
        if (len >= sizeof q) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "settings body too long"); return ESP_FAIL; }
        if (len == 0 || !pb_httpd_read_body(req, q, len)) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no settings given"); return ESP_FAIL; }
        q[len] = '\0';
    }

    // Check every field first: a request with one bad field changes nothing.
    pb_httpd_settings_t s;
    const char *bad = pb_httpd_settings_parse(q, &s);
    if (bad) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, bad); return ESP_FAIL; }
    // Follow range of a printer chamber target: check it with the other fields,
    // against the max that this request leaves (the clamp of pb_heater), with the
    // stored range fitted under that max (a lower max pulls it down).
    pb_httpd_follow_t follow;
    {
        const float new_max = pb_httpd_settings_new_max(
            s.has_max, s.max, pb_heater_get_max_target_c(),
            PB_HEATER_MIN_TARGET_C, PB_HEATER_ABS_MAX_TARGET_C);
        pb_policy_params_t pp;
        pb_policy_get_params(&pp);
        pb_httpd_follow_t cur = { false, pp.follow_min_c, pp.follow_max_c,
                                  pp.follow_ignore_above };
        pb_policy_follow_fit(&cur.min_c, &cur.max_c, new_max);
        const char *ferr = pb_httpd_follow_from_query(httpd_query_key_value, q, &cur,
                                                      new_max, &follow);
        if (ferr) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, ferr); return ESP_FAIL; }
    }
    if (!s.has_max && !s.has_comms_ms && !s.has_cool_release && !s.has_fb_cut
            && !s.has_filter_temp && !s.has_filter_auto && !s.has_leds_enabled
            && !s.has_boot_mode && !s.has_swap
            && !s.has_first_heat_rerun && !s.has_first_heat_apply_swap
            && !follow.given) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no known settings (max, comms_ms, cool_release, fb_cut, filter_temp, filter_auto, follow_min, follow_max, follow_above, leds_enabled, boot_mode, swap_thermistors, first_heat_rerun, first_heat_apply_swap)");
        return ESP_FAIL;
    }
    // first_heat_apply_swap needs a stored "wrong_roles" result. Check it before
    // a field is applied.
    if (s.has_first_heat_apply_swap) {
        pb_heater_first_heat_t fh;
        pb_heater_get_first_heat(&fh);
        if (fh.stored != PB_FH_STORED_WRONG_ROLES)
            return api_error(req, "409 Conflict", "invalid_command",
                             "no stored first-heat wrong_roles result", NULL);
    }

    if (s.has_max) {
        pb_heater_set_max_target_c(s.max);                               // clamps + persists
        // A lower max pulls the stored follow range down to it (and persists it).
        pb_policy_follow_fit_to_max(pb_heater_get_max_target_c());
    }
    if (s.has_comms_ms) pb_heater_set_comms_timeout_ms(s.comms_ms);      // clamps + persists
    if (s.has_cool_release) pb_heater_set_cool_release_c(s.cool_release); // clamps + persists
    if (s.has_fb_cut) pb_heater_set_fb_cut_c(s.fb_cut);   // 0 clears override -> auto; else clamps [90,104] + persists
    // AUTO fan-only filtration band. filter_temp and filter_auto may arrive
    // together or singly; keep the unspecified half at its current value and apply
    // both through the one policy setter (which range-checks + persists).
    if (s.has_filter_temp || s.has_filter_auto) {
        float ft = s.has_filter_temp ? s.filter_temp : pb_policy_get_filter_temp_c();
        bool fa = s.has_filter_auto ? s.filter_auto : pb_policy_get_filter_auto_enable();
        if (pb_policy_set_filter_config(ft, fa) != PB_POLICY_OK)
            return api_error(req, "500 Internal Server Error", "internal",
                             "could not set the filtration band", NULL);
    }
    if (follow.given
            && pb_policy_set_follow_range(follow.min_c, follow.max_c, follow.ignore_above)
               != PB_POLICY_OK) {
        return api_error(req, "500 Internal Server Error", "internal",
                         "could not set the follow range", NULL);
    }
    if (s.has_leds_enabled && pb_leds_set_enabled(s.leds_enabled) != ESP_OK)   // persists; may fail
        return api_error(req, "500 Internal Server Error", "persist_failed",
                         "could not save LED setting", NULL);
    // What the device does after a reboot (see pb_boot_mode_t). Saved in the
    // call: a failed save must not report success, because flash decides the
    // next boot.
    if (s.has_boot_mode && pb_policy_set_boot_mode(s.boot_mode) != PB_POLICY_OK)
        return api_error(req, "500 Internal Server Error", "persist_failed",
                         "could not save boot mode", NULL);
    if (s.has_swap && pb_ntc_set_swap_thermistors(s.swap) != ESP_OK)
        return api_error(req, "500 Internal Server Error", "persist_failed",
                         "could not save thermistor mapping", NULL);
    // First-heat actions. apply_swap stages the swap for a stored "wrong_roles"
    // result (it applies after a reboot, like swap_thermistors). The swap is right
    // only if the plugs are crossed: the result can also mean a PTC sensor that is
    // not on the element (see first_heat.advice). The firmware never swaps itself.
    if (s.has_first_heat_apply_swap
            && pb_ntc_set_swap_thermistors(!pb_ntc_get_swap_thermistors_active()) != ESP_OK)
        return api_error(req, "500 Internal Server Error", "persist_failed",
                         "could not save thermistor mapping", NULL);
    if (s.has_first_heat_rerun && pb_heater_first_heat_rerun() != ESP_OK)
        return api_error(req, "500 Internal Server Error", "persist_failed",
                         "first-heat re-run applies, but could not be saved", NULL);
    return settings_send(req);   // echo the clamped result
}

// --- Sensor calibration (GET/POST /api/v2/calibration) ----------------------
// Per-channel temperature offset, hard-bounded to ±PB_NTC_OFFSET_MAX_C (±5 °C) in
// pb_ntc (on every set AND on NVS load). GET is read-only/open; POST is auth-gated.
static esp_err_t calibration_send(httpd_req_t *req)
{
    float ch_off  = pb_ntc_get_offset_c(PB_NTC_CHAMBER);
    float ptc_off = pb_ntc_get_offset_c(PB_NTC_PTC);
    // Live calibrated readings (NAN unless the last read was OK); the raw reading
    // is the calibrated value minus the applied offset, for the UI to show both.
    float ch_cal  = pb_ntc_last_status(PB_NTC_CHAMBER) == PB_NTC_OK
                    ? pb_ntc_smoothed_c(PB_NTC_CHAMBER) : NAN;
    float ptc_cal = pb_ntc_last_status(PB_NTC_PTC) == PB_NTC_OK
                    ? pb_ntc_smoothed_c(PB_NTC_PTC) : NAN;

    cJSON *o = cJSON_CreateObject();
    if (!o) { httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom"); return ESP_FAIL; }
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    add_num1(o, "chamber_offset_c", ch_off);
    add_num1(o, "ptc_offset_c", ptc_off);
    cJSON_AddNumberToObject(o, "min", -PB_NTC_OFFSET_MAX_C);
    cJSON_AddNumberToObject(o, "max",  PB_NTC_OFFSET_MAX_C);
    add_num1(o, "chamber_c", ch_cal);
    add_num1(o, "ptc_c", ptc_cal);
    add_num1(o, "chamber_raw_c", isfinite(ch_cal)  ? ch_cal  - ch_off  : NAN);
    add_num1(o, "ptc_raw_c",     isfinite(ptc_cal) ? ptc_cal - ptc_off : NAN);
    return send_json(req, o);
}

static esp_err_t calibration_get(httpd_req_t *req)
{
    return calibration_send(req);
}

// POST /api/v2/calibration — body {"chamber_offset_c":x,"ptc_offset_c":y} (either
// optional). Auth-gated. Each supplied offset is clamped to ±5 °C and persisted by
// pb_ntc; the clamped effective offsets are echoed back. At least one field required.
static esp_err_t calibration_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    cJSON *root = recv_json(req);
    if (!root)
        return api_error(req, "400 Bad Request", "invalid_command", "invalid JSON body", NULL);

    bool applied = false;
    double v;
    if (json_number(root, "chamber_offset_c", &v)) {
        if (pb_ntc_set_offset_c(PB_NTC_CHAMBER, (float)v) != ESP_OK) {   // clamps + persists
            cJSON_Delete(root);
            return api_error(req, "500 Internal Server Error", "persist_failed",
                             "could not save calibration", NULL);
        }
        applied = true;
    }
    if (json_number(root, "ptc_offset_c", &v)) {
        if (pb_ntc_set_offset_c(PB_NTC_PTC, (float)v) != ESP_OK) {       // clamps + persists
            cJSON_Delete(root);
            return api_error(req, "500 Internal Server Error", "persist_failed",
                             "could not save calibration", NULL);
        }
        applied = true;
    }
    cJSON_Delete(root);
    if (!applied)
        return api_error(req, "400 Bad Request", "invalid_command",
                         "chamber_offset_c and/or ptc_offset_c required", NULL);
    return calibration_send(req);   // echo the clamped offsets
}

// --- Filament chamber zones (Bambu) GET/POST /api/v2/zones ------------------
// The filament -> chamber-target map used by the heating-zones feature. GET is
// read-only/open; POST is auth-gated and applies live (no reboot). Values 0..max C,
// 0 = no zone. Shared by every filament-aware source (Bambu, Klipper, Prusa).
static esp_err_t zones_send(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    if (!o) { httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom"); return ESP_FAIL; }
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    cJSON_AddNumberToObject(o, "max", PB_HEATER_ABS_MAX_TARGET_C);
    cJSON_AddNumberToObject(o, "custom_max", DC_BAMBU_CUSTOM_MAX);
    cJSON *arr = cJSON_AddArrayToObject(o, "zones");
    dc_bambu_zone_t z[DC_BAMBU_ZONE_MAX];
    int n = dc_bambu_zone_get_all(z, DC_BAMBU_ZONE_MAX);
    for (int i = 0; i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "name", z[i].name);
        cJSON_AddNumberToObject(e, "target_c", z[i].target_c);
        cJSON_AddNumberToObject(e, "default_c", z[i].default_c);
        cJSON_AddBoolToObject(e, "custom", z[i].custom);
        cJSON_AddItemToArray(arr, e);
    }
    return send_json(req, o);
}

static esp_err_t zones_get(httpd_req_t *req) { return zones_send(req); }

// POST /api/v2/zones — {"name":"PETG","target_c":45} sets one, or
// {"zones":[{"name":..,"target_c":..},...]} sets several, or {"remove":"PCTG"} deletes
// a custom profile. Auth-gated; applies live.
static esp_err_t zones_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    cJSON *root = recv_json(req);
    if (!root)
        return api_error(req, "400 Bad Request", "invalid_command", "invalid JSON body", NULL);

    // Remove a custom profile.
    cJSON *rm = cJSON_GetObjectItemCaseSensitive(root, "remove");
    if (cJSON_IsString(rm)) {
        esp_err_t err = dc_bambu_zone_remove(rm->valuestring);
        cJSON_Delete(root);
        if (err != ESP_OK)
            return api_error(req, "404 Not Found", "invalid_command",
                             "no such custom profile (built-ins cannot be removed)", NULL);
        return zones_send(req);
    }

    bool applied = false;
    cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "zones");
    if (cJSON_IsArray(arr)) {
        cJSON *e;
        cJSON_ArrayForEach(e, arr) {
            cJSON *nm = cJSON_GetObjectItemCaseSensitive(e, "name");
            double t;
            if (cJSON_IsString(nm) && json_number(e, "target_c", &t)
                && dc_bambu_zone_set(nm->valuestring, pb_httpd_zone_target_c(t)) == ESP_OK)
                applied = true;
        }
    } else {
        cJSON *nm = cJSON_GetObjectItemCaseSensitive(root, "name");
        double t;
        if (cJSON_IsString(nm) && json_number(root, "target_c", &t)
            && dc_bambu_zone_set(nm->valuestring, pb_httpd_zone_target_c(t)) == ESP_OK)
            applied = true;
    }
    cJSON_Delete(root);
    if (!applied)
        return api_error(req, "400 Bad Request", "invalid_command",
                         "name + target_c (or zones[]) with a known filament required", NULL);
    return zones_send(req);
}

static void ota_reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1200));   // give the HTTP response time to flush
    esp_restart();
}

// True whenever the device is in ANY armed mode (or the SSR is on). Armed AUTO
// deliberately holds effective_target_c at 0 while waiting below the bed
// threshold, so "armed" is inferred from the mode (the documented contract), not
// from output/target. Shared by every maintenance action that must be refused
// mid-heat (restart / factory-reset / OTA), so a reboot/erase/flash can never
// happen with the SSR in an undefined state.
static bool device_armed(void)
{
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    return snap.mode != PB_MODE_OFF || snap.heater_output;
}

bool pb_httpd_device_armed(void)
{
    return device_armed();
}

// True (and already responded with 409) when a mutating maintenance action must
// be refused because the device is armed/on.
static bool refuse_while_heating(httpd_req_t *req, const char *message)
{
    if (device_armed()) {
        api_error(req, "409 Conflict", "heater_active", message, NULL);
        return true;
    }
    return false;
}

// --- Chamber control method GET/POST /api/v2/heater_method -----------------
// Selects bang-bang (v1.1.15, the default) vs pid (v1.1.16). GET is read-only/open;
// POST is auth-gated and applies live on the next control tick (no reboot). This is
// deliberately a v2 route, not part of the legacy /settings surface.
static esp_err_t heater_method_send(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    if (!o) { httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom"); return ESP_FAIL; }
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    cJSON_AddStringToObject(o, "method",
        pb_heater_get_method() == PB_HEATER_METHOD_PID ? "pid" : "bangbang");
    return send_json(req, o);
}

static esp_err_t heater_method_get(httpd_req_t *req) { return heater_method_send(req); }

static esp_err_t heater_method_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    cJSON *root = recv_json(req);
    if (!root)
        return api_error(req, "400 Bad Request", "invalid_command", "invalid JSON body", NULL);
    cJSON *m = cJSON_GetObjectItemCaseSensitive(root, "method");
    pb_heater_method_t method;
    if (cJSON_IsString(m) && strcmp(m->valuestring, "bangbang") == 0)
        method = PB_HEATER_METHOD_BANGBANG;
    else if (cJSON_IsString(m) && strcmp(m->valuestring, "pid") == 0)
        method = PB_HEATER_METHOD_PID;
    else {
        cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "invalid_command",
                         "method must be \"bangbang\" or \"pid\"", NULL);
    }
    cJSON_Delete(root);
    if (pb_heater_set_method(method) != ESP_OK)
        return api_error(req, "400 Bad Request", "invalid_command",
                         "could not set method", NULL);
    return heater_method_send(req);
}

// POST /api/v2/restart — auth-gated, refused while heating. Responds, then reboots
// from a delayed task so the JSON flushes before the socket is torn down.
static esp_err_t restart_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    if (refuse_while_heating(req, "turn the heater off before restarting"))
        return ESP_OK;
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, "{\"ok\":true,\"message\":\"restarting\"}");
    xTaskCreate(ota_reboot_task, "db_restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// POST /api/v2/boot-inactive — set the inactive OTA slot as the boot partition and
// reboot into it: revert to stock (if that slot holds a panda_breath image) or roll
// back to a previous DragonBreath version. What's in the slot is reported by
// GET /api/v2/info (inactive_slot), so the UI can label the action. Auth-gated,
// refused while heating. Only removes/redirects the boot pointer — no flash write.
static esp_err_t boot_inactive_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    if (refuse_while_heating(req, "turn the heater off before switching firmware"))
        return ESP_OK;
    // Older firmware reads only the legacy key fault_latch. Refuse while a
    // rollback can lose a latch (a write of both keys is not done, or the
    // store was unreadable). A latch with both keys in flash, or one only in
    // RAM, does not block: the rollback can be the recovery from a bad image.
    if (pb_heater_rollback_can_lose_latch()) {
        api_error(req, "409 Conflict", "fault_latched",
                  "clear the fault before switching firmware", NULL);
        return ESP_OK;
    }
    const esp_partition_t *inact = esp_ota_get_next_update_partition(NULL);
    esp_app_desc_t d;
    if (!inact || esp_ota_get_partition_description(inact, &d) != ESP_OK) {
        api_error(req, "409 Conflict", "empty_slot",
                  "the inactive slot has no bootable image", NULL);
        return ESP_OK;
    }
    if (esp_ota_set_boot_partition(inact) != ESP_OK) {
        api_error(req, "500 Internal Server Error", "set_boot_failed",
                  "could not set the boot partition", NULL);
        return ESP_OK;
    }
    ESP_LOGW(TAG, "boot-inactive: switching to %s (%s v%s) and rebooting",
             inact->label, d.project_name, d.version);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, "{\"ok\":true,\"message\":\"rebooting into inactive slot\"}");
    xTaskCreate(ota_reboot_task, "db_bootother", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// POST /api/v2/factory-reset?confirm=factory-reset — auth-gated, refused while
// heating, and requires the explicit confirm token (query or urlencoded body).
// Erases every key in the app_nvs namespace (Wi-Fi creds, Moonraker host, control
// token, safety limits) so the device reboots back to AP provisioning.
static esp_err_t factory_reset_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    if (refuse_while_heating(req, "turn the heater off before a factory reset"))
        return ESP_OK;

    // Explicit confirmation gate: confirm=factory-reset in the query, or in an
    // application/x-www-form-urlencoded body.
    bool confirmed = false;
    char q[128] = {0};
    char v[32];
    if (httpd_req_get_url_query_str(req, q, sizeof q) == ESP_OK
            && httpd_query_key_value(q, "confirm", v, sizeof v) == ESP_OK
            && strcmp(v, "factory-reset") == 0)
        confirmed = true;
    if (!confirmed && req->content_len > 0 && req->content_len < sizeof q
            && pb_httpd_read_body(req, q, req->content_len)) {
        q[req->content_len] = '\0';
        if (httpd_query_key_value(q, "confirm", v, sizeof v) == ESP_OK
                && strcmp(v, "factory-reset") == 0)
            confirmed = true;
    }
    if (!confirmed)
        return api_error(req, "400 Bad Request", "confirmation_required",
                         "factory reset requires confirm=factory-reset", NULL);

    // Fail closed: only reboot if the erase AND commit actually succeed — never
    // report success (and wipe-then-reboot) when configuration is still intact.
    nvs_handle_t h;
    esp_err_t err = nvs_open("app_nvs", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_all(h);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "factory reset failed (nvs err 0x%x); NOT rebooting", err);
        return api_error(req, "500 Internal Server Error", "erase_failed",
                         "factory reset failed — configuration not erased", NULL);
    }
    ESP_LOGW(TAG, "factory reset: app_nvs erased; rebooting to AP provisioning");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req,
        "{\"ok\":true,\"message\":\"factory reset; rebooting to AP provisioning\"}");
    xTaskCreate(ota_reboot_task, "db_factory", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// GET /api/v2/logs — read-only (open, like /state). Snapshots the dc_evlog ring
// (newest first) as JSON. Never energizes the heater or feeds the watchdog.
static esp_err_t logs_get(httpd_req_t *req)
{
    dc_evlog_entry_t *entries = calloc(DC_EVLOG_MAX_ENTRIES, sizeof *entries);
    if (!entries) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom");
        return ESP_FAIL;
    }
    size_t n = dc_evlog_snapshot(entries, DC_EVLOG_MAX_ENTRIES);
    cJSON *o = cJSON_CreateObject();
    if (!o) { free(entries); httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom"); return ESP_FAIL; }
    cJSON_AddNumberToObject(o, "api_version", API_VERSION);
    cJSON_AddNumberToObject(o, "count", n);
    cJSON *arr = cJSON_AddArrayToObject(o, "entries");
    for (size_t i = 0; arr && i < n; i++) {
        cJSON *e = cJSON_CreateObject();
        if (!e) break;
        cJSON_AddNumberToObject(e, "ms", entries[i].ms);
        cJSON_AddStringToObject(e, "text", entries[i].text);
        cJSON_AddItemToArray(arr, e);
    }
    free(entries);
    return send_json(req, o);
}

// GET /api/v2/console — auth-gated (raw firmware log is chattier than the curated
// event ring: IPs, Wi-Fi/mDNS detail). Snapshots the dc_evlog console byte ring as
// text/plain, oldest -> newest. Read-only; never energizes the heater.
static esp_err_t console_get(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    char *buf = malloc(DC_EVLOG_CONSOLE_BYTES + 1);
    if (!buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "oom");
        return ESP_FAIL;
    }
    size_t n = dc_evlog_console_snapshot(buf, DC_EVLOG_CONSOLE_BYTES + 1);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    esp_err_t r = httpd_resp_send(req, buf, n);
    free(buf);
    return r;
}

// POST /api/v2/token — auth-gated. Body {"token":"..."} sets the control token
// (<=64 chars); {"token":""} / {"token":null} / {} clears it. Setting a token
// means subsequent mutating requests must send it (the caller keeps using it).
// The secret is never echoed back — only whether one is now configured.
// CONFIG_DB_REQUIRE_CONTROL_TOKEN: a clear is refused (400 token_required), and
// with no token set the auth gate admits only setup-AP clients (see auth_check).
static esp_err_t token_post(httpd_req_t *req)
{
    if (pb_httpd_auth_reject(req)) return ESP_FAIL;
    cJSON *root = recv_json(req);
    if (!root)
        return api_error(req, "400 Bad Request", "invalid_command", "invalid JSON body", NULL);
    cJSON *t = cJSON_GetObjectItemCaseSensitive(root, "token");
    const char *newtok = cJSON_IsString(t) ? t->valuestring : NULL;
    if (newtok && newtok[0] && !pb_auth_token_valid(newtok)) {
        cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "invalid_command",
                         "token must be 1-64 printable ASCII characters, no spaces", NULL);
    }
    if (REQUIRE_TOKEN && !(newtok && newtok[0])) {
        // A hardened build must never fall back to the presence-only gate.
        cJSON_Delete(root);
        return api_error(req, "400 Bad Request", "token_required",
                         "this build requires a control token: set a new token, do not clear it",
                         NULL);
    }

    esp_err_t err = pb_httpd_set_ctl_token(newtok);
    cJSON_Delete(root);
    if (err != ESP_OK)
        return api_error(req, "500 Internal Server Error", "internal", "nvs write failed", NULL);

    char cur[65];
    pb_httpd_ctl_token(cur, sizeof cur);
    cJSON *o = cJSON_CreateObject();
    if (!o) return ESP_FAIL;
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddBoolToObject(o, "token_set", cur[0] != '\0');
    return send_json(req, o);
}

esp_err_t pb_httpd_register(httpd_handle_t server)
{
    if (!server) return ESP_ERR_INVALID_ARG;
    s_server = server;
    // A new server (or a new fuzz input) starts with an empty route table.
    // The db_portal routes come after this call.
    s_route_count = 0;
    read_auth_load();

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_device_id, sizeof s_device_id, "dragonbreath-%02x%02x%02x",
             mac[3], mac[4], mac[5]);
    snprintf(s_boot_id, sizeof s_boot_id, "%08lx%08lx%08lx%08lx",
             (unsigned long)esp_random(), (unsigned long)esp_random(),
             (unsigned long)esp_random(), (unsigned long)esp_random());

    httpd_uri_t info   = { .uri = "/api/v2/info",      .method = HTTP_GET,  .handler = info_get };
    httpd_uri_t state  = { .uri = "/api/v2/state",     .method = HTTP_GET,  .handler = state_get };
    httpd_uri_t cmd    = { .uri = "/api/v2/command",   .method = HTTP_POST, .handler = command_post };
    httpd_uri_t hb     = { .uri = "/api/v2/heartbeat", .method = HTTP_POST, .handler = heartbeat_post };
    httpd_uri_t events = { .uri = "/api/v2/events",    .method = HTTP_GET,  .handler = events_get };
    httpd_uri_t health = { .uri = "/api/v2/health",    .method = HTTP_GET,  .handler = health_get };
    httpd_uri_t setg   = { .uri = "/settings",         .method = HTTP_GET,  .handler = settings_get };
    httpd_uri_t setp   = { .uri = "/settings",         .method = HTTP_POST, .handler = settings_post };
    httpd_uri_t logs   = { .uri = "/api/v2/logs",      .method = HTTP_GET,  .handler = logs_get };
    httpd_uri_t cons   = { .uri = "/api/v2/console",   .method = HTTP_GET,  .handler = console_get };
    httpd_uri_t rst    = { .uri = "/api/v2/restart",   .method = HTTP_POST, .handler = restart_post };
    httpd_uri_t booti  = { .uri = "/api/v2/boot-inactive", .method = HTTP_POST, .handler = boot_inactive_post };
    httpd_uri_t frst   = { .uri = "/api/v2/factory-reset", .method = HTTP_POST, .handler = factory_reset_post };
    httpd_uri_t tok    = { .uri = "/api/v2/token",     .method = HTTP_POST, .handler = token_post };
    httpd_uri_t calg   = { .uri = "/api/v2/calibration", .method = HTTP_GET,  .handler = calibration_get };
    httpd_uri_t calp   = { .uri = "/api/v2/calibration", .method = HTTP_POST, .handler = calibration_post };
    httpd_uri_t zong   = { .uri = "/api/v2/zones",       .method = HTTP_GET,  .handler = zones_get };
    httpd_uri_t zonp   = { .uri = "/api/v2/zones",       .method = HTTP_POST, .handler = zones_post };
    httpd_uri_t hmg    = { .uri = "/api/v2/heater_method", .method = HTTP_GET,  .handler = heater_method_get };
    httpd_uri_t hmp    = { .uri = "/api/v2/heater_method", .method = HTTP_POST, .handler = heater_method_post };
    httpd_uri_t metr   = { .uri = "/metrics",          .method = HTTP_GET,  .handler = pb_httpd_metrics_get };
    const httpd_uri_t *routes[] = {
        &info, &state, &cmd, &hb, &events,
        &health, &setg, &setp, &logs, &cons,
        &rst, &booti, &frst, &tok, &calg,
        &calp, &zong, &zonp, &hmg, &hmp,
        &metr,
    };
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; i++) {
        esp_err_t err = pb_httpd_register_route(s_server, routes[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register %s: %s", routes[i]->uri, esp_err_to_name(err));
            return err;
        }
    }
    esp_err_t err = pb_api_v3_register(s_server);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register /api/v3: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "HTTP API v2 and v3 registered (shared portal owns HTTP, provisioning and OTA)");
    return ESP_OK;
}
