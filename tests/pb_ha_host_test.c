// SPDX-License-Identifier: MIT
// Host test of pb_ha_fmt (roadmap I1): the Home Assistant climate vocabulary of the
// discovery payload, the state document and the mode commands.
#include "pb_ha_fmt.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int s_fail;

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); s_fail++; } } while (0)

#define CHECK_STR(got, want) do { const char *g_ = (got), *w_ = (want); \
    if (g_ == NULL || strcmp(g_, w_) != 0) { \
        fprintf(stderr, "%s:%d: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, g_ ? g_ : "(null)", w_); \
        s_fail++; } } while (0)

#define CHECK_HAS(buf, part) do { if (strstr((buf), (part)) == NULL) { \
    fprintf(stderr, "%s:%d: \"%s\" not in %s\n", __FILE__, __LINE__, (part), (buf)); s_fail++; } } while (0)

static pb_policy_snapshot_t base(void)
{
    pb_policy_snapshot_t s = {0};
    s.mode = PB_MODE_OFF;
    s.source = DB_SOURCE_WEB;
    s.chamber_c = 25.0f;
    s.control_chamber_c = NAN;   // the heater regulates on its chamber sensor
    s.ptc_c = 25.0f;
    s.chamber_status = PB_NTC_OK;
    s.ptc_status = PB_NTC_OK;
    return s;
}

