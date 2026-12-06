#pragma once
// The parts of dragon-core dc_ui.h that db_ui.c uses.
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *data;
    size_t len;
    const char *content_type;
    const char *content_encoding;
} dc_ui_asset_t;

dc_ui_asset_t dc_ui_spa_asset(void);
