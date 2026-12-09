// SPDX-License-Identifier: MIT
// Host test of db_ui.c (roadmap R1): the routes of the new page and of the classic page.
// - dc_portal serves "/", "/setup" and the catch-all (the captive portal) with
//   db_ui_page_get() (dc_portal_config_t.serve_page, set in db_portal.c).
// - db_ui_register() adds "/next" (the old address of the new page) and "/classic" (the old
//   page of dc_ui). Nothing else.
// - The new page has the security headers of web/dist/headers.json. The classic page does
//   not: its inline scripts have no hashes.
// - Each page has an ETag and "no-cache", and a matching If-None-Match gives 304 with no body.
#include "db_ui.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "db_ui_headers.h"
#include "dc_ui.h"
#include "esp_app_desc.h"

static int s_fail;

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); s_fail++; } } while (0)

// The page of web/dist that target_add_binary_data() embeds: two linker labels around the
// bytes. The end label is the start label plus the size.
const uint8_t new_page[] asm("_binary_index_html_gz_start") = "NEW-PAGE";
asm(".globl _binary_index_html_gz_end\n"
    ".set _binary_index_html_gz_end, _binary_index_html_gz_start + 8\n");

static const uint8_t old_page[] = "OLD-CLASSIC-PAGE";

dc_ui_asset_t dc_ui_spa_asset(void)
{
    return (dc_ui_asset_t){ old_page, 16, "text/html; charset=utf-8", "gzip" };
}

static esp_app_desc_t s_desc;

const esp_app_desc_t *esp_app_get_description(void)
{
    return &s_desc;
}

// ---- a recording httpd -------------------------------------------------------------------

#define MAX_ROUTES 8
#define MAX_HDRS 12

static httpd_uri_t s_routes[MAX_ROUTES];
static int s_route_count;

static struct {
    char if_none_match[64];
    // The real httpd keeps the pointers of the status, the type and each header, and reads them
    // in httpd_resp_send (esp_http_server/src/httpd_txrx.c of ESP-IDF v6.1.1). The stub does the
    // same, so a value in a buffer that is gone before the send fails the test (with ASan).
    const char *status_pending, *type_pending;
    char status[32];
    char type[64];
    struct { const char *field_pending, *pending; char field[48]; char value[160]; } hdr[MAX_HDRS];
    int hdr_count;
    char body[64];
    ssize_t body_len;
    int sends;
} s_resp;

esp_err_t httpd_register_uri_handler(httpd_handle_t hd, const httpd_uri_t *uri)
{
    (void)hd;
    if (s_route_count == MAX_ROUTES) return ESP_FAIL;
    s_routes[s_route_count++] = *uri;
    return ESP_OK;
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t val_size)
{
    (void)r;
    if (strcmp(field, "If-None-Match") != 0 || !s_resp.if_none_match[0]) return ESP_ERR_NOT_FOUND;
    if (strlen(s_resp.if_none_match) >= val_size) return ESP_ERR_HTTPD_RESULT_TRUNC;
    strcpy(val, s_resp.if_none_match);
    return ESP_OK;
}

esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *status)
{
    (void)r;
    s_resp.status_pending = status;
    return ESP_OK;
}

esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type)
{
    (void)r;
    s_resp.type_pending = type;
    return ESP_OK;
}

esp_err_t httpd_resp_set_hdr(httpd_req_t *r, const char *field, const char *value)
{
    (void)r;
    if (s_resp.hdr_count == MAX_HDRS) return ESP_FAIL;
    s_resp.hdr[s_resp.hdr_count].field_pending = field;
    s_resp.hdr[s_resp.hdr_count].pending = value;
    s_resp.hdr_count++;
    return ESP_OK;
}

esp_err_t httpd_resp_send(httpd_req_t *r, const char *buf, ssize_t buf_len)
{
    (void)r;
    s_resp.sends++;
    if (s_resp.status_pending) snprintf(s_resp.status, sizeof s_resp.status, "%s", s_resp.status_pending);
    if (s_resp.type_pending) snprintf(s_resp.type, sizeof s_resp.type, "%s", s_resp.type_pending);
    for (int i = 0; i < s_resp.hdr_count; i++) {
        snprintf(s_resp.hdr[i].field, sizeof s_resp.hdr[0].field, "%s", s_resp.hdr[i].field_pending);
        snprintf(s_resp.hdr[i].value, sizeof s_resp.hdr[0].value, "%s", s_resp.hdr[i].pending);
    }
    s_resp.body_len = buf_len;
    if (buf && buf_len > 0 && (size_t)buf_len < sizeof s_resp.body) memcpy(s_resp.body, buf, (size_t)buf_len);
    return ESP_OK;
}

