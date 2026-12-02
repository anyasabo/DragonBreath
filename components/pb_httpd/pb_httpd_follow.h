// SPDX-License-Identifier: MIT
#pragma once
// Strict check of the follow range fields of POST /settings: follow_min,
// follow_max (whole °C) and follow_above ("clamp" or "ignore"). Pure: the host
// test tests/pb_httpd_follow_host_test.c uses it. It applies nothing.

#include "esp_err.h"
#include "pb_policy.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    bool given;          // at least one follow field was in the request
    uint8_t min_c;
    uint8_t max_c;
    bool ignore_above;
} pb_httpd_follow_t;

// 1 to 3 decimal digits and nothing else: no sign, no space, no fraction.
static inline bool pb_httpd_follow_degrees(const char *s, uint8_t *out)
{
    size_t n = s ? strlen(s) : 0;
    if (n == 0 || n > 3) return false;
    unsigned v = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10U + (unsigned)(s[i] - '0');
    }
    if (v > UINT8_MAX) return false;
    *out = (uint8_t)v;
    return true;
}

// Each argument is the value of its field, or NULL if the field is absent. An
// absent field keeps its value from `cur`. Returns NULL if the result is valid
// (pb_policy_follow_range_valid() with heater_max_c), else the message for HTTP 400.
static inline const char *pb_httpd_follow_parse(
    const char *min_s, const char *max_s, const char *above_s,
    const pb_httpd_follow_t *cur, float heater_max_c, pb_httpd_follow_t *out)
{
    *out = *cur;
    out->given = min_s || max_s || above_s;
    if (min_s && !pb_httpd_follow_degrees(min_s, &out->min_c)) return "bad follow_min";
    if (max_s && !pb_httpd_follow_degrees(max_s, &out->max_c)) return "bad follow_max";
    if (above_s) {
        if (strcmp(above_s, "clamp") == 0) out->ignore_above = false;
        else if (strcmp(above_s, "ignore") == 0) out->ignore_above = true;
        else return "bad follow_above (clamp or ignore)";
    }
    if (out->given && !pb_policy_follow_range_valid(out->min_c, out->max_c, heater_max_c))
        return "follow range must be 30 <= follow_min <= follow_max <= max";
    return NULL;
}

// The max that a /settings request leaves: the requested max, clamped to lo..hi
// as pb_heater_set_max_target_c() does, else the current max.
static inline float pb_httpd_settings_new_max(bool has_max, float max_c, float current_c,
                                              float lo_c, float hi_c)
{
    if (!has_max) return current_c;
    return max_c < lo_c ? lo_c : (max_c > hi_c ? hi_c : max_c);
}

// httpd_query_key_value() in the firmware; a fake in the host test.
typedef esp_err_t (*pb_httpd_query_fn)(const char *q, const char *key, char *val, size_t size);

// Read the three follow fields of query q and check them (pb_httpd_follow_parse).
// A field that does not fit its buffer is a bad field, never an absent one.
static inline const char *pb_httpd_follow_from_query(
    pb_httpd_query_fn query, const char *q, const pb_httpd_follow_t *cur,
    float new_max_c, pb_httpd_follow_t *out)
{
    static const char *const keys[3] = { "follow_min", "follow_max", "follow_above" };
    static const char *const bad[3] = { "bad follow_min", "bad follow_max",
                                        "bad follow_above (clamp or ignore)" };
    char val[3][8];
    const char *arg[3] = { NULL, NULL, NULL };
    for (int i = 0; i < 3; i++) {
        esp_err_t r = query(q, keys[i], val[i], sizeof val[i]);
        if (r == ESP_OK) arg[i] = val[i];
        else if (r != ESP_ERR_NOT_FOUND) { *out = *cur; return bad[i]; }
    }
    return pb_httpd_follow_parse(arg[0], arg[1], arg[2], cur, new_max_c, out);
}
