// SPDX-License-Identifier: MIT
// pb_api_v3_json — the JSON documents of API v3. See pb_api_v3_json.h.
#include "pb_api_v3_json.h"

#include <math.h>
#include <stdio.h>

// ---- builder helpers ------------------------------------------------------------------
// Each cJSON_Add* call can fail when the heap is low. A document with a missing
// field is a wrong state, so each helper records a failure in *ok, and a builder
// returns NULL (no document) if one add failed. The helpers accept a NULL parent:
// then they only record the failure.

static cJSON *obj(bool *ok, cJSON *o, const char *k)
{
    cJSON *c = cJSON_AddObjectToObject(o, k);
    if (!c) *ok = false;
    return c;
}

// A NULL v (a generated _str() of a code out of range) is a failure: a code
// that the schema does not list is a wrong state.
static void str(bool *ok, cJSON *o, const char *k, const char *v)
{
    if (!v || !cJSON_AddStringToObject(o, k, v)) *ok = false;
}

static void num(bool *ok, cJSON *o, const char *k, double v)
{
    if (!cJSON_AddNumberToObject(o, k, v)) *ok = false;
}

static void boolean(bool *ok, cJSON *o, const char *k, bool v)
{
    if (!cJSON_AddBoolToObject(o, k, v)) *ok = false;
}

static void null(bool *ok, cJSON *o, const char *k)
{
    if (!cJSON_AddNullToObject(o, k)) *ok = false;
}

// A temperature with 1 decimal (a raw literal, so that cJSON does not print the
// float error), or null if the value is not finite.
static void temp(bool *ok, cJSON *o, const char *k, float v)
{
    if (!isfinite(v)) {
        null(ok, o, k);
        return;
    }
    char b[16];
    snprintf(b, sizeof b, "%.1f", (double)v);
    if (!cJSON_AddRawToObject(o, k, b)) *ok = false;
}

// Tenths of a degree as a number with one decimal, with no float error.
static void tenths(bool *ok, cJSON *o, const char *k, int32_t dc)
{
    char b[16];
    int64_t a = dc < 0 ? -(int64_t)dc : dc;
    snprintf(b, sizeof b, "%s%lld.%lld", dc < 0 ? "-" : "", (long long)(a / 10), (long long)(a % 10));
    if (!cJSON_AddRawToObject(o, k, b)) *ok = false;
}

// A fraction 0..1 with 3 decimals. A value that is not finite or out of range is a
// control error: send the nearest limit, so the document keeps its schema.
static void fraction(bool *ok, cJSON *o, const char *k, float v)
{
    double d = isfinite(v) ? (double)v : 0.0;
    d = d < 0.0 ? 0.0 : d > 1.0 ? 1.0 : d;
    char b[16];
    snprintf(b, sizeof b, "%.3f", d);
    if (!cJSON_AddRawToObject(o, k, b)) *ok = false;
}

static cJSON *done(bool ok, cJSON *o)
{
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}

// ---- codes ------------------------------------------------------------------------------
// The strings come from the generated tables (pb_api_v3_codes.h). Here only the
// map from a firmware value to a v3 code. pb_policy_status.c has the maps of
// the policy values.

static pb_v3_sensor_status_t sensor_status(pb_ntc_status_t s)
{
    switch (s) {
    case PB_NTC_OK:    return PB_V3_SENSOR_STATUS_OK;
    case PB_NTC_OPEN:  return PB_V3_SENSOR_STATUS_OPEN;
    case PB_NTC_SHORT: return PB_V3_SENSOR_STATUS_SHORT;
    default:           return PB_V3_SENSOR_STATUS_UNINIT;
    }
}

// Why the blower runs: a fault or an inhibit, the cooldown purge after heat, the
// heat, the mode fan only, the AUTO filtration band. "off": no cause. The causes of
// the policy tick (pb_policy.c want_airflow).
static pb_v3_fan_reason_t fan_reason(const pb_policy_snapshot_t *s)
{
    if (s->fault_latched || s->inhibited) return PB_V3_FAN_REASON_FAULT;
    if (s->thermal_purge) return PB_V3_FAN_REASON_COOLING_DOWN;
    if (s->heater_demand) return PB_V3_FAN_REASON_HEATER;
    if (s->mode == PB_MODE_FAN_ONLY) return PB_V3_FAN_REASON_FAN_ONLY;
    if (s->auto_filtering) return PB_V3_FAN_REASON_AUTO_FILTER;
    return PB_V3_FAN_REASON_OFF;
}

// ---- documents --------------------------------------------------------------------------

static void sensor(bool *ok, cJSON *sensors, const char *k, float c, pb_ntc_status_t st)
{
    cJSON *o = obj(ok, sensors, k);
    temp(ok, o, "temperature_c", st == PB_NTC_OK ? c : NAN);
    str(ok, o, "status", pb_v3_sensor_status_str(sensor_status(st)));
}

