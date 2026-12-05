// SPDX-License-Identifier: MIT
// Host test of the API v3 documents (components/pb_httpd/pb_api_v3_json.c).
//
//   pb_api_v3_host_test             run the checks
//   pb_api_v3_host_test --dump DIR  also write each document to DIR/KIND/NAME.json
//
// tests/run_api_v3_host_test.sh compares the dump with api/fixtures (the fixtures
// of the UI) and checks each document against the schemas of api/openapi.yaml.
#include "pb_api_v3_json.h"
#include "pb_api_v3_printer.h"
#include "pb_api_v3_command.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int s_fail;

#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); s_fail++; } } while (0)

// ---- fixed inputs --------------------------------------------------------------------

static pb_v3_state_in_t base_state(void)
{
    pb_v3_state_in_t in = {
        .device_id = "dragonbreath-a060ac",
        .boot_id = "0123456789abcdef0123456789abcdef",
        .firmware = "v1.2.3",
        .max_target_c = 70.0f,
    };
    pb_policy_snapshot_t *s = &in.snap;
    s->state_revision = 7;
    s->mode = PB_MODE_OFF;
    s->source = DB_SOURCE_WEB;
    s->chamber_c = 24.3f;
    s->ptc_c = 25.0f;
    s->chamber_status = PB_NTC_OK;
    s->ptc_status = PB_NTC_OK;
    s->bed_c = 22.0f;
    s->params = (pb_policy_params_t){
        .manual_target_c = 45.0f, .auto_target_c = 60.0f, .auto_bed_threshold_c = 100.0f,
        .dry_target_c = 50.0f, .dry_hours = 4, .filter_temp_c = 40.0f,
        .follow_min_c = 40, .follow_max_c = 70, .boot_mode = PB_BOOT_MODE_OFF,
    };
    // A PrusaLink printer with a chamber target (the CORE One L), idle.
    dc_prusa_status_t ps = {
        .state = DC_PRUSA_ONLINE, .online = true, .bed_temp = 22.0f, .bed_target = 0.0f,
        .chamber_temp = 24.0f, .chamber_target = 0.0f, .printer_state = "IDLE",
    };
    pb_v3_printer_from_prusa(&ps, &in.printer);
    in.heater = (pb_v3_heater_t){
        .code = PB_V3_FAULT_CODE_NONE, .limit_c = NAN,
        .fh_state = PB_V3_FIRST_HEAT_STATE_PASS, .fh_stored = PB_V3_FIRST_HEAT_STORED_PASS,
        .fh_stock_hint = PB_V3_STOCK_HINT_NONE,
    };
    in.reset_reason = PB_V3_RESET_REASON_POWERON;
    in.uptime_s = 3600;
    return in;
}

typedef struct {
    const char *name;
    pb_v3_state_in_t in;
} state_case_t;

static void make_states(state_case_t *c, size_t *n)
{
    size_t i = 0;
    c[i] = (state_case_t){ "off", base_state() };
    i++;

    c[i] = (state_case_t){ "auto_armed", base_state() };
    c[i].in.snap.mode = PB_MODE_AUTO;
    c[i].in.snap.requested_target_c = 60.0f;
    c[i].in.snap.moonraker_connected = true;
    c[i].in.snap.target_source = PB_TARGET_SOURCE_PRINTER_CHAMBER;
    c[i].in.snap.follow_status = PB_FOLLOW_NO_TARGET;
    i++;

    c[i] = (state_case_t){ "auto_heating", base_state() };
    c[i].in.snap.mode = PB_MODE_AUTO;
    c[i].in.snap.requested_target_c = 60.0f;
    c[i].in.snap.effective_target_c = 60.0f;
    c[i].in.snap.moonraker_connected = true;
    c[i].in.snap.auto_engaged = true;
    c[i].in.snap.heater_demand = true;
    c[i].in.snap.heater_output = true;
    c[i].in.snap.effective_fan_percent = 100;
    c[i].in.snap.chamber_c = 41.5f;
    c[i].in.snap.ptc_c = 92.4f;
    c[i].in.snap.target_source = PB_TARGET_SOURCE_PRINTER_CHAMBER;
    c[i].in.snap.follow_status = PB_FOLLOW_IN_RANGE;
    c[i].in.snap.follow_requested_c = 60.0f;
    c[i].in.snap.follow_applied_c = 60.0f;
    {
        dc_prusa_status_t ps = {
            .state = DC_PRUSA_ONLINE, .online = true, .bed_temp = 100.0f, .bed_target = 100.0f,
            .chamber_temp = 41.0f, .chamber_target = 60.0f, .printer_state = "PRINTING",
            .material = "ASA",
        };
        pb_v3_printer_from_prusa(&ps, &c[i].in.printer);
    }
    i++;

    c[i] = (state_case_t){ "manual", base_state() };
    c[i].in.snap.mode = PB_MODE_POWER_ON;
    c[i].in.snap.requested_target_c = 50.0f;
    c[i].in.snap.effective_target_c = 50.0f;
    c[i].in.snap.heater_demand = true;
    c[i].in.snap.effective_fan_percent = 100;
    c[i].in.snap.power_on_remaining_s = 7200;
    c[i].in.snap.target_source = PB_TARGET_SOURCE_MANUAL;
    i++;

    c[i] = (state_case_t){ "dry", base_state() };
    c[i].in.snap.mode = PB_MODE_DRYING;
    c[i].in.snap.requested_target_c = 55.0f;
    c[i].in.snap.effective_target_c = 55.0f;
    c[i].in.snap.heater_demand = true;
    c[i].in.snap.heater_output = true;
    c[i].in.snap.effective_fan_percent = 100;
    c[i].in.snap.drying = true;
    c[i].in.snap.drying_remaining_s = 10800;
    c[i].in.snap.target_source = PB_TARGET_SOURCE_DRYING;
    i++;

    c[i] = (state_case_t){ "fault", base_state() };
    c[i].in.snap.state_revision = 9;
    c[i].in.snap.source = DB_SOURCE_SAFETY;
    c[i].in.snap.fault_latched = true;
    c[i].in.snap.ptc_c = 106.0f;
    c[i].in.snap.effective_fan_percent = 100;
    snprintf(c[i].in.snap.fault_reason, sizeof c[i].in.snap.fault_reason, "PTC over-temp");
    c[i].in.heater.code = PB_V3_FAULT_CODE_PTC_OVERTEMP;
    c[i].in.heater.limit_c = 105.0f;
    i++;

    c[i] = (state_case_t){ "inhibited", base_state() };
    c[i].in.snap.source = DB_SOURCE_SAFETY;
    c[i].in.snap.fault_latched = true;
    c[i].in.snap.inhibited = true;
    c[i].in.snap.effective_fan_percent = 100;
    c[i].in.heater.code = PB_V3_FAULT_CODE_INHIBITED;
    i++;

    c[i] = (state_case_t){ "setup_ap", base_state() };
    c[i].in.snap.state_revision = 0;
    c[i].in.snap.source = DB_SOURCE_BOOT;
    c[i].in.snap.chamber_status = PB_NTC_OPEN;
    c[i].in.snap.chamber_c = NAN;
    pb_v3_printer_from_link(DC_SRC_NONE, false, false, &c[i].in.printer);
    i++;

    *n = i;
}

