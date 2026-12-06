#pragma once
// The part of espressif/mdns that db_portal.c uses. The stub checks the records: each
// one has a key and a value, and one TXT string has at most 255 bytes (RFC 6763 6.1).
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "esp_err.h"

typedef struct {
    const char *key;
    const char *value;
} mdns_txt_item_t;

static inline esp_err_t mdns_service_txt_set(const char *service_type, const char *proto,
                                             mdns_txt_item_t txt[], uint8_t num_items)
{
    (void)service_type;
    (void)proto;
    for (uint8_t i = 0; i < num_items; i++) {
        if (txt[i].key == NULL || txt[i].value == NULL
            || strlen(txt[i].key) + 1 + strlen(txt[i].value) > 255)
            abort();
    }
    return ESP_OK;
}
