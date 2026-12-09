#include "db_ui.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "db_ui_headers.h"
#include "dc_ui.h"
#include "esp_app_desc.h"

// The page of web/dist, embedded by target_add_binary_data() in CMakeLists.txt.
extern const uint8_t index_html_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t index_html_gz_end[] asm("_binary_index_html_gz_end");

// The ETag of the old page (dc_portal.c spa_get): the first 8 bytes of the ELF SHA-256. A new
// firmware gives a new ETag. "no-cache" lets the browser keep the page and ask each time, and
// an unchanged firmware answers 304 with no body. Thus a browser that kept the old page at "/"
// gets the new page after the firmware update: the ELF and its ETag changed (roadmap R1).
//
// httpd_resp_set_hdr() keeps the pointer and reads the value in httpd_resp_send(), so the value
// must not be on the stack of a function that returns before the send. A stack buffer here sent
// garbage bytes in the ETag (seen on the heater, c67490b). Thus the ETag is static. The ELF hash
// does not change while the firmware runs, and the httpd task is the only reader and writer.
static const char *page_etag(void)
{
    static char etag[19];
    if (!etag[0]) {
        const esp_app_desc_t *desc = esp_app_get_description();
        etag[0] = '"';
        for (int i = 0; i < 8; i++) snprintf(etag + 1 + i * 2, 3, "%02x", desc->app_elf_sha256[i]);
        etag[17] = '"';
        etag[18] = '\0';
    }
    return etag;
}

// Set the cache headers. If the browser has this firmware's page, send 304 and return true.
static bool not_modified(httpd_req_t *req, esp_err_t *result)
{
    const char *etag = page_etag();
    httpd_resp_set_hdr(req, "ETag", etag);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    char inm[24] = { 0 };
    if (httpd_req_get_hdr_value_str(req, "If-None-Match", inm, sizeof inm) != ESP_OK
            || strcmp(inm, etag) != 0)
        return false;
    httpd_resp_set_status(req, "304 Not Modified");
    *result = httpd_resp_send(req, NULL, 0);
    return true;
}

static void security_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Content-Security-Policy", DB_UI_CONTENT_SECURITY_POLICY);
    httpd_resp_set_hdr(req, "X-Content-Type-Options", DB_UI_X_CONTENT_TYPE_OPTIONS);
    httpd_resp_set_hdr(req, "Referrer-Policy", DB_UI_REFERRER_POLICY);
    httpd_resp_set_hdr(req, "Permissions-Policy", DB_UI_PERMISSIONS_POLICY);
}

esp_err_t db_ui_page_get(httpd_req_t *req, void *ctx)
{
    (void)ctx;
    esp_err_t result;
    if (not_modified(req, &result)) return result;
    security_headers(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    // These linker labels bound one target_add_binary_data blob.
    // cppcheck-suppress [comparePointers, subtractPointers]
    const size_t length = (size_t)(index_html_gz_end - index_html_gz_start);
    return httpd_resp_send(req, (const char *)index_html_gz_start, (ssize_t)length);
}

static esp_err_t next_get(httpd_req_t *req)
{
    return db_ui_page_get(req, NULL);
}

// The old page of dc_ui, with the headers of dc_portal.c spa_get. It has inline scripts with
// no hashes, so it gets no Content-Security-Policy.
static esp_err_t classic_get(httpd_req_t *req)
{
    esp_err_t result;
    if (not_modified(req, &result)) return result;
    const dc_ui_asset_t asset = dc_ui_spa_asset();
    httpd_resp_set_type(req, asset.content_type);
    httpd_resp_set_hdr(req, "Content-Encoding", asset.content_encoding);
    return httpd_resp_send(req, (const char *)asset.data, (ssize_t)asset.len);
}

esp_err_t db_ui_register(httpd_handle_t server)
{
    const httpd_uri_t next = { .uri = "/next", .method = HTTP_GET, .handler = next_get };
    esp_err_t err = httpd_register_uri_handler(server, &next);
    if (err != ESP_OK) return err;
    const httpd_uri_t classic = { .uri = "/classic", .method = HTTP_GET, .handler = classic_get };
    return httpd_register_uri_handler(server, &classic);
}