typedef struct {
    const char *name;
    pb_v3_info_in_t in;
} info_case_t;

static void make_infos(info_case_t *c, size_t *n)
{
    const pb_v3_info_in_t station = {
        .device_id = "dragonbreath-a060ac",
        .firmware = "v1.2.3",
        .release_build = true,
        .update_repo = "anyasabo/DragonBreath",
        .inactive_valid = true,
        .inactive_project = "panda_breath",
        .inactive_version = "1.0.0",
        .inactive_label = "ota_1",
    };
    c[0] = (info_case_t){ "station", station };
    c[1] = (info_case_t){ "setup_ap", station };
    c[1].in.ap_mode = true;
    c[1].in.firmware = "9fef603";
    c[1].in.release_build = false;
    c[1].in.inactive_valid = false;
    *n = 2;
}

// ---- checks ----------------------------------------------------------------------------

static const cJSON *get(const cJSON *o, const char *path)
{
    char buf[128];
    snprintf(buf, sizeof buf, "%s", path);
    const cJSON *cur = o;
    for (char *save = NULL, *k = strtok_r(buf, ".", &save); k; k = strtok_r(NULL, ".", &save))
        cur = cJSON_GetObjectItemCaseSensitive(cur, k);
    return cur;
}

static bool str_is(const cJSON *o, const char *path, const char *want)
{
    const cJSON *v = get(o, path);
    return cJSON_IsString(v) && strcmp(v->valuestring, want) == 0;
}

static bool num_is(const cJSON *o, const char *path, double want)
{
    const cJSON *v = get(o, path);
    return cJSON_IsNumber(v) && fabs(v->valuedouble - want) < 1e-6;
}

// Print and parse the document, as a client does: the temperatures are raw
// literals in the tree, numbers only after a parse.
static cJSON *reparse(cJSON *o)
{
    if (!o) return NULL;
    char *text = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    cJSON *back = text ? cJSON_Parse(text) : NULL;
    cJSON_free(text);
    return back;
}

static cJSON *state_doc(const pb_v3_state_in_t *in) { return reparse(pb_v3_state_json(in)); }
static cJSON *info_doc(const pb_v3_info_in_t *in) { return reparse(pb_v3_info_json(in)); }

