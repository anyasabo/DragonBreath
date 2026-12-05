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

static void str(bool *ok, cJSON *o, const char *k, const char *v)
{
    if (!cJSON_AddStringToObject(o, k, v ? v : "")) *ok = false;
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

static cJSON *done(bool ok, cJSON *o)
{
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}

// ---- codes ------------------------------------------------------------------------------
// The strings come from the generated tables (pb_api_v3_codes.h). Here only the
// map from a firmware value to a v3 code.

pb_v3_mode_t pb_v3_mode_of(pb_mode_t mode)
{
    switch (mode) {
    case PB_MODE_AUTO:     return PB_V3_MODE_AUTO;
    case PB_MODE_POWER_ON: return PB_V3_MODE_HEAT;
    case PB_MODE_DRYING:   return PB_V3_MODE_DRY;
    case PB_MODE_OFF:
    default:               return PB_V3_MODE_OFF;
    }
}

static pb_v3_sensor_status_t sensor_status(pb_ntc_status_t s)
{
    switch (s) {
    case PB_NTC_OK:    return PB_V3_SENSOR_STATUS_OK;
    case PB_NTC_OPEN:  return PB_V3_SENSOR_STATUS_OPEN;
    case PB_NTC_SHORT: return PB_V3_SENSOR_STATUS_SHORT;
    default:           return PB_V3_SENSOR_STATUS_UNINIT;
    }
}

pb_v3_target_source_t pb_v3_target_source_of(pb_target_source_t t)
{
    switch (t) {
    case PB_TARGET_SOURCE_MANUAL:          return PB_V3_TARGET_SOURCE_MANUAL;
    case PB_TARGET_SOURCE_DRYING:          return PB_V3_TARGET_SOURCE_DRYING;
    case PB_TARGET_SOURCE_FILAMENT_ZONE:   return PB_V3_TARGET_SOURCE_FILAMENT_ZONE;
    case PB_TARGET_SOURCE_PRINTER_CHAMBER: return PB_V3_TARGET_SOURCE_PRINTER_CHAMBER;
    case PB_TARGET_SOURCE_BED_PREHEAT:     return PB_V3_TARGET_SOURCE_BED_PREHEAT;
    case PB_TARGET_SOURCE_NONE:
    default:                               return PB_V3_TARGET_SOURCE_NONE;
    }
}

// Why the blower runs, in the order of the policy tick: a fault or an inhibit,
// the cooldown purge after heat, the heat, the AUTO filtration band, the manual
// filter. "off": the blower is off.
static pb_v3_fan_reason_t fan_reason(const pb_policy_snapshot_t *s)
{
    if (s->fault_latched || s->inhibited) return PB_V3_FAN_REASON_FAULT;
    if (s->thermal_purge) return PB_V3_FAN_REASON_COOLING_DOWN;
    if (s->heater_demand) return PB_V3_FAN_REASON_HEATER;
    if (s->auto_filtering) return PB_V3_FAN_REASON_AUTO_FILTER;
    if (s->requested_fan_percent) return PB_V3_FAN_REASON_FILTER;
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

    cJSON *target = obj(&ok, o, "target");
    str(&ok, target, "source", pb_v3_target_source_str(pb_v3_target_source_of(s->target_source)));
    temp(&ok, target, "requested_c", s->requested_target_c);
    temp(&ok, target, "effective_c", s->effective_target_c);
    temp(&ok, target, "maximum_c", in->max_target_c);

    // The time to the device deadline of a Manual or a Dry run. null: no
    // deadline (another mode, or a v2 Manual run with a lease).
    uint32_t remaining = s->mode == PB_MODE_DRYING   ? s->drying_remaining_s
                       : s->mode == PB_MODE_POWER_ON ? s->power_on_remaining_s
                       : 0;
    cJSON *run = obj(&ok, o, "run");
    if (remaining)
        num(&ok, run, "remaining_s", remaining);
    else
        null(&ok, run, "remaining_s");

    cJSON *heater = obj(&ok, o, "heater");
    boolean(&ok, heater, "demand", s->heater_demand);
    boolean(&ok, heater, "output", s->heater_output);

    cJSON *sensors = obj(&ok, o, "sensors");
    sensor(&ok, sensors, "chamber", s->chamber_c, s->chamber_status);
    sensor(&ok, sensors, "ptc", s->ptc_c, s->ptc_status);

    cJSON *fan = obj(&ok, o, "fan");
    boolean(&ok, fan, "on", s->effective_fan_percent > 0);
    boolean(&ok, fan, "filter", s->requested_fan_percent > 0);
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
    temp(&ok, printer, "bed_target_c", pr->bed_target_c);
    if (pr->material[0])
        str(&ok, printer, "material", pr->material);
    else
        null(&ok, printer, "material");
    boolean(&ok, printer, "klipper_helper_present", pr->klipper_helper_present);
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
