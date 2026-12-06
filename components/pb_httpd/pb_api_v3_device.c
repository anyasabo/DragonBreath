// SPDX-License-Identifier: MIT
#include "pb_api_v3_device.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

bool pb_v3_device_check(pb_v3_device_action_t action, bool armed, bool rollback_can_lose_latch,
                        bool confirmed, const char **status, pb_v3_error_code_t *code)
{
    if (armed) {
        *status = "409 Conflict";
        *code = PB_V3_ERROR_CODE_HEATER_ACTIVE;
        return false;
    }
    // Older firmware reads only the legacy key of the latch (pb_httpd.c
    // boot_inactive_post).
    if (action == PB_V3_DEVICE_ACTION_BOOT_INACTIVE && rollback_can_lose_latch) {
        *status = "409 Conflict";
        *code = PB_V3_ERROR_CODE_FAULT_LATCHED;
        return false;
    }
    if (action == PB_V3_DEVICE_ACTION_FACTORY_RESET && !confirmed) {
        *status = "400 Bad Request";
        *code = PB_V3_ERROR_CODE_CONFIRMATION_REQUIRED;
        return false;
    }
    return true;
}

// UTC with ms: 2026-12-05T19:58:21.500Z.
static bool iso8601(int64_t unix_ms, char out[32])
{
    time_t sec = (time_t)(unix_ms / 1000);
    struct tm tm;
    if (!gmtime_r(&sec, &tm)) return false;
    size_t n = strftime(out, 32, "%Y-%m-%dT%H:%M:%S", &tm);
    if (n == 0) return false;
    snprintf(out + n, 32 - n, ".%03dZ", (int)(unix_ms % 1000));
    return true;
}

// The text before the first ": " if it is one short word ("btn", "printer").
static bool action_of(const char *text, char out[16])
{
    const char *colon = strstr(text, ": ");
    size_t n = colon ? (size_t)(colon - text) : 0;
    if (n == 0 || n >= 16) return false;
    for (size_t i = 0; i < n; i++)
        if (!((text[i] >= 'a' && text[i] <= 'z') || text[i] == '_' || text[i] == '-')) return false;
    memcpy(out, text, n);
    out[n] = '\0';
    return true;
}

cJSON *pb_v3_logs_json(const pb_v3_log_entry_t *e, size_t n, uint32_t now_ms, int64_t wall_now_ms)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o && cJSON_AddNumberToObject(o, "api_version", 3)
        && cJSON_AddNumberToObject(o, "uptime_ms", now_ms);
    cJSON *arr = o ? cJSON_AddArrayToObject(o, "entries") : NULL;
    ok = ok && arr;
    for (size_t k = 0; ok && k < n; k++) {
        size_t i = n - 1 - k;   // newest first in, oldest first out
        cJSON *x = cJSON_CreateObject();
        if (!x || !cJSON_AddItemToArray(arr, x)) {
            cJSON_Delete(x);
            ok = false;
            break;
        }
        char ts[32], action[16];
        // The wall time of the entry: now minus its age. The age is uptime, so
        // a clock step after the entry moves its time too.
        bool has_ts = wall_now_ms > 0
            && iso8601(wall_now_ms - (int64_t)(now_ms - e[i].ms), ts);
        ok = (has_ts ? cJSON_AddStringToObject(x, "@timestamp", ts)
                     : cJSON_AddNullToObject(x, "@timestamp"))
            && cJSON_AddStringToObject(x, "log.level",
                                       pb_v3_log_level_str(PB_V3_LOG_LEVEL_INFO))
            && cJSON_AddStringToObject(x, "message", e[i].text ? e[i].text : "")
            && (action_of(e[i].text ? e[i].text : "", action)
                    ? cJSON_AddStringToObject(x, "event.action", action)
                    : cJSON_AddNullToObject(x, "event.action"))
            && cJSON_AddNullToObject(x, "event.code")
            && cJSON_AddNumberToObject(x, "uptime_ms", e[i].ms);
    }
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}