int main(void)
{
    char buf[1024];

    // The climate entity: the four modes of v3, and the action topic.
    int n = pb_ha_climate_config(buf, sizeof buf, "db");
    CHECK(n > 0 && n < (int)sizeof buf);
    CHECK_HAS(buf, "\"modes\":[\"off\",\"auto\",\"heat\",\"dry\",\"fan_only\"]");
    CHECK_HAS(buf, "\"act_t\":\"db/state\",\"act_tpl\":\"{{value_json.action}}\"");
    // The current temperature is the one that the controller regulates on.
    CHECK_HAS(buf, "\"curr_temp_tpl\":\"{{value_json.current}}\"");
    CHECK_HAS(buf, "\"mode_stat_t\":\"db/state\",\"mode_stat_tpl\":\"{{value_json.mode}}\"");
    CHECK_HAS(buf, "\"mode_cmd_t\":\"db/mode/set\"");
    // A buffer that is too small gives no part of a document.
    CHECK(pb_ha_climate_config(buf, 32, "db") >= 32);

    // The read-only sensor of the action.
    n = pb_ha_action_sensor_config(buf, sizeof buf, "db");
    CHECK(n > 0 && n < (int)sizeof buf);
    CHECK_HAS(buf, "\"uniq_id\":\"db_action\"");
    CHECK_HAS(buf, "\"val_tpl\":\"{{value_json.action}}\"");

    // The mode: the v3 names. Before I1, AUTO and Dry published "heat".
    CHECK_STR(pb_ha_mode(PB_MODE_OFF), "off");
    CHECK_STR(pb_ha_mode(PB_MODE_AUTO), "auto");
    CHECK_STR(pb_ha_mode(PB_MODE_POWER_ON), "heat");
    CHECK_STR(pb_ha_mode(PB_MODE_DRYING), "dry");
    CHECK_STR(pb_ha_mode(PB_MODE_FAN_ONLY), "fan_only");

    // The action: the C4 mapping to the hvac_action values of Home Assistant.
    CHECK_STR(pb_ha_action(PB_V3_ACTION_OFF), "off");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_IDLE), "idle");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_WAITING), "idle");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_HEATING), "heating");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_HOLDING), "idle");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_DRYING), "drying");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_COOLING_DOWN), "fan");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_FILTERING), "fan");
    CHECK_STR(pb_ha_action(PB_V3_ACTION_FAULT), "off");
    // Each value is one of the action values of Home Assistant 2026.12.
    static const char *const ha_actions[] = { "off", "heating", "cooling", "drying", "idle", "fan" };
    for (int a = 0; a < PB_V3_ACTION__COUNT; a++) {
        const char *got = pb_ha_action((pb_v3_action_t)a);
        bool known = false;
        for (size_t i = 0; i < sizeof ha_actions / sizeof ha_actions[0]; i++)
            known = known || (got != NULL && strcmp(got, ha_actions[i]) == 0);
        if (!known) { fprintf(stderr, "action %d: \"%s\" is not a HA action\n", a, got ? got : "(null)"); s_fail++; }
    }

    // The state document: AUTO that waits, a Dry run, a fault, a sensor with no reading.
    pb_policy_snapshot_t s = base();
    s.mode = PB_MODE_AUTO;
    n = pb_ha_state_json(buf, sizeof buf, &s);
    CHECK(n > 0 && n < (int)sizeof buf);
    CHECK_STR(buf, "{\"chamber\":25.0,\"ptc\":25.0,\"current\":25.0,\"target\":0,\"mode\":\"auto\",\"action\":\"idle\",\"fan\":0}");

    s = base();
    s.mode = PB_MODE_DRYING;
    s.heater_demand = true;
    s.effective_target_c = 65.0f;
    s.effective_fan_percent = 100;
    pb_ha_state_json(buf, sizeof buf, &s);
    CHECK_STR(buf, "{\"chamber\":25.0,\"ptc\":25.0,\"current\":25.0,\"target\":65,\"mode\":\"dry\",\"action\":\"drying\",\"fan\":100}");

    s = base();
    s.mode = PB_MODE_POWER_ON;
    s.fault_latched = true;
    s.chamber_c = NAN;
    pb_ha_state_json(buf, sizeof buf, &s);
    CHECK_STR(buf, "{\"chamber\":null,\"ptc\":25.0,\"current\":null,\"target\":0,\"mode\":\"heat\",\"action\":\"off\",\"fan\":0}");

    // AUTO at the printer target: the current temperature of the climate entity is
    // the regulation temperature (the printer value), and the action is "idle".
    s = base();
    s.mode = PB_MODE_AUTO;
    s.heater_demand = true;
    s.heater_holding = true;
    s.effective_target_c = 55.0f;
    s.control_chamber_c = 56.1f;
    s.chamber_c = 51.0f;
    pb_ha_state_json(buf, sizeof buf, &s);
    CHECK_STR(buf, "{\"chamber\":51.0,\"ptc\":25.0,\"current\":56.1,\"target\":55,\"mode\":\"auto\",\"action\":\"idle\",\"fan\":0}");

    // Fan only: the mode and the action "fan".
    s = base();
    s.mode = PB_MODE_FAN_ONLY;
    s.effective_fan_percent = 100;
    pb_ha_state_json(buf, sizeof buf, &s);
    CHECK_STR(buf, "{\"chamber\":25.0,\"ptc\":25.0,\"current\":25.0,\"target\":0,\"mode\":\"fan_only\",\"action\":\"fan\",\"fan\":100}");

    // The mode commands: off, heat, auto and fan_only. Dry needs a target and hours, so it is refused.
    // Another payload gives off, as before I1: the safe side.
    CHECK(pb_ha_parse_mode("off") == PB_HA_MODE_CMD_OFF);
    CHECK(pb_ha_parse_mode("heat") == PB_HA_MODE_CMD_HEAT);
    CHECK(pb_ha_parse_mode("auto") == PB_HA_MODE_CMD_AUTO);
    CHECK(pb_ha_parse_mode("dry") == PB_HA_MODE_CMD_REFUSED);
    CHECK(pb_ha_parse_mode("fan_only") == PB_HA_MODE_CMD_FAN_ONLY);
    CHECK(pb_ha_parse_mode("cool") == PB_HA_MODE_CMD_OFF);
    CHECK(pb_ha_parse_mode("") == PB_HA_MODE_CMD_OFF);

    if (s_fail) { fprintf(stderr, "pb_ha host test: %d failures\n", s_fail); return 1; }
    printf("pb_ha host test: ok\n");
    return 0;
}