static void check_states(const state_case_t *c, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        cJSON *o = state_doc(&c[i].in);
        CHECK(o != NULL);
        if (!o) continue;
        CHECK(num_is(o, "api_version", 3));
        CHECK(num_is(o, "revision", c[i].in.snap.state_revision));
        CHECK(str_is(o, "device_id", "dragonbreath-a060ac"));
        cJSON_Delete(o);
    }

    // The v3 mode names.
    CHECK(strcmp(pb_v3_mode_str(pb_v3_mode_of(PB_MODE_OFF)), "off") == 0);
    CHECK(strcmp(pb_v3_mode_str(pb_v3_mode_of(PB_MODE_AUTO)), "auto") == 0);
    CHECK(strcmp(pb_v3_mode_str(pb_v3_mode_of(PB_MODE_POWER_ON)), "heat") == 0);
    CHECK(strcmp(pb_v3_mode_str(pb_v3_mode_of(PB_MODE_DRYING)), "dry") == 0);
    // Each target source of the policy has its own v3 code.
    for (int t = PB_TARGET_SOURCE_NONE; t <= PB_TARGET_SOURCE_BED_PREHEAT; t++)
        for (int u = t + 1; u <= PB_TARGET_SOURCE_BED_PREHEAT; u++)
            CHECK(pb_v3_target_source_of((pb_target_source_t)t)
                  != pb_v3_target_source_of((pb_target_source_t)u));
    CHECK(strcmp(pb_v3_target_source_str(pb_v3_target_source_of(PB_TARGET_SOURCE_PRINTER_CHAMBER)),
                 "printer_chamber") == 0);

    // A run with a deadline gives its time left. Else null.
    pb_v3_state_in_t in = base_state();
    in.snap.mode = PB_MODE_POWER_ON;
    in.snap.power_on_remaining_s = 60;
    cJSON *o = state_doc(&in);
    CHECK(str_is(o, "mode", "heat"));
    CHECK(num_is(o, "run.remaining_s", 60));
    cJSON_Delete(o);
    in.snap.power_on_remaining_s = 0;   // a v2 lease run: no deadline
    o = state_doc(&in);
    CHECK(cJSON_IsNull(get(o, "run.remaining_s")));
    cJSON_Delete(o);
    in = base_state();
    in.snap.mode = PB_MODE_DRYING;
    in.snap.drying_remaining_s = 120;
    in.snap.power_on_remaining_s = 7;    // never read outside heat
    o = state_doc(&in);
    CHECK(num_is(o, "run.remaining_s", 120));
    cJSON_Delete(o);

    // A sensor with no valid value gives null, not a stale number.
    in = base_state();
    in.snap.chamber_status = PB_NTC_SHORT;
    in.snap.chamber_c = NAN;
    o = state_doc(&in);
    CHECK(cJSON_IsNull(get(o, "sensors.chamber.temperature_c")));
    CHECK(str_is(o, "sensors.chamber.status", "short"));
    CHECK(num_is(o, "sensors.ptc.temperature_c", 25.0));
    cJSON_Delete(o);

    // AUTO values: named by what they do.
    in = base_state();
    in.snap.params.auto_follow_bed = true;
    o = state_doc(&in);
    CHECK(cJSON_IsTrue(get(o, "params.auto.bed_preheat.enabled")));
    CHECK(num_is(o, "params.auto.bed_preheat.target_c", 60.0));
    CHECK(num_is(o, "params.heat.target_c", 45.0));
    CHECK(num_is(o, "params.dry.hours", 4));
    cJSON_Delete(o);

    // The fan: on, the manual filter request, and why.
    in = base_state();
    in.snap.requested_fan_percent = 100;
    in.snap.effective_fan_percent = 100;
    o = state_doc(&in);
    CHECK(cJSON_IsTrue(get(o, "fan.on")) && cJSON_IsTrue(get(o, "fan.filter")));
    CHECK(str_is(o, "fan.reason", "filter"));
    cJSON_Delete(o);
    in.snap.thermal_purge = true;
    o = state_doc(&in);
    CHECK(str_is(o, "fan.reason", "cooling_down"));
    cJSON_Delete(o);
    in.snap.fault_latched = true;
    o = state_doc(&in);
    CHECK(str_is(o, "fan.reason", "fault"));
    cJSON_Delete(o);
}

static void check_infos(const info_case_t *c, size_t n)
{
    CHECK(n == 2);
    cJSON *o = info_doc(&c[0].in);
    CHECK(str_is(o, "build", "release"));
    CHECK(str_is(o, "update.repo", "anyasabo/DragonBreath"));
    CHECK(str_is(o, "network_mode", "station"));
    CHECK(str_is(o, "inactive_slot.project", "panda_breath"));
    cJSON_Delete(o);
    o = info_doc(&c[1].in);
    CHECK(str_is(o, "build", "development"));
    CHECK(str_is(o, "network_mode", "ap"));
    CHECK(cJSON_IsNull(get(o, "inactive_slot")));
    cJSON_Delete(o);
}

// ---- safety ---------------------------------------------------------------------------------

static void check_safety(const state_case_t *c, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        cJSON *o = state_doc(&c[i].in);
        if (!strcmp(c[i].name, "fault")) {
            // The test of the roadmap (C5).
            CHECK(str_is(o, "safety.code", "ptc_overtemp"));
            CHECK(cJSON_IsTrue(get(o, "safety.fault_latched")));
            CHECK(num_is(o, "safety.values.limit_c", 105.0));
            CHECK(cJSON_IsNull(get(o, "safety.values.timeout_s")));
        } else if (!strcmp(c[i].name, "off")) {
            CHECK(str_is(o, "safety.code", "none"));
            CHECK(cJSON_IsNull(get(o, "safety.values.limit_c")));
            CHECK(str_is(o, "first_heat.state", "pass"));
            CHECK(cJSON_IsNull(get(o, "first_heat.advice_code")));
        }
        cJSON_Delete(o);
    }
    // A link loss has a timeout. A stored wrong_roles result has the advice.
    pb_v3_state_in_t in = base_state();
    in.snap.fault_latched = true;
    in.heater.code = PB_V3_FAULT_CODE_LINK_LOST;
    in.heater.timeout_s = 30;
    in.heater.fh_stored = PB_V3_FIRST_HEAT_STORED_WRONG_ROLES;
    cJSON *o = state_doc(&in);
    CHECK(str_is(o, "safety.code", "link_lost"));
    CHECK(num_is(o, "safety.values.timeout_s", 30));
    CHECK(str_is(o, "first_heat.advice_code", "check_plugs_then_swap"));
    cJSON_Delete(o);
}

