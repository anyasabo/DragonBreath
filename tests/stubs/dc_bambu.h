#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char host[64];
    char serial[32];
    char code[32];
} dc_bambu_config_t;

// The status of the pinned dragon-core fork (main/idf_component.yml).
typedef enum {
    DC_BAMBU_DISABLED,
    DC_BAMBU_DISCONNECTED,
    DC_BAMBU_CONNECTING,
    DC_BAMBU_CONNECTED,
    DC_BAMBU_SUBSCRIBED,
} dc_bambu_state_t;

typedef enum {
    DC_BAMBU_PRINT_UNKNOWN,
    DC_BAMBU_PRINT_IDLE,
    DC_BAMBU_PRINT_DOWNLOADING,
    DC_BAMBU_PRINT_PREPARING,
    DC_BAMBU_PRINT_PRINTING,
    DC_BAMBU_PRINT_PAUSED,
    DC_BAMBU_PRINT_COMPLETE,
    DC_BAMBU_PRINT_ERROR,
} dc_bambu_print_state_t;

typedef struct {
    dc_bambu_state_t state;
    bool connected;
    float bed_temp;
    float bed_target;
    float chamber_temp;
    uint32_t chamber_temp_age_ms;
    char filament[16];
    bool printing;
    bool error;
    float progress;
    dc_bambu_print_state_t print_state;
} dc_bambu_status_t;

// Discovery (dc_bambu.h of the pinned dragon-core fork).
#define DC_BAMBU_DISCOVER_MAX 8
typedef struct {
    char     host[64];
    char     serial[32];
    char     model[24];
    char     name[32];
    uint32_t age_s;
} dc_bambu_found_t;
