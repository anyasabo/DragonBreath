// SPDX-License-Identifier: MIT
// pb_ha_fmt: the Home Assistant MQTT climate vocabulary of DragonBreath (roadmap I1).
// The modes are the v3 modes (off, auto, heat, dry, fan_only), and the action is the v3 action
// with the C4 mapping to the hvac_action values of Home Assistant. Thus Home Assistant,
// API v3 and the metrics use one vocabulary (D6).
//
// Pure: each function reads only its arguments. tests/pb_ha_host_test.c covers them.
// The values of Home Assistant 2026.12 (MQTT climate): the modes are a subset of
// auto, off, cool, heat, dry and fan_only. The actions are off, heating, cooling,
// drying, idle and fan.
#pragma once

#include <stddef.h>

#include "pb_policy_status.h"

// The climate mode of a policy mode: "off", "auto", "heat", "dry" or "fan_only".
const char *pb_ha_mode(pb_mode_t mode);

// The hvac_action of a v3 action: waiting and holding give "idle", cooling_down
// and filtering give "fan", fault gives "off". The others keep their name.
const char *pb_ha_action(pb_v3_action_t action);

typedef enum {
    PB_HA_MODE_CMD_OFF,      // "off", and each payload that is not a known mode
    PB_HA_MODE_CMD_HEAT,     // Manual heat at the remembered target
    PB_HA_MODE_CMD_AUTO,     // arm AUTO with its remembered values
    PB_HA_MODE_CMD_REFUSED,  // "dry": a drying run needs a target and hours
    PB_HA_MODE_CMD_FAN_ONLY, // the blower alone, no heat
} pb_ha_mode_cmd_t;

// The command of a payload of <prefix>/mode/set (a C string).
pb_ha_mode_cmd_t pb_ha_parse_mode(const char *payload);

// Each builder writes a C string into buf and returns the snprintf() result:
// if it is not in 0..len-1, the document did not fit, and the caller must not
// publish it.

// The discovery config of the climate entity (full control).
int pb_ha_climate_config(char *buf, size_t len, const char *prefix);

// The discovery config of the sensor "DragonBreath Action" (read-only mode, which
// has no climate entity).
int pb_ha_action_sensor_config(char *buf, size_t len, const char *prefix);

// The retained state document of <prefix>/state:
// {"chamber","ptc","target","mode","action","fan"}.
int pb_ha_state_json(char *buf, size_t len, const pb_policy_snapshot_t *s);
