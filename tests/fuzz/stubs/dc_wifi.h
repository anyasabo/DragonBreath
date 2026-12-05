#pragma once
// The parts of dragon-core v0.36.0 dc_wifi.h that the handlers use.
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t dc_wifi_get_hostname(char *out, size_t out_size);
esp_err_t dc_wifi_set_hostname(const char *hostname);
// A single DNS label (RFC 1123): 1-32 chars of [A-Za-z0-9-], no leading or
// trailing hyphen.
bool dc_wifi_hostname_valid(const char *hostname);

// The states of dc_wifi_state() that the handlers compare with.
typedef enum {
    DC_WIFI_STATE_INIT,
    DC_WIFI_STATE_STA_CONNECTING,
    DC_WIFI_STATE_STA_CONNECTED,
    DC_WIFI_STATE_AP_PORTAL,
} dc_wifi_state_t;
dc_wifi_state_t dc_wifi_state(void);
