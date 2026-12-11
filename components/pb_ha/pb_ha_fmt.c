// SPDX-License-Identifier: MIT
#include "pb_ha_fmt.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

const char *pb_ha_mode(pb_mode_t mode)
{
    // The v3 mode names are the names of Home Assistant (D6).
    const char *name = pb_v3_mode_str(pb_v3_mode_of(mode));
    return name != NULL ? name : "off";
}

const char *pb_ha_action(pb_v3_action_t action)
{
    // No default: with -Wswitch-enum, a new Action code of api/openapi.yaml stops
    // the build until it has a mapping here.
    switch (action) {
    case PB_V3_ACTION_OFF:          return "off";
    case PB_V3_ACTION_IDLE:         return "idle";
    case PB_V3_ACTION_WAITING:      return "idle";
    case PB_V3_ACTION_HEATING:      return "heating";
    case PB_V3_ACTION_HOLDING:      return "idle";
    case PB_V3_ACTION_DRYING:       return "drying";
    case PB_V3_ACTION_COOLING_DOWN: return "fan";
    case PB_V3_ACTION_FILTERING:    return "fan";
    case PB_V3_ACTION_FAULT:        return "off";
    case PB_V3_ACTION__COUNT:       break;
    }
    return "off";
}

pb_ha_mode_cmd_t pb_ha_parse_mode(const char *payload)
{
    if (strcmp(payload, "heat") == 0) return PB_HA_MODE_CMD_HEAT;
    if (strcmp(payload, "auto") == 0) return PB_HA_MODE_CMD_AUTO;
    if (strcmp(payload, "dry") == 0) return PB_HA_MODE_CMD_REFUSED;
    if (strcmp(payload, "fan_only") == 0) return PB_HA_MODE_CMD_FAN_ONLY;
    return PB_HA_MODE_CMD_OFF;   // "off", or an unknown payload: the safe side
}

int pb_ha_climate_config(char *buf, size_t len, const char *p)
{
    // HA MQTT discovery with abbreviated keys. The state fields come from the one
    // retained <p>/state document through templates.
    return snprintf(buf, len,
        "{\"name\":\"DragonBreath\",\"uniq_id\":\"%s_climate\","
        "\"avty_t\":\"%s/availability\","
        "\"curr_temp_t\":\"%s/state\",\"curr_temp_tpl\":\"{{value_json.current}}\","
        "\"temp_stat_t\":\"%s/state\",\"temp_stat_tpl\":\"{{value_json.target}}\","
        "\"temp_cmd_t\":\"%s/temp/set\","
        "\"mode_stat_t\":\"%s/state\",\"mode_stat_tpl\":\"{{value_json.mode}}\","
        "\"mode_cmd_t\":\"%s/mode/set\","
        "\"act_t\":\"%s/state\",\"act_tpl\":\"{{value_json.action}}\","
        // temp_unit "C": the target and current values on the state and command
        // topics are Celsius. HA converts for display, and converts a setpoint of a
        // person (for example in °F) back to °C before it publishes to temp_cmd_t.
        "\"temp_unit\":\"C\","
        // "dry" is in the list, so that HA accepts the state of a Dry run. HA can
        // also send it as a command: pb_ha refuses it (pb_ha_parse_mode()).
        "\"modes\":[\"off\",\"auto\",\"heat\",\"dry\",\"fan_only\"],\"min_temp\":20,\"max_temp\":70,\"temp_step\":1,"
        "\"dev\":{\"ids\":[\"%s\"],\"name\":\"DragonBreath\",\"mdl\":\"Panda Breath\",\"mf\":\"DragonBreath\"}}",
        p, p, p, p, p, p, p, p, p);
}

int pb_ha_action_sensor_config(char *buf, size_t len, const char *p)
{
    return snprintf(buf, len,
        "{\"name\":\"DragonBreath Action\",\"uniq_id\":\"%s_action\","
        "\"avty_t\":\"%s/availability\",\"stat_t\":\"%s/state\","
        "\"val_tpl\":\"{{value_json.action}}\",\"dev\":{\"ids\":[\"%s\"]}}",
        p, p, p, p);
}

static void temp_text(char *out, size_t len, float c)
{
    if (isfinite(c)) snprintf(out, len, "%.1f", (double)c);
    else snprintf(out, len, "null");
}

int pb_ha_state_json(char *buf, size_t len, const pb_policy_snapshot_t *s)
{
    char cb[16], pb[16], rb[16];
    temp_text(cb, sizeof cb, s->chamber_c);
    temp_text(pb, sizeof pb, s->ptc_c);
    // "current" (the current temperature of the climate entity) is the temperature
    // that the controller regulates on, so it agrees with the action and the target.
    temp_text(rb, sizeof rb, pb_policy_regulation_c(s, NULL));
    // The action does not depend on the printer state: only the reason does
    // (pb_policy_status(), checked by tests/pb_policy_status_host_test.c). Thus
    // pb_ha needs no printer input.
    pb_policy_status_t st = pb_policy_status(s, PB_V3_PRINTER_STATE_UNKNOWN);
    return snprintf(buf, len,
        "{\"chamber\":%s,\"ptc\":%s,\"current\":%s,\"target\":%.0f,\"mode\":\"%s\",\"action\":\"%s\",\"fan\":%u}",
        cb, pb, rb, (double)s->effective_target_c, pb_ha_mode(s->mode), pb_ha_action(st.action),
        (unsigned)s->effective_fan_percent);
}
