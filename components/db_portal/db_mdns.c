// SPDX-License-Identifier: MIT
#include "db_mdns.h"

#include <string.h>

// RFC 6763 6.1: one TXT string ("key=value") has at most 255 bytes.
#define TXT_STRING_MAX 255u

static void add(db_mdns_txt_item_t *out, size_t *n, const char *key, const char *value)
{
    if (value == NULL || value[0] == '\0') return;
    if (strlen(key) + 1u + strlen(value) > TXT_STRING_MAX) return;   // never a cut value
    out[*n].key = key;
    out[*n].value = value;
    (*n)++;
}

size_t db_mdns_txt(db_mdns_txt_item_t out[DB_MDNS_TXT_MAX], const char *device_id,
                   const char *fw)
{
    size_t n = 0;
    add(out, &n, "product", "dragonbreath");
    add(out, &n, "api", "/api/v3");
    add(out, &n, "device_id", device_id);
    add(out, &n, "fw", fw);
    return n;
}