static const char *hdr(const char *field)
{
    for (int i = 0; i < s_resp.hdr_count; i++)
        if (strcmp(s_resp.hdr[i].field, field) == 0) return s_resp.hdr[i].value;
    return NULL;
}

static httpd_uri_t *route(const char *uri)
{
    for (int i = 0; i < s_route_count; i++)
        if (s_routes[i].method == HTTP_GET && strcmp(s_routes[i].uri, uri) == 0) return &s_routes[i];
    return NULL;
}

typedef esp_err_t (*handler_fn)(httpd_req_t *req);

static void get(handler_fn handler, const char *if_none_match)
{
    memset(&s_resp, 0, sizeof s_resp);
    snprintf(s_resp.if_none_match, sizeof s_resp.if_none_match, "%s", if_none_match);
    httpd_req_t req = { 0 };
    CHECK(handler(&req) == ESP_OK);
    CHECK(s_resp.sends == 1);
}

static esp_err_t serve_page(httpd_req_t *req)
{
    return db_ui_page_get(req, NULL);
}

// The new page: 200 with the bytes of web/dist and its security headers.
static void check_new_page(handler_fn handler)
{
    get(handler, "");
    CHECK(s_resp.status[0] == '\0');
    CHECK(s_resp.body_len == 8 && memcmp(s_resp.body, "NEW-PAGE", 8) == 0);
    CHECK(strcmp(s_resp.type, "text/html; charset=utf-8") == 0);
    CHECK(hdr("Content-Encoding") && strcmp(hdr("Content-Encoding"), "gzip") == 0);
    CHECK(hdr("Content-Security-Policy")
          && strcmp(hdr("Content-Security-Policy"), DB_UI_CONTENT_SECURITY_POLICY) == 0);
    CHECK(hdr("X-Content-Type-Options") != NULL);
    CHECK(hdr("Cache-Control") && strcmp(hdr("Cache-Control"), "no-cache") == 0);
    // s_desc.app_elf_sha256 starts with 0xa0 to 0xa7.
    CHECK(hdr("ETag") && strcmp(hdr("ETag"), "\"a0a1a2a3a4a5a6a7\"") == 0);
}

// A browser with the current page gets 304 and no body.
static void check_not_modified(handler_fn handler)
{
    get(handler, "");
    char etag[64];
    CHECK(hdr("ETag") != NULL);
    snprintf(etag, sizeof etag, "%s", hdr("ETag") ? hdr("ETag") : "");
    get(handler, etag);
    CHECK(strcmp(s_resp.status, "304 Not Modified") == 0);
    CHECK(s_resp.body_len == 0);
    CHECK(hdr("ETag") && strcmp(hdr("ETag"), etag) == 0);
    CHECK(hdr("Cache-Control") && strcmp(hdr("Cache-Control"), "no-cache") == 0);
    // An ETag of a different firmware gets the page.
    get(handler, "\"ffffffffffffffff\"");
    CHECK(s_resp.status[0] == '\0' && s_resp.body_len > 0);
}

int main(void)
{
    for (int i = 0; i < 32; i++) s_desc.app_elf_sha256[i] = (uint8_t)(0xa0 + i);

    CHECK(db_ui_register((httpd_handle_t)1) == ESP_OK);
    CHECK(s_route_count == 2);
    httpd_uri_t *next = route("/next");
    httpd_uri_t *classic = route("/classic");
    CHECK(next != NULL && classic != NULL);
    if (!next || !classic) return 1;
    // db_ui registers no route that dc_portal owns: httpd refuses a second "/" handler.
    CHECK(route("/") == NULL && route("/setup") == NULL && route("/*") == NULL);

    // "/" and the captive portal (serve_page), and the old address "/next".
    check_new_page(serve_page);
    check_new_page(next->handler);
    check_not_modified(serve_page);
    check_not_modified(next->handler);

    // "/classic": the old page of dc_ui, with the headers that dc_portal sent with it at "/".
    get(classic->handler, "");
    CHECK(s_resp.status[0] == '\0');
    CHECK(s_resp.body_len == 16 && memcmp(s_resp.body, "OLD-CLASSIC-PAGE", 16) == 0);
    CHECK(strcmp(s_resp.type, "text/html; charset=utf-8") == 0);
    CHECK(hdr("Content-Encoding") && strcmp(hdr("Content-Encoding"), "gzip") == 0);
    CHECK(hdr("Content-Security-Policy") == NULL);
    CHECK(hdr("Cache-Control") && strcmp(hdr("Cache-Control"), "no-cache") == 0);
    check_not_modified(classic->handler);

    if (s_fail) {
        fprintf(stderr, "db_ui host test: %d failure(s)\n", s_fail);
        return 1;
    }
    printf("db_ui host test: ok\n");
    return 0;
}