cJSON *pb_v3_state_json(const pb_v3_state_in_t *in)
{
    const pb_policy_snapshot_t *s = &in->snap;
    bool ok = true;
    cJSON *o = cJSON_CreateObject();
    if (!o) return NULL;
    num(&ok, o, "api_version", PB_API_V3_VERSION);
    str(&ok, o, "device_id", in->device_id);
    str(&ok, o, "boot_id", in->boot_id);
    str(&ok, o, "firmware", in->firmware);
    num(&ok, o, "revision", s->state_revision);
    str(&ok, o, "mode", pb_v3_mode_str(pb_v3_mode_of(s->mode)));

    pb_policy_status_t st = pb_policy_status(s, in->printer.state);
    cJSON *status = obj(&ok, o, "status");
    str(&ok, status, "action", pb_v3_action_str(st.action));
    if (st.has_reason)
        str(&ok, status, "reason", pb_v3_heat_reason_str(st.reason));
    else
        null(&ok, status, "reason");
    str(&ok, status, "follow", pb_v3_follow_status_str(pb_v3_follow_of(s->follow_status)));

    cJSON *target = obj(&ok, o, "target");
    str(&ok, target, "source", pb_v3_target_source_str(pb_v3_target_source_of(s->target_source)));
    temp(&ok, target, "requested_c", s->requested_target_c);
    temp(&ok, target, "effective_c", s->effective_target_c);
    temp(&ok, target, "maximum_c", in->max_target_c);

    // The time to the device deadline of a Manual or a Dry run. null: no
    // deadline (another mode, or a Manual run with a lease of Home Assistant or
    // Klipper MQTT).
    uint32_t remaining = s->mode == PB_MODE_DRYING   ? s->drying_remaining_s
                       : s->mode == PB_MODE_POWER_ON ? s->power_on_remaining_s
                       : 0;
    cJSON *run = obj(&ok, o, "run");
    if (remaining) {
        num(&ok, run, "remaining_s", remaining);
        // params.auto_armed: AUTO is armed, or it is the resume mode of a Manual run
        // (auto_memory_sync_locked() of pb_policy.c). At its deadline, such a run goes back
        // to AUTO (restore_or_off_locked()). A Dry run never goes back to AUTO.
        bool resume_auto = s->mode == PB_MODE_POWER_ON && s->params.auto_armed;
        str(&ok, run, "next_mode", pb_v3_mode_str(pb_v3_mode_of(resume_auto ? PB_MODE_AUTO : PB_MODE_OFF)));
    } else {
        null(&ok, run, "remaining_s");
        null(&ok, run, "next_mode");
    }

    cJSON *heater = obj(&ok, o, "heater");
    boolean(&ok, heater, "demand", s->heater_demand);
    boolean(&ok, heater, "output", s->heater_output);
    fraction(&ok, heater, "duty", in->heater.duty);
    str(&ok, heater, "constraint", pb_v3_heater_constraint_str(in->heater.constraint));
    pb_v3_regulation_source_t reg_source;
    float reg_c = pb_policy_regulation_c(s, &reg_source);
    cJSON *regulation = obj(&ok, heater, "regulation");
    str(&ok, regulation, "source", pb_v3_regulation_source_str(reg_source));
    temp(&ok, regulation, "temperature_c", reg_c);

    cJSON *sensors = obj(&ok, o, "sensors");
    sensor(&ok, sensors, "chamber", s->chamber_c, s->chamber_status);
    sensor(&ok, sensors, "ptc", s->ptc_c, s->ptc_status);

    cJSON *fan = obj(&ok, o, "fan");
    boolean(&ok, fan, "on", s->effective_fan_percent > 0);
    num(&ok, fan, "percent", s->effective_fan_percent > 100 ? 100 : s->effective_fan_percent);
    str(&ok, fan, "reason", pb_v3_fan_reason_str(fan_reason(s)));

    // The remembered values of each mode: the UI fills in its fields from them.
    // AUTO: the policy keeps a bed threshold (auto_bed_threshold_c), but the
    // AUTO tick does not use it since AUTO follows the printer: the bed preheat
    // starts at any bed target above 0. v3 does not show a value with no effect.
    cJSON *params = obj(&ok, o, "params");
    cJSON *heat = obj(&ok, params, "heat");
    temp(&ok, heat, "target_c", s->params.manual_target_c);
    cJSON *autop = obj(&ok, params, "auto");
    cJSON *preheat = obj(&ok, autop, "bed_preheat");
    boolean(&ok, preheat, "enabled", s->params.auto_follow_bed);
    temp(&ok, preheat, "target_c", s->params.auto_target_c);
    cJSON *dry = obj(&ok, params, "dry");
    temp(&ok, dry, "target_c", s->params.dry_target_c);
    num(&ok, dry, "hours", s->params.dry_hours);

    const pb_v3_printer_t *pr = &in->printer;
    cJSON *printer = obj(&ok, o, "printer");
    str(&ok, printer, "state", pb_v3_printer_state_str(pr->state));
    str(&ok, printer, "source", pb_v3_printer_source_str(pr->source));
    boolean(&ok, printer, "source_connected", pr->source_connected);
    boolean(&ok, printer, "chamber_target_available", isfinite(pr->chamber_target_c));
    temp(&ok, printer, "chamber_target_c", pr->chamber_target_c);
    temp(&ok, printer, "chamber_c", pr->chamber_c);
    temp(&ok, printer, "bed_target_c", pr->bed_target_c);
    if (pr->material[0])
        str(&ok, printer, "material", pr->material);
    else
        null(&ok, printer, "material");
    boolean(&ok, printer, "klipper_helper_present", pr->klipper_helper_present);

    // Codes, no text: the page has a message for each code (D6).
    const pb_v3_heater_t *h = &in->heater;
    cJSON *safety = obj(&ok, o, "safety");
    boolean(&ok, safety, "fault_latched", s->fault_latched);
    boolean(&ok, safety, "inhibited", s->inhibited);
    str(&ok, safety, "code", pb_v3_fault_code_str(h->code));
    cJSON *values = obj(&ok, safety, "values");
    temp(&ok, values, "limit_c", h->limit_c);
    if (h->timeout_s)
        num(&ok, values, "timeout_s", h->timeout_s);
    else
        null(&ok, values, "timeout_s");

    cJSON *fh = obj(&ok, o, "first_heat");
    str(&ok, fh, "state", pb_v3_first_heat_state_str(h->fh_state));
    str(&ok, fh, "stored", pb_v3_first_heat_stored_str(h->fh_stored));
    str(&ok, fh, "stock_hint", pb_v3_stock_hint_str(h->fh_stock_hint));
    tenths(&ok, fh, "ptc_rise_c", h->fh_ptc_rise_dc);
    tenths(&ok, fh, "chamber_rise_c", h->fh_chamber_rise_dc);
    // A stored wrong_roles result has two causes, and a swap fixes only one.
    if (h->fh_stored == PB_V3_FIRST_HEAT_STORED_WRONG_ROLES)
        str(&ok, fh, "advice_code", pb_v3_advice_code_str(PB_V3_ADVICE_CODE_CHECK_PLUGS_THEN_SWAP));
    else
        null(&ok, fh, "advice_code");

    cJSON *boot = obj(&ok, o, "boot");
    str(&ok, boot, "reset_reason", pb_v3_reset_reason_str(in->reset_reason));
    num(&ok, boot, "uptime_s", in->uptime_s);
    str(&ok, boot, "boot_mode_result", pb_v3_boot_mode_result_str(s->boot_mode_result));
    return done(ok, o);
}

