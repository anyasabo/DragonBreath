// SPDX-License-Identifier: MIT
// pb_api_v3_settings — the documents and bodies of /api/v3/settings and
// /api/v3/zones (api/openapi.yaml).
//
// Pure: the functions read structs and cJSON trees and fill structs. They call
// no getter and no setter, so the host test (tests/pb_api_v3_host_test.c)
// covers each field and each error. pb_api_v3.c reads the values and the limits
// on the device and calls the same setters as v2.
//
// A patch is all or nothing: the parser checks each field before pb_api_v3.c
// changes one, so one bad field changes nothing.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cJSON.h"
#include "pb_api_v3_codes.h"   // generated from api/openapi.yaml

typedef struct {
    float max_target_c;
    uint32_t comms_timeout_s;
    float cool_release_c;
    float foldback_cut_c;              // 0: auto (the value of the board)
    float filter_temp_c;
    bool filter_auto;
    uint8_t follow_min_c;
    uint8_t follow_max_c;
    pb_v3_follow_above_t follow_above;
    pb_v3_boot_mode_t boot_mode;
    bool leds_enabled;
    bool swap_thermistors;             // the stored value: it applies after a reboot
    float chamber_offset_c;
    float ptc_offset_c;
    pb_v3_heater_method_t heater_method;
    bool read_auth;
    bool ui_update_check;
    pb_v3_temperature_unit_t ui_temperature_unit;
} pb_v3_settings_t;

typedef struct {
    float min, max, def;
} pb_v3_range_t;

// The limits and the defaults. pb_api_v3.c fills them from the constants of
// pb_heater, pb_policy and pb_ntc.
typedef struct {
    pb_v3_range_t max_target_c;
    pb_v3_range_t comms_timeout_s;
    pb_v3_range_t cool_release_c;
    pb_v3_range_t foldback_cut_c;      // def is not used: the default is auto
    float foldback_auto_c;             // the auto value of this board
    pb_v3_range_t filter_temp_c;
    bool filter_auto_def;
    uint8_t follow_lowest_c;           // the lowest follow value. The highest is max_target_c.
    uint8_t follow_min_def, follow_max_def;
    float offset_max_c;                // the offsets are -offset_max_c..offset_max_c, default 0
    bool swap_active;                  // the mapping of this boot
    float ptc_cutoff_c;                // the fixed hard cutoffs (not settings)
    float chamber_cutoff_c;
} pb_v3_settings_limits_t;

// The defaults of the settings with no number limit (the documented defaults).
#define PB_V3_FOLLOW_ABOVE_DEF   PB_V3_FOLLOW_ABOVE_CLAMP
#define PB_V3_BOOT_MODE_DEF      PB_V3_BOOT_MODE_OFF
#define PB_V3_LEDS_ENABLED_DEF   true
#define PB_V3_SWAP_DEF           false
#define PB_V3_HEATER_METHOD_DEF  PB_V3_HEATER_METHOD_BANGBANG
#define PB_V3_READ_AUTH_DEF      false
#define PB_V3_UI_UPDATE_DEF      true
#define PB_V3_UI_UNIT_DEF        PB_V3_TEMPERATURE_UNIT_C

// A bit for each field of a patch.
enum {
    PB_V3_SET_MAX_TARGET    = 1u << 0,
    PB_V3_SET_COMMS         = 1u << 1,
    PB_V3_SET_COOL_RELEASE  = 1u << 2,
    PB_V3_SET_FOLDBACK      = 1u << 3,
    PB_V3_SET_FILTER_TEMP   = 1u << 4,
    PB_V3_SET_FILTER_AUTO   = 1u << 5,
    PB_V3_SET_FOLLOW        = 1u << 6,   // follow_min_c, follow_max_c or follow_above
    PB_V3_SET_BOOT_MODE     = 1u << 7,
    PB_V3_SET_LEDS          = 1u << 8,
    PB_V3_SET_SWAP          = 1u << 9,
    PB_V3_SET_CHAMBER_OFF   = 1u << 10,
    PB_V3_SET_PTC_OFF       = 1u << 11,
    PB_V3_SET_METHOD        = 1u << 12,
    PB_V3_SET_UI_UPDATE     = 1u << 13,
    PB_V3_SET_UI_UNIT       = 1u << 14,
    PB_V3_SET_READ_AUTH     = 1u << 15,
};

typedef struct {
    char field[32];                    // "max_target_c", "ui.temperature_unit", "zones[2].name"
    pb_v3_setting_constraint_t constraint;
    float limit;                       // NAN: no limit
} pb_v3_setting_error_t;

// The settings document. NULL if an allocation failed.
cJSON *pb_v3_settings_json(const pb_v3_settings_t *cur, const pb_v3_settings_limits_t *lim);

// Check a patch. true: *out is cur with the changes, and *changed has a bit for
// each changed field. A lower max_target_c also lowers the follow range
// (pb_policy_follow_fit), as in v2. false: *err tells the first bad field.
bool pb_v3_settings_patch(const cJSON *body, const pb_v3_settings_t *cur,
                          const pb_v3_settings_limits_t *lim, pb_v3_settings_t *out,
                          uint32_t *changed, pb_v3_setting_error_t *err);

// The invalid_setting error document. NULL if an allocation failed.
cJSON *pb_v3_setting_error_json(const pb_v3_setting_error_t *err);

// ---- session ----------------------------------------------------------------------------

// The SessionState document of GET /api/v3/session. NULL if an allocation failed.
cJSON *pb_v3_session_json(bool token_set, bool token_required, bool signed_in);

// ---- zones ----------------------------------------------------------------------------

#define PB_V3_ZONE_NAME_MAX 11
#define PB_V3_ZONES_MAX     24          // at least the built-in and the custom zones

typedef struct {
    char name[PB_V3_ZONE_NAME_MAX + 1];
    uint8_t target_c;
    uint8_t default_c;
    bool custom;
} pb_v3_zone_t;

typedef struct {
    pb_v3_zone_t set[PB_V3_ZONES_MAX];
    unsigned n_set;
    char remove[PB_V3_ZONES_MAX][PB_V3_ZONE_NAME_MAX + 1];
    unsigned n_remove;
} pb_v3_zones_put_t;

// The zones document. NULL if an allocation failed.
cJSON *pb_v3_zones_json(const pb_v3_zone_t *zones, unsigned n, unsigned max_c,
                        unsigned custom_max);

// Check a PUT body against the zones now: the names (case-insensitive, as in
// dc_bambu), the targets (0..max_c), the number of custom zones after the
// change, and that each removed zone is custom.
bool pb_v3_zones_put_parse(const cJSON *body, const pb_v3_zone_t *zones, unsigned n,
                           unsigned max_c, unsigned custom_max, pb_v3_zones_put_t *out,
                           pb_v3_setting_error_t *err);

// The body of POST /api/v3/first-heat: {"action": "rerun" | "apply_swap"}.
bool pb_v3_first_heat_parse(const cJSON *body, pb_v3_first_heat_action_t *out);
