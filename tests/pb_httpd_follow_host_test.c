// Host test of pb_httpd_follow_parse(): the strict check of the follow range
// fields of POST /settings (follow_min, follow_max, follow_above).
#include "pb_httpd_follow.h"

#include <stdio.h>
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

int main(void)
{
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
