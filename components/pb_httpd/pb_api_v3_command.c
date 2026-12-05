// SPDX-License-Identifier: MIT
#include "pb_api_v3_command.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const cJSON *item(const cJSON *o, const char *k)
{
    return cJSON_IsObject(o) ? cJSON_GetObjectItemCaseSensitive(o, k) : NULL;
}

// A string of 1..max bytes, copied to out (max + 1 bytes).
static bool text(const cJSON *o, const char *k, char *out, size_t max)
{
    const cJSON *v = item(o, k);
    if (!cJSON_IsString(v) || !v->valuestring[0] || strlen(v->valuestring) > max)
        return false;
    snprintf(out, max + 1, "%s", v->valuestring);
    return true;
}

static bool number(const cJSON *o, const char *k, double *out)
{
    const cJSON *v = item(o, k);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble)) return false;
    *out = v->valuedouble;
    return true;
}

static bool whole(double v, double min, double max)
{
    return v >= min && v <= max && floor(v) == v;
}

static bool target(const cJSON *o, float *out)
{
    double v;
    if (!number(o, "target_c", &v)) return false;
    *out = (float)v;   // pb_policy checks the range, as for v2
    return true;
}

static bool hours(const cJSON *o, uint8_t *out)
{
    double v;
    if (!number(o, "hours", &v) || !whole(v, 1, PB_POLICY_POWER_ON_MAX_HOURS)) return false;
    *out = (uint8_t)v;   // pb_policy checks the limit of each mode
    return true;
}

static bool command_name(const cJSON *o, pb_v3_command_name_t *out)
{
    const cJSON *v = item(o, "name");
    if (!cJSON_IsString(v)) return false;
    for (unsigned i = 0; i < PB_V3_COMMAND_NAME__COUNT; i++) {
        if (strcmp(v->valuestring, pb_v3_command_name_str((pb_v3_command_name_t)i)) == 0) {
            *out = (pb_v3_command_name_t)i;
            return true;
        }
    }
    return false;
}

bool pb_v3_command_parse(const cJSON *root, pb_v3_command_t *out)
{
    *out = (pb_v3_command_t){0};
    if (!cJSON_IsObject(root)) return false;
    if (!text(root, "request_id", out->request_id, PB_V3_REQUEST_ID_MAX)) return false;

    const cJSON *actor = item(root, "actor");
    const cJSON *kind = item(actor, "kind");
    if (!cJSON_IsString(kind)) return false;
    if (strcmp(kind->valuestring, pb_v3_actor_kind_str(PB_V3_ACTOR_KIND_WEB)) == 0)
        out->source = DB_SOURCE_WEB;
    else if (strcmp(kind->valuestring, pb_v3_actor_kind_str(PB_V3_ACTOR_KIND_KLIPPER)) == 0)
        out->source = DB_SOURCE_KLIPPER;
    else
        return false;
    if (!text(actor, "id", out->actor_id, PB_POLICY_OWNER_LEN)) return false;

    const cJSON *rev = item(root, "expected_revision");
    if (rev) {
        double v;
        if (!number(root, "expected_revision", &v) || !whole(v, 0, (double)UINT32_MAX - 1))
            return false;
        out->has_revision = true;
        out->revision = (uint32_t)v;
    }

    const cJSON *cmd = item(root, "command");
    if (!command_name(cmd, &out->name)) return false;
    switch (out->name) {
    case PB_V3_COMMAND_NAME_OFF:
        return true;
    case PB_V3_COMMAND_NAME_FILTER: {
        const cJSON *on = item(cmd, "on");
        if (!cJSON_IsBool(on)) return false;
        out->filter_on = cJSON_IsTrue(on);
        return true;
    }
    case PB_V3_COMMAND_NAME_AUTO: {
        const cJSON *bp = item(cmd, "bed_preheat");
        if (bp) {
            const cJSON *en = item(bp, "enabled");
            if (!cJSON_IsBool(en) || !target(bp, &out->target_c)) return false;
            out->has_bed_preheat = true;
            out->bed_preheat_enabled = cJSON_IsTrue(en);
        }
        return out->has_revision;
    }
    case PB_V3_COMMAND_NAME_HEAT:
    case PB_V3_COMMAND_NAME_DRY:
        return target(cmd, &out->target_c) && hours(cmd, &out->hours) && out->has_revision;
    case PB_V3_COMMAND_NAME_CLEAR_FAULT:
        return out->has_revision;
    default:
        return false;
    }
}

pb_v3_error_code_t pb_v3_policy_error(pb_policy_result_t r, const char **status)
{
    switch (r) {
    case PB_POLICY_INVALID:
        *status = "400 Bad Request";
        return PB_V3_ERROR_CODE_INVALID_COMMAND;
    case PB_POLICY_REVISION_CONFLICT:
        *status = "409 Conflict";
        return PB_V3_ERROR_CODE_REVISION_CONFLICT;
    case PB_POLICY_FAULT_LATCHED:
        *status = "409 Conflict";
        return PB_V3_ERROR_CODE_FAULT_LATCHED;
    case PB_POLICY_INHIBITED:
        *status = "409 Conflict";
        return PB_V3_ERROR_CODE_INHIBITED;
    case PB_POLICY_BUSY:
        *status = "409 Conflict";
        return PB_V3_ERROR_CODE_BUSY;
    case PB_POLICY_PERSIST_FAILED:
        *status = "500 Internal Server Error";
        return PB_V3_ERROR_CODE_PERSIST_FAILED;
    default:   // PB_POLICY_STALE_LEASE: v3 has no lease
        *status = "500 Internal Server Error";
        return PB_V3_ERROR_CODE_INTERNAL;
    }
}
