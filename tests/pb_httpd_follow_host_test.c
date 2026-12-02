// Host test of pb_httpd_follow_parse(): the strict check of the follow range
// fields of POST /settings (follow_min, follow_max, follow_above).
#include "pb_httpd_follow.h"

// From esp_http_server.h (ESP_ERR_HTTPD_BASE + 7). The parser treats each
// result other than ESP_OK and ESP_ERR_NOT_FOUND as a bad field.
#define ESP_ERR_HTTPD_RESULT_TRUNC 0xb007

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

static const pb_httpd_follow_t cur = { .given = false, .min_c = 40, .max_c = 70, .ignore_above = false };

static const char *parse(const char *mn, const char *mx, const char *ab, float heater_max,
                         pb_httpd_follow_t *out)
{
    return pb_httpd_follow_parse(mn, mx, ab, &cur, heater_max, out);
}

// A fake httpd_query_key_value() over a fixed table. A value longer than the
// buffer gives ESP_ERR_HTTPD_RESULT_TRUNC, as in ESP-IDF.
static const char *const *fake_fields;
static esp_err_t fake_query(const char *q, const char *key, char *val, size_t size)
{
    (void)q;
    for (const char *const *f = fake_fields; f && f[0]; f += 2) {
        if (strcmp(f[0], key) != 0) continue;
        size_t n = strlen(f[1]);
        if (n + 1 > size) return ESP_ERR_HTTPD_RESULT_TRUNC;
        memcpy(val, f[1], n + 1);
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

static const char *from_query(const char *const *fields, float new_max, pb_httpd_follow_t *out)
{
    fake_fields = fields;
    return pb_httpd_follow_from_query(fake_query, "q", &cur, new_max, out);
}

static void test_from_query(void)
{
    pb_httpd_follow_t f;
    static const char *const none[] = { "max", "60", NULL };
    CHECK(from_query(none, 70.0f, &f) == NULL && !f.given);

    static const char *const all[] = { "follow_min", "45", "follow_max", "60",
                                       "follow_above", "ignore", NULL };
    CHECK(from_query(all, 70.0f, &f) == NULL);
    CHECK(f.given && f.min_c == 45 && f.max_c == 60 && f.ignore_above);

    // A value too long for the buffer is a 400, never "absent".
    static const char *const long_min[] = { "follow_min", "00000045", NULL };
    CHECK(from_query(long_min, 70.0f, &f) != NULL);
    static const char *const long_max[] = { "follow_max", "0000000000000060", NULL };
    CHECK(from_query(long_max, 70.0f, &f) != NULL);
    static const char *const long_above[] = { "follow_above", "ignore-ignore", NULL };
    CHECK(from_query(long_above, 70.0f, &f) != NULL);

    // The check uses the max that the request leaves (item: max and follow in
    // one request).
    static const char *const fmax60[] = { "follow_max", "60", NULL };
    CHECK(from_query(fmax60, 50.0f, &f) != NULL);    // max=50&follow_max=60: 400
    static const char *const fmax70[] = { "follow_max", "70", NULL };
    CHECK(from_query(fmax70, 70.0f, &f) == NULL);    // max=70&follow_max=70 with max 60 before
}

// The max that a /settings request leaves: the new max clamped as
// pb_heater_set_max_target_c() does, else the current max.
static void test_new_max(void)
{
    CHECK(pb_httpd_settings_new_max(false, 0.0f, 60.0f, 30.0f, 70.0f) == 60.0f);
    CHECK(pb_httpd_settings_new_max(true, 50.0f, 60.0f, 30.0f, 70.0f) == 50.0f);
    CHECK(pb_httpd_settings_new_max(true, 99.0f, 60.0f, 30.0f, 70.0f) == 70.0f);
    CHECK(pb_httpd_settings_new_max(true, 10.0f, 60.0f, 30.0f, 70.0f) == 30.0f);
}

// The current range, fitted under a lower new max, is the base of a partial
// request: max=50&follow_min=45 with a stored range 40..70 is valid.
static void test_partial_after_lower_max(void)
{
    pb_httpd_follow_t base = cur, f;
    pb_policy_follow_fit(&base.min_c, &base.max_c, 50.0f);
    CHECK(base.max_c == 50);
    CHECK(pb_httpd_follow_parse("45", NULL, NULL, &base, 50.0f, &f) == NULL);
    CHECK(f.min_c == 45 && f.max_c == 50);
    CHECK(pb_httpd_follow_parse(NULL, NULL, "ignore", &base, 50.0f, &f) == NULL);
}

int main(void)
{
    test_from_query();
    test_new_max();
    test_partial_after_lower_max();
    pb_httpd_follow_t f;

    // No field: nothing to apply, no error.
    CHECK(parse(NULL, NULL, NULL, 70.0f, &f) == NULL);
    CHECK(!f.given);

    // All fields.
    CHECK(parse("45", "60", "ignore", 70.0f, &f) == NULL);
    CHECK(f.given && f.min_c == 45 && f.max_c == 60 && f.ignore_above);
    CHECK(parse("30", "70", "clamp", 70.0f, &f) == NULL);
    CHECK(f.min_c == 30 && f.max_c == 70 && !f.ignore_above);

    // One field: the others keep their current values.
    CHECK(parse(NULL, "65", NULL, 70.0f, &f) == NULL);
    CHECK(f.given && f.min_c == 40 && f.max_c == 65 && !f.ignore_above);
    CHECK(parse(NULL, NULL, "ignore", 70.0f, &f) == NULL);
    CHECK(f.min_c == 40 && f.max_c == 70 && f.ignore_above);

    // Not a whole number, or not a number.
    static const char *const bad[] = { "", "45.0", "45.5", "-1", "+45", " 45", "45 ", "4e1", "abc", "0x2d", "45c", "1000" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(parse(bad[i], NULL, NULL, 70.0f, &f) != NULL);
        CHECK(parse(NULL, bad[i], NULL, 70.0f, &f) != NULL);
    }
    // Out of bounds.
    CHECK(parse("29", NULL, NULL, 70.0f, &f) != NULL);
    CHECK(parse(NULL, "71", NULL, 70.0f, &f) != NULL);
    CHECK(parse(NULL, "65", NULL, 60.0f, &f) != NULL);   // above the runtime max
    // min > max, also with one field and the current other value.
    CHECK(parse("60", "50", NULL, 70.0f, &f) != NULL);
    CHECK(parse("71", NULL, NULL, 70.0f, &f) != NULL);
    CHECK(parse(NULL, "35", NULL, 70.0f, &f) != NULL);
    // Only "clamp" or "ignore".
    CHECK(parse(NULL, NULL, "CLAMP", 70.0f, &f) != NULL);
    CHECK(parse(NULL, NULL, "", 70.0f, &f) != NULL);
    CHECK(parse(NULL, NULL, "1", 70.0f, &f) != NULL);

    puts("pb_httpd_follow host test: PASS");
    return 0;
}