// ---- boot ---------------------------------------------------------------------------------

static void check_boot(void)
{
    pb_v3_state_in_t in = base_state();
    in.reset_reason = PB_V3_RESET_REASON_BROWNOUT;
    in.uptime_s = 42;
    in.snap.boot_mode_result = PB_V3_BOOT_MODE_RESULT_AUTO_SKIPPED_UNCLEAN_RESET;
    cJSON *o = state_doc(&in);
    CHECK(str_is(o, "boot.reset_reason", "brownout"));
    CHECK(num_is(o, "boot.uptime_s", 42));
    CHECK(str_is(o, "boot.boot_mode_result", "auto_skipped_unclean_reset"));
    cJSON_Delete(o);
}

// ---- printer ------------------------------------------------------------------------------

static const char *pstate(const pb_v3_printer_t *p) { return pb_v3_printer_state_str(p->state); }

static void check_printer(void)
{
    pb_v3_printer_t p;

    // The test of the roadmap (C3): PrusaLink PRINTING with mode Off.
    pb_v3_state_in_t in = base_state();
    dc_prusa_status_t ps = {
        .state = DC_PRUSA_ONLINE, .online = true, .bed_temp = 90.0f, .bed_target = 100.0f,
        .chamber_temp = 30.0f, .chamber_target = 55.0f, .printer_state = "PRINTING",
        .material = "PETG",
    };
    pb_v3_printer_from_prusa(&ps, &in.printer);
    cJSON *o = state_doc(&in);
    CHECK(str_is(o, "mode", "off"));
    CHECK(str_is(o, "printer.state", "printing"));
    CHECK(cJSON_IsTrue(get(o, "printer.chamber_target_available")));
    CHECK(num_is(o, "printer.chamber_target_c", 55.0));
    CHECK(num_is(o, "printer.bed_target_c", 100.0));
    CHECK(str_is(o, "printer.material", "PETG"));
    CHECK(str_is(o, "printer.source", "prusalink"));
    CHECK(cJSON_IsTrue(get(o, "printer.source_connected")));
    cJSON_Delete(o);

    // PrusaLink: each printer.state string, and each connection state.
    static const struct { const char *in, *want; } prusa[] = {
        { "PRINTING", "printing" }, { "PAUSED", "paused" }, { "IDLE", "idle" },
        { "READY", "idle" }, { "FINISHED", "idle" }, { "STOPPED", "idle" },
        { "ERROR", "idle" }, { "BUSY", "unknown" }, { "ATTENTION", "unknown" },
        { "", "unknown" }, { "NEW_STATE", "unknown" },
    };
    for (size_t i = 0; i < sizeof prusa / sizeof prusa[0]; i++) {
        dc_prusa_status_t s = { .state = DC_PRUSA_ONLINE, .online = true, .chamber_target = NAN };
        snprintf(s.printer_state, sizeof s.printer_state, "%s", prusa[i].in);
        pb_v3_printer_from_prusa(&s, &p);
        CHECK(strcmp(pstate(&p), prusa[i].want) == 0);
        CHECK(!isfinite(p.chamber_target_c));   // stock printer firmware: no target
    }
    static const struct { dc_prusa_state_t in; bool online; const char *want; } prusa_conn[] = {
        { DC_PRUSA_DISABLED, false, "not_configured" }, { DC_PRUSA_CONNECTING, false, "offline" },
        { DC_PRUSA_AUTH_FAILED, false, "offline" }, { DC_PRUSA_OFFLINE, false, "offline" },
    };
    for (size_t i = 0; i < sizeof prusa_conn / sizeof prusa_conn[0]; i++) {
        // A stale status keeps no field: the source sends NAN and empty strings.
        dc_prusa_status_t s = { .state = prusa_conn[i].in, .online = prusa_conn[i].online,
                                .bed_temp = NAN, .chamber_temp = NAN, .chamber_target = NAN };
        pb_v3_printer_from_prusa(&s, &p);
        CHECK(strcmp(pstate(&p), prusa_conn[i].want) == 0);
        CHECK(!p.source_connected);
        CHECK(!isfinite(p.bed_target_c));
        CHECK(!isfinite(p.chamber_target_c));
    }

    // Moonraker (Klipper).
    static const struct { dc_printer_state_t in; bool printing; const char *want; } mk[] = {
        { DC_PRINTER_UNKNOWN, false, "unknown" }, { DC_PRINTER_IDLE, false, "idle" },
        { DC_PRINTER_PREPARING, false, "printing" }, { DC_PRINTER_PRINTING, true, "printing" },
        { DC_PRINTER_PAUSED, false, "paused" }, { DC_PRINTER_COMPLETE, false, "idle" },
        { DC_PRINTER_ERROR, false, "idle" },
    };
    for (size_t i = 0; i < sizeof mk / sizeof mk[0]; i++) {
        dc_moonraker_status_t s = { .state = DC_MK_SUBSCRIBED, .printer = mk[i].in,
                                    .printing = mk[i].printing, .bed_target = 60.0f };
        pb_v3_printer_from_moonraker(&s, &p);
        CHECK(strcmp(pstate(&p), mk[i].want) == 0);
        CHECK(p.source == PB_V3_PRINTER_SOURCE_KLIPPER && p.source_connected);
        CHECK(!isfinite(p.chamber_target_c));
    }
    static const struct { dc_moonraker_state_t in; const char *want; } mk_conn[] = {
        { DC_MK_DISABLED, "not_configured" }, { DC_MK_DISCONNECTED, "offline" },
        { DC_MK_CONNECTING, "offline" }, { DC_MK_CONNECTED, "offline" },
    };
    for (size_t i = 0; i < sizeof mk_conn / sizeof mk_conn[0]; i++) {
        dc_moonraker_status_t s = { .state = mk_conn[i].in, .printer = DC_PRINTER_PRINTING,
                                    .printing = true };
        pb_v3_printer_from_moonraker(&s, &p);
        CHECK(strcmp(pstate(&p), mk_conn[i].want) == 0);
        CHECK(!p.source_connected);
    }

    // Bambu.
    static const struct { dc_bambu_print_state_t in; bool printing; const char *want; } bb[] = {
        { DC_BAMBU_PRINT_UNKNOWN, false, "unknown" }, { DC_BAMBU_PRINT_IDLE, false, "idle" },
        { DC_BAMBU_PRINT_DOWNLOADING, false, "idle" }, { DC_BAMBU_PRINT_PREPARING, true, "printing" },
        { DC_BAMBU_PRINT_PRINTING, true, "printing" }, { DC_BAMBU_PRINT_PAUSED, true, "paused" },
        { DC_BAMBU_PRINT_COMPLETE, false, "idle" }, { DC_BAMBU_PRINT_ERROR, false, "idle" },
    };
    for (size_t i = 0; i < sizeof bb / sizeof bb[0]; i++) {
        dc_bambu_status_t s = { .state = DC_BAMBU_SUBSCRIBED, .connected = true,
                                .print_state = bb[i].in, .printing = bb[i].printing,
                                .bed_target = 55.0f, .filament = "PLA" };
        pb_v3_printer_from_bambu(&s, &p);
        CHECK(strcmp(pstate(&p), bb[i].want) == 0);
        CHECK(p.source == PB_V3_PRINTER_SOURCE_BAMBU && p.source_connected);
        CHECK(strcmp(p.material, "PLA") == 0);
    }
    static const struct { dc_bambu_state_t in; const char *want; } bb_conn[] = {
        { DC_BAMBU_DISABLED, "not_configured" }, { DC_BAMBU_DISCONNECTED, "offline" },
        { DC_BAMBU_CONNECTING, "offline" }, { DC_BAMBU_CONNECTED, "offline" },
    };
    for (size_t i = 0; i < sizeof bb_conn / sizeof bb_conn[0]; i++) {
        dc_bambu_status_t s = { .state = bb_conn[i].in, .printing = true,
                                .print_state = DC_BAMBU_PRINT_PRINTING, .filament = "PLA" };
        pb_v3_printer_from_bambu(&s, &p);
        CHECK(strcmp(pstate(&p), bb_conn[i].want) == 0);
        CHECK(!p.source_connected && p.material[0] == '\0');
    }

    // Home Assistant, Klipper MQTT and none: no print state.
    static const struct { dc_ctl_source_t src; bool configured, connected; const char *want, *source; } link[] = {
        { DC_SRC_HA, true, true, "unknown", "home_assistant" },
        { DC_SRC_HA, true, false, "offline", "home_assistant" },
        { DC_SRC_HA, false, false, "not_configured", "home_assistant" },
        { DC_SRC_KLIPPER_MQTT, true, true, "unknown", "klipper_mqtt" },
        { DC_SRC_KLIPPER_MQTT, true, false, "offline", "klipper_mqtt" },
        { DC_SRC_KLIPPER_MQTT, false, false, "not_configured", "klipper_mqtt" },
        { DC_SRC_NONE, false, false, "not_configured", "none" },
    };
    for (size_t i = 0; i < sizeof link / sizeof link[0]; i++) {
        pb_v3_printer_from_link(link[i].src, link[i].configured, link[i].connected, &p);
        CHECK(strcmp(pstate(&p), link[i].want) == 0);
        CHECK(strcmp(pb_v3_printer_source_str(p.source), link[i].source) == 0);
        CHECK(p.source_connected == link[i].connected);
        CHECK(!isfinite(p.chamber_target_c) && !isfinite(p.bed_target_c));
    }

    // Each source setting has a code.
    for (int src = 0; src < DC_SRC_MAX; src++)
        CHECK(pb_v3_printer_source_str(pb_v3_printer_source_of((dc_ctl_source_t)src)) != NULL);
}

