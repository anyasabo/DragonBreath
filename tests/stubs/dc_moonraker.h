#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char host[64];
    uint16_t port;
    char api_key[65];
} dc_moonraker_config_t;

// The status of the pinned dragon-core fork (main/idf_component.yml).
typedef enum {
    DC_MK_DISABLED,       // no config saved
    DC_MK_DISCONNECTED,   // config present, not currently connected
    DC_MK_CONNECTING,
    DC_MK_CONNECTED,      // websocket up, subscribe in flight
    DC_MK_SUBSCRIBED,     // receiving status updates
} dc_moonraker_state_t;

typedef enum {
    DC_PRINTER_UNKNOWN = 0,
    DC_PRINTER_IDLE,
    DC_PRINTER_PREPARING,
    DC_PRINTER_PRINTING,
    DC_PRINTER_PAUSED,
    DC_PRINTER_COMPLETE,
    DC_PRINTER_ERROR,
} dc_printer_state_t;

typedef struct {
    dc_moonraker_state_t state;
    dc_printer_state_t printer;
    bool printing;
    float bed_temp;
    float bed_target;
    float extruder_temp;
    float chamber_temp;
    float progress;
    char filename[64];
    char material[16];
    bool db_present;
    bool db_connected;
    bool db_fault;
    bool db_inhibited;
    float db_target;
    char db_mode[12];
} dc_moonraker_status_t;
