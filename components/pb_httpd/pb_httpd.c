// SPDX-License-Identifier: MIT
#include "pb_httpd.h"
#include "pb_httpd_metrics.h"
#include "pb_httpd_internal.h"
#include "pb_auth.h"
#include "pb_policy.h"
#include "pb_httpd_body.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "cJSON.h"
#include "nvs.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include <errno.h>
#include <sys/socket.h>
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"   // getsockname(), getpeername()
#include <stdio.h>
#include <string.h>

static const char *TAG = "pb_httpd";
static httpd_handle_t s_server;
static char s_device_id[32];
static char s_boot_id[33];
static portMUX_TYPE s_sse_mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned s_sse_clients;

const char *pb_httpd_device_id(void) { return s_device_id; }
const char *pb_httpd_boot_id(void) { return s_boot_id; }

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

// The handlers of the routes from pb_httpd_register_route() and pb_httpd_register_page().
// ROUTES_MAX must be at least the number of product routes: /metrics, the /api/v3 routes
// and the pages of db_portal. The margin is for new routes.
// tests/check_openapi_routes.py fails if fewer than 4 are free.
#define ROUTES_MAX 64
typedef struct {
    esp_err_t (*handler)(httpd_req_t *req);
    void *user_ctx;
    const char *uri;   // the registered pattern: the http_route label
    bool page;         // no read gate (pb_httpd_register_page())
} route_t;
static route_t s_routes[ROUTES_MAX];
static size_t s_route_count;

// The read gate of read_auth, for each product route. 403 or 429, in the
// error format of v3.
static bool read_reject(httpd_req_t *req)
{
    if (req->method != HTTP_GET || !s_read_auth) return false;
    pb_auth_result_t r = auth_check_kind(req, true);
    if (r == PB_AUTH_OK) return false;
    const char *code = pb_v3_error_code_str(r == PB_AUTH_LOCKED ? PB_V3_ERROR_CODE_AUTH_LOCKED
                                                                 : PB_V3_ERROR_CODE_AUTH_FAILED);
    char body[48];
    snprintf(body, sizeof body, "{\"error\":\"%s\"}", code);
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

// Log a failed send with the address of the client, to find a client that does not read its
// event stream. errno 11 (EAGAIN) is a full send buffer for send_wait_timeout. After a reset,
// the socket has no peer: then the address is "unknown".
static void log_send_error(int sockfd, int err)
{
    struct sockaddr_storage peer = {0};
    socklen_t len = sizeof peer;
    char addr[INET6_ADDRSTRLEN] = "unknown";
    if (getpeername(sockfd, (struct sockaddr *)&peer, &len) == 0) {
        // The server listens on IPv6, so an IPv4 client shows as ::FFFF:a.b.c.d.
        const void *ip = peer.ss_family == AF_INET
            ? (const void *)&((const struct sockaddr_in *)&peer)->sin_addr
            : (const void *)&((const struct sockaddr_in6 *)&peer)->sin6_addr;
        inet_ntop(peer.ss_family, ip, addr, sizeof addr);
    }
    ESP_LOGW(TAG, "send failed: client=%s errno=%d", addr, err);
}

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
    const int err = errno;   // getpeername() can change errno
    log_send_error(sockfd, err);
    switch (err) {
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

esp_err_t pb_httpd_measure(httpd_req_t *req, const char *route,
                           esp_err_t (*handler)(httpd_req_t *req))
{
    const int64_t start_us = esp_timer_get_time();
    const int fd = httpd_req_to_sockfd(req);
    __atomic_store_n(&s_resp_status, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&s_status_fd, fd, __ATOMIC_RELAXED);
    s_stream_started = false;
    httpd_sess_set_send_override(req->handle, fd, status_capture_send);
    esp_err_t err = handler(req);
    __atomic_store_n(&s_status_fd, -1, __ATOMIC_RELAXED);
    uint16_t status = __atomic_load_n(&s_resp_status, __ATOMIC_RELAXED);
    // A stream: the duration is the time to the handoff, and the 200 comes from the task.
    if (status == 0 && s_stream_started && err == ESP_OK) status = 200;
    pb_metrics_http_record(&s_http, route, http_method_str(req->method), status,
                           (uint64_t)(esp_timer_get_time() - start_us));
    return err;
}

// The read gate, the handler and the body rest of one product route.
static esp_err_t route_run(httpd_req_t *req)
{
    const int64_t start_us = esp_timer_get_time();
    s_body_read = 0;
    const route_t *route = req->user_ctx;
    if (!route->page && read_reject(req)) return route_finish(req, ESP_FAIL, start_us);
    req->user_ctx = route->user_ctx;
    return route_finish(req, route->handler(req), start_us);
}

static esp_err_t route_handler(httpd_req_t *req)
{
    const route_t *route = req->user_ctx;
    return pb_httpd_measure(req, route->uri, route_run);
}

static esp_err_t register_route(httpd_handle_t server, const httpd_uri_t *uri, bool page)
{
    if (s_route_count >= ROUTES_MAX) {
        ESP_LOGE(TAG, "register %s: no free route slot", uri->uri);
        return ESP_ERR_NO_MEM;
    }
    route_t *route = &s_routes[s_route_count];
    *route = (route_t){ .handler = uri->handler, .user_ctx = uri->user_ctx, .uri = uri->uri,
                        .page = page };
    httpd_uri_t wrapped = *uri;
    wrapped.handler = route_handler;
    wrapped.user_ctx = route;
    esp_err_t err = httpd_register_uri_handler(server, &wrapped);
    if (err == ESP_OK) s_route_count++;
    return err;
}

esp_err_t pb_httpd_register_route(httpd_handle_t server, const httpd_uri_t *uri)
{
    return register_route(server, uri, false);
}

esp_err_t pb_httpd_register_page(httpd_handle_t server, const httpd_uri_t *uri)
{
    return register_route(server, uri, true);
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

// True whenever the device is in ANY armed mode (or the SSR is on). Armed AUTO
// deliberately holds effective_target_c at 0 while waiting below the bed
// threshold, so "armed" is inferred from the mode (the documented contract), not
// from output/target. Shared by every maintenance action that must be refused
// mid-heat (restart / factory-reset / OTA), so a reboot/erase/flash can never
// happen with the SSR in an undefined state.
bool pb_httpd_device_armed(void)
{
    pb_policy_snapshot_t snap;
    pb_policy_get_snapshot(&snap);
    return snap.mode != PB_MODE_OFF || snap.heater_output;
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

    const httpd_uri_t metrics = { .uri = "/metrics", .method = HTTP_GET, .handler = pb_httpd_metrics_get };
    esp_err_t err = pb_httpd_register_route(s_server, &metrics);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register /metrics: %s", esp_err_to_name(err));
        return err;
    }
    err = pb_api_v3_register(s_server);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "register /api/v3: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "HTTP API v3 registered (shared portal owns HTTP, provisioning and OTA)");
    return ESP_OK;
}