// ---- low memory ------------------------------------------------------------------------
// Fail the Nth allocation of cJSON, for each N. A builder must then give NULL or
// the full document: never a document with a missing field.

static long s_alloc_left = -1;   // -1: no failure

static void *failing_malloc(size_t n)
{
    if (s_alloc_left == 0) return NULL;
    if (s_alloc_left > 0) s_alloc_left--;
    return malloc(n);
}

static char *print_and_delete(cJSON *o)
{
    char *t = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    return t;
}

static void check_low_memory(const pb_v3_state_in_t *state, const pb_v3_info_in_t *info)
{
    char *full_state = print_and_delete(pb_v3_state_json(state));
    char *full_info = print_and_delete(pb_v3_info_json(info));
    cJSON_Hooks hooks = { .malloc_fn = failing_malloc, .free_fn = free };
    cJSON_InitHooks(&hooks);
    int nulls = 0;
    for (long n = 0; n < 400; n++) {
        s_alloc_left = n;
        cJSON *a = pb_v3_state_json(state);
        cJSON *b = pb_v3_info_json(info);
        s_alloc_left = -1;
        char *ta = print_and_delete(a);
        char *tb = print_and_delete(b);
        if (!a) nulls++;
        CHECK(!a || (ta && strcmp(ta, full_state) == 0));
        CHECK(!b || (tb && strcmp(tb, full_info) == 0));
        cJSON_free(ta);
        cJSON_free(tb);
    }
    cJSON_InitHooks(NULL);
    CHECK(nulls > 10);   // the loop reached the failures
    cJSON_free(full_state);
    cJSON_free(full_info);
}

