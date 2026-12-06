// SPDX-License-Identifier: MIT
// Host test of db_mdns_txt() (roadmap I2): the TXT records of the _http._tcp service.
#include "db_mdns.h"

#include <stdio.h>
#include <string.h>

static int s_fail;

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); s_fail++; } } while (0)

static const char *value_of(const db_mdns_txt_item_t *items, size_t n, const char *key)
{
    for (size_t i = 0; i < n; i++)
        if (strcmp(items[i].key, key) == 0) return items[i].value;
    return NULL;
}

int main(void)
{
    db_mdns_txt_item_t items[DB_MDNS_TXT_MAX];

    // The four records of the roadmap.
    size_t n = db_mdns_txt(items, "dragonbreath-a1b2c3", "v1.4.0");
    CHECK(n == 4);
    const char *product = value_of(items, n, "product");
    const char *api = value_of(items, n, "api");
    const char *id = value_of(items, n, "device_id");
    const char *fw = value_of(items, n, "fw");
    CHECK(product != NULL && strcmp(product, "dragonbreath") == 0);
    CHECK(api != NULL && strcmp(api, "/api/v3") == 0);
    CHECK(id != NULL && strcmp(id, "dragonbreath-a1b2c3") == 0);
    CHECK(fw != NULL && strcmp(fw, "v1.4.0") == 0);

    // A value that is not known (NULL or empty) is left out. A client then reads
    // GET /api/v3/info. A record never has an empty value.
    n = db_mdns_txt(items, "", NULL);
    CHECK(n == 2);
    CHECK(value_of(items, n, "device_id") == NULL);
    CHECK(value_of(items, n, "fw") == NULL);

    // RFC 6763 6.1: one TXT string ("key=value") has at most 255 bytes. A longer
    // value is left out, not cut: a cut version is a wrong version.
    char long_fw[300];
    memset(long_fw, 'x', sizeof long_fw - 1);
    long_fw[sizeof long_fw - 1] = '\0';
    n = db_mdns_txt(items, "dragonbreath-a1b2c3", long_fw);
    CHECK(n == 3);
    CHECK(value_of(items, n, "fw") == NULL);
    // 255 bytes with the key and "=" fit.
    char max_fw[256];
    size_t room = 255 - strlen("fw=");
    memset(max_fw, 'v', room);
    max_fw[room] = '\0';
    CHECK(db_mdns_txt(items, "dragonbreath-a1b2c3", max_fw) == 4);

    if (s_fail) { fprintf(stderr, "db_mdns host test: %d failures\n", s_fail); return 1; }
    printf("db_mdns host test: ok\n");
    return 0;
}
