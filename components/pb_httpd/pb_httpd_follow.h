// SPDX-License-Identifier: MIT
#pragma once
// Strict check of the follow range fields of POST /settings: follow_min,
// follow_max (whole °C) and follow_above ("clamp" or "ignore"). Pure: the host
// test tests/pb_httpd_follow_host_test.c uses it. It applies nothing.

#include "pb_policy.h"
#include <stdbool.h>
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