static void write_doc(const char *dir, const char *kind, const char *name, cJSON *o);

// ---- commands (C7) ----------------------------------------------------------------------

typedef struct {
    const char *name;   // the fixture name
    const char *body;
} body_case_t;

// Valid bodies: the parser accepts each one, and the schema check of
// run_api_v3_host_test.sh checks each one against CommandRequest.
static const body_case_t k_valid[] = {
    { "off", "{\"request_id\":\"r1\",\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"},"
             "\"command\":{\"name\":\"off\"}}" },
    { "auto", "{\"request_id\":\"r2\",\"expected_revision\":7,\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"},"
              "\"command\":{\"name\":\"auto\"}}" },
    { "auto_bed_preheat", "{\"request_id\":\"r3\",\"expected_revision\":7,"
              "\"actor\":{\"kind\":\"klipper\",\"id\":\"klipper\"},"
              "\"command\":{\"name\":\"auto\",\"bed_preheat\":{\"enabled\":true,\"target_c\":55}}}" },
    { "heat", "{\"request_id\":\"r4\",\"expected_revision\":0,\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"},"
              "\"command\":{\"name\":\"heat\",\"target_c\":45.5,\"hours\":2}}" },
    { "dry", "{\"request_id\":\"r5\",\"expected_revision\":7,\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"},"
             "\"command\":{\"name\":\"dry\",\"target_c\":50,\"hours\":12}}" },
    { "filter", "{\"request_id\":\"r6\",\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"},"
                "\"command\":{\"name\":\"filter\",\"on\":true}}" },
    { "clear_fault", "{\"request_id\":\"r7\",\"expected_revision\":7,"
                     "\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"},\"command\":{\"name\":\"clear_fault\"}}" },
};

