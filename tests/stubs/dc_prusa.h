#pragma once
// The parts of dragon-core dc_prusa.h that the host tests use. The status
// struct has the fields of the chamber version (dragon-core feat/prusa-chamber).
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char     host[64];
    uint16_t port;
    char     api_key[65];
} dc_prusa_config_t;

typedef enum {
    DC_PRUSA_DISABLED = 0,
    DC_PRUSA_CONNECTING,
    DC_PRUSA_ONLINE,
    DC_PRUSA_AUTH_FAILED,
    DC_PRUSA_OFFLINE,
} dc_prusa_state_t;

typedef struct {
    dc_prusa_state_t state;
    bool  online;
    float bed_temp;
    float bed_target;
    float chamber_temp;
    float chamber_target;
    char  printer_state[12];
    char  material[24];
    uint32_t status_age_ms;
} dc_prusa_status_t;