cJSON *pb_v3_info_json(const pb_v3_info_in_t *in)
{
    bool ok = true;
    cJSON *o = cJSON_CreateObject();
    if (!o) return NULL;
    num(&ok, o, "api_version", PB_API_V3_VERSION);
    str(&ok, o, "device_id", in->device_id);
    str(&ok, o, "firmware", in->firmware);
    str(&ok, o, "build", pb_v3_build_kind_str(in->release_build ? PB_V3_BUILD_KIND_RELEASE
                                                                : PB_V3_BUILD_KIND_DEVELOPMENT));
    str(&ok, o, "network_mode", pb_v3_network_mode_str(in->ap_mode ? PB_V3_NETWORK_MODE_AP
                                                                    : PB_V3_NETWORK_MODE_STATION));
    num(&ok, o, "rref_kohm", in->rref_kohm < 0 ? 0 : in->rref_kohm);
    cJSON *update = obj(&ok, o, "update");
    str(&ok, update, "repo", in->update_repo);
    if (in->inactive_valid) {
        cJSON *slot = obj(&ok, o, "inactive_slot");
        str(&ok, slot, "project", in->inactive_project);
        str(&ok, slot, "version", in->inactive_version);
        str(&ok, slot, "label", in->inactive_label);
    } else {
        null(&ok, o, "inactive_slot");
    }
    return done(ok, o);
}

// Add item (owned) to o. On a failure, delete item.
static void own(bool *ok, cJSON *o, const char *k, cJSON *item)
{
    if (!item || !o || !cJSON_AddItemToObject(o, k, item)) {
        cJSON_Delete(item);
        *ok = false;
    }
}

cJSON *pb_v3_command_response_json(const char *request_id, cJSON *state)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o != NULL;
    str(&ok, o, "request_id", request_id);
    own(&ok, o, "state", state);
    return done(ok, o);
}

cJSON *pb_v3_error_json(pb_v3_error_code_t code, const char *request_id, cJSON *state)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o != NULL;
    str(&ok, o, "error", pb_v3_error_code_str(code));
    if (request_id) str(&ok, o, "request_id", request_id);
    if (state) own(&ok, o, "state", state);
    return done(ok, o);
}