#define ACTOR "\"actor\":{\"kind\":\"web\",\"id\":\"tab-1\"}"
// Bodies that the parser rejects with invalid_command. The schema check also
// expects each one to fail CommandRequest, so the parser and the schema agree.
static const body_case_t k_invalid[] = {
    // The test of the roadmap: heat needs hours.
    { "heat_no_hours", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                       "\"command\":{\"name\":\"heat\",\"target_c\":45}}" },
    { "heat_no_target", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                        "\"command\":{\"name\":\"heat\",\"hours\":2}}" },
    { "heat_hours_fraction", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                             "\"command\":{\"name\":\"heat\",\"target_c\":45,\"hours\":1.5}}" },
    { "heat_hours_zero", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                         "\"command\":{\"name\":\"heat\",\"target_c\":45,\"hours\":0}}" },
    { "heat_hours_25", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                       "\"command\":{\"name\":\"heat\",\"target_c\":45,\"hours\":25}}" },
    { "heat_target_string", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                            "\"command\":{\"name\":\"heat\",\"target_c\":\"45\",\"hours\":2}}" },
    { "heat_no_revision", "{\"request_id\":\"r\"," ACTOR ","
                          "\"command\":{\"name\":\"heat\",\"target_c\":45,\"hours\":2}}" },
    { "dry_no_revision", "{\"request_id\":\"r\"," ACTOR ","
                         "\"command\":{\"name\":\"dry\",\"target_c\":45,\"hours\":2}}" },
    { "auto_no_revision", "{\"request_id\":\"r\"," ACTOR ",\"command\":{\"name\":\"auto\"}}" },
    { "auto_preheat_partial", "{\"request_id\":\"r\",\"expected_revision\":1," ACTOR ","
                              "\"command\":{\"name\":\"auto\",\"bed_preheat\":{\"enabled\":true}}}" },
    { "clear_fault_no_revision", "{\"request_id\":\"r\"," ACTOR ",\"command\":{\"name\":\"clear_fault\"}}" },
    { "filter_no_on", "{\"request_id\":\"r\"," ACTOR ",\"command\":{\"name\":\"filter\"}}" },
    { "filter_on_number", "{\"request_id\":\"r\"," ACTOR ",\"command\":{\"name\":\"filter\",\"on\":1}}" },
    { "unknown_command", "{\"request_id\":\"r\"," ACTOR ",\"command\":{\"name\":\"power_on\"}}" },
    { "no_command", "{\"request_id\":\"r\"," ACTOR "}" },
    { "no_request_id", "{" ACTOR ",\"command\":{\"name\":\"off\"}}" },
    { "empty_request_id", "{\"request_id\":\"\"," ACTOR ",\"command\":{\"name\":\"off\"}}" },
    { "long_request_id", "{\"request_id\":\"0123456789012345678901234567890123456789012345678901234567890123x\","
                         ACTOR ",\"command\":{\"name\":\"off\"}}" },
    { "actor_kind_unknown", "{\"request_id\":\"r\",\"actor\":{\"kind\":\"ha\",\"id\":\"x\"},"
                            "\"command\":{\"name\":\"off\"}}" },
    { "actor_id_long", "{\"request_id\":\"r\",\"actor\":{\"kind\":\"web\","
                       "\"id\":\"0123456789012345678901234567890123\"},\"command\":{\"name\":\"off\"}}" },
    { "no_actor", "{\"request_id\":\"r\",\"command\":{\"name\":\"off\"}}" },
    { "revision_negative", "{\"request_id\":\"r\",\"expected_revision\":-1," ACTOR ","
                           "\"command\":{\"name\":\"off\"}}" },
    { "revision_fraction", "{\"request_id\":\"r\",\"expected_revision\":1.5," ACTOR ","
                           "\"command\":{\"name\":\"off\"}}" },
    { "not_an_object", "[1,2]" },
};
#undef ACTOR

static void check_commands(void)
{
    pb_v3_command_t c;
    for (size_t i = 0; i < sizeof k_valid / sizeof k_valid[0]; i++) {
        cJSON *o = cJSON_Parse(k_valid[i].body);
        CHECK(o != NULL);
        bool ok = pb_v3_command_parse(o, &c);
        if (!ok) fprintf(stderr, "valid body rejected: %s\n", k_valid[i].name);
        CHECK(ok);
        cJSON_Delete(o);
    }
    for (size_t i = 0; i < sizeof k_invalid / sizeof k_invalid[0]; i++) {
        cJSON *o = cJSON_Parse(k_invalid[i].body);
        CHECK(o != NULL);
        bool ok = pb_v3_command_parse(o, &c);
        if (ok) fprintf(stderr, "invalid body accepted: %s\n", k_invalid[i].name);
        CHECK(!ok);
        cJSON_Delete(o);
    }
    CHECK(!pb_v3_command_parse(NULL, &c));

    // The values of each command.
    cJSON *o = cJSON_Parse(k_valid[3].body);   // heat
    CHECK(pb_v3_command_parse(o, &c));
    CHECK(c.name == PB_V3_COMMAND_NAME_HEAT && c.target_c == 45.5f && c.hours == 2);
    CHECK(c.has_revision && c.revision == 0 && c.source == DB_SOURCE_WEB);
    CHECK(!strcmp(c.request_id, "r4") && !strcmp(c.actor_id, "tab-1"));
    cJSON_Delete(o);
    o = cJSON_Parse(k_valid[2].body);          // auto with bed_preheat
    CHECK(pb_v3_command_parse(o, &c));
    CHECK(c.name == PB_V3_COMMAND_NAME_AUTO && c.has_bed_preheat && c.bed_preheat_enabled);
    CHECK(c.target_c == 55.0f && c.source == DB_SOURCE_KLIPPER);
    cJSON_Delete(o);
    o = cJSON_Parse(k_valid[1].body);          // auto without bed_preheat
    CHECK(pb_v3_command_parse(o, &c));
    CHECK(c.name == PB_V3_COMMAND_NAME_AUTO && !c.has_bed_preheat);
    cJSON_Delete(o);
    o = cJSON_Parse(k_valid[5].body);          // filter
    CHECK(pb_v3_command_parse(o, &c));
    CHECK(c.name == PB_V3_COMMAND_NAME_FILTER && c.filter_on && !c.has_revision);
    cJSON_Delete(o);

    // The replay cache rule of v2: off and filter run again.
    CHECK(!pb_v3_command_cacheable(PB_V3_COMMAND_NAME_OFF));
    CHECK(!pb_v3_command_cacheable(PB_V3_COMMAND_NAME_FILTER));
    CHECK(pb_v3_command_cacheable(PB_V3_COMMAND_NAME_HEAT));
    CHECK(pb_v3_command_cacheable(PB_V3_COMMAND_NAME_CLEAR_FAULT));

    // Each policy result has a code and a status.
    const char *status = NULL;
    CHECK(pb_v3_policy_error(PB_POLICY_INVALID, &status) == PB_V3_ERROR_CODE_INVALID_COMMAND);
    CHECK(!strcmp(status, "400 Bad Request"));
    CHECK(pb_v3_policy_error(PB_POLICY_REVISION_CONFLICT, &status) == PB_V3_ERROR_CODE_REVISION_CONFLICT);
    CHECK(!strcmp(status, "409 Conflict"));
    CHECK(pb_v3_policy_error(PB_POLICY_FAULT_LATCHED, &status) == PB_V3_ERROR_CODE_FAULT_LATCHED);
    CHECK(pb_v3_policy_error(PB_POLICY_INHIBITED, &status) == PB_V3_ERROR_CODE_INHIBITED);
    CHECK(pb_v3_policy_error(PB_POLICY_BUSY, &status) == PB_V3_ERROR_CODE_BUSY);
    CHECK(!strcmp(status, "409 Conflict"));
    CHECK(pb_v3_policy_error(PB_POLICY_PERSIST_FAILED, &status) == PB_V3_ERROR_CODE_PERSIST_FAILED);
    CHECK(!strcmp(status, "500 Internal Server Error"));
    CHECK(pb_v3_policy_error(PB_POLICY_STALE_LEASE, &status) == PB_V3_ERROR_CODE_INTERNAL);

    // The response documents.
    pb_v3_state_in_t in = base_state();
    cJSON *r = pb_v3_command_response_json("r4", pb_v3_state_json(&in));
    CHECK(str_is(r, "request_id", "r4"));
    CHECK(num_is(r, "state.revision", 7));
    cJSON_Delete(r);
    r = pb_v3_error_json(PB_V3_ERROR_CODE_INVALID_COMMAND, "r", pb_v3_state_json(&in));
    CHECK(str_is(r, "error", "invalid_command"));
    CHECK(get(r, "message") == NULL);   // codes, no text
    CHECK(cJSON_IsObject(get(r, "state")));
    cJSON_Delete(r);
    r = pb_v3_error_json(PB_V3_ERROR_CODE_NOT_FOUND, NULL, NULL);
    CHECK(str_is(r, "error", "not_found"));
    CHECK(get(r, "request_id") == NULL && get(r, "state") == NULL);
    cJSON_Delete(r);
    // A code out of range has no string: no document, not an empty code.
    CHECK(pb_v3_error_json((pb_v3_error_code_t)PB_V3_ERROR_CODE__COUNT, NULL, NULL) == NULL);
    // A failed state build gives no document: the handler sends 500.
    CHECK(pb_v3_command_response_json("r", NULL) == NULL);
}

static void dump_commands(const char *dir)
{
    for (size_t i = 0; i < sizeof k_valid / sizeof k_valid[0]; i++)
        write_doc(dir, "command", k_valid[i].name, cJSON_Parse(k_valid[i].body));
    for (size_t i = 0; i < sizeof k_invalid / sizeof k_invalid[0]; i++)
        write_doc(dir, "command_invalid", k_invalid[i].name, cJSON_Parse(k_invalid[i].body));
    pb_v3_state_in_t in = base_state();
    write_doc(dir, "command_response", "heat",
              pb_v3_command_response_json("r4", pb_v3_state_json(&in)));
    write_doc(dir, "error", "fault_latched",
              pb_v3_error_json(PB_V3_ERROR_CODE_FAULT_LATCHED, "r4", pb_v3_state_json(&in)));
    write_doc(dir, "error", "not_found", pb_v3_error_json(PB_V3_ERROR_CODE_NOT_FOUND, NULL, NULL));
}

// ---- dump --------------------------------------------------------------------------------

static void write_doc(const char *dir, const char *kind, const char *name, cJSON *o)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, kind);
    if (mkdir(path, 0755) != 0 && errno != EEXIST) { perror(path); exit(2); }
    snprintf(path, sizeof path, "%s/%s/%s.json", dir, kind, name);
    char *text = cJSON_Print(o);
    FILE *f = fopen(path, "w");
    if (!f || !text) { perror(path); exit(2); }
    fprintf(f, "%s\n", text);
    fclose(f);
    cJSON_free(text);
    cJSON_Delete(o);
}

int main(int argc, char **argv)
{
    state_case_t states[16];
    info_case_t infos[4];
    size_t ns, ni;
    make_states(states, &ns);
    make_infos(infos, &ni);
    check_states(states, ns);
    check_infos(infos, ni);
    check_printer();
    check_safety(states, ns);
    check_boot();
    check_low_memory(&states[2].in, &infos[0].in);
    check_commands();

    if (argc == 3 && strcmp(argv[1], "--dump") == 0) {
        if (mkdir(argv[2], 0755) != 0 && errno != EEXIST) { perror(argv[2]); return 2; }
        for (size_t i = 0; i < ns; i++)
            write_doc(argv[2], "state", states[i].name, pb_v3_state_json(&states[i].in));
        for (size_t i = 0; i < ni; i++)
            write_doc(argv[2], "info", infos[i].name, pb_v3_info_json(&infos[i].in));
        dump_commands(argv[2]);
    }
    if (s_fail) {
        fprintf(stderr, "pb_api_v3 host test: %d failures\n", s_fail);
        return 1;
    }
    printf("pb_api_v3 host test: PASS\n");
    return 0;
}
