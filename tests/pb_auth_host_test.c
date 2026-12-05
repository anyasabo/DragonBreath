// SPDX-License-Identifier: MIT
// Host unit test for the pure auth decisions (no ESP/FreeRTOS deps).
#define _POSIX_C_SOURCE 200112L   // inet_pton
#include "pb_auth.h"

#include <arpa/inet.h>
#include <netinet/in.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

static bool eq(const char *a, const char *b)
{
    return pb_auth_token_equal(a, strlen(a), b, strlen(b));
}

static void test_token_equal(void)
{
    CHECK(eq("secret", "secret"));
    CHECK(!eq("secret", "secreT"));
    CHECK(!eq("Secret", "secret"));
    CHECK(!eq("secret", "secret2"));   // prefix
    CHECK(!eq("secret2", "secret"));
    CHECK(!eq("", "secret"));
    CHECK(eq("", ""));

    // An embedded NUL past the given length must not match a shorter token.
    CHECK(!pb_auth_token_equal("ab\0", 3, "ab", 2));

    char max[PB_AUTH_TOKEN_MAX + 2];
    memset(max, 'x', sizeof max);
    max[PB_AUTH_TOKEN_MAX] = '\0';
    CHECK(pb_auth_token_equal(max, PB_AUTH_TOKEN_MAX, max, PB_AUTH_TOKEN_MAX));
    char max2[PB_AUTH_TOKEN_MAX + 1];
    memcpy(max2, max, sizeof max2);
    max2[PB_AUTH_TOKEN_MAX - 1] = 'y';   // differs only in the last byte
    CHECK(!pb_auth_token_equal(max, PB_AUTH_TOKEN_MAX, max2, PB_AUTH_TOKEN_MAX));

    // Over the maximum never matches, also against itself.
    max[PB_AUTH_TOKEN_MAX] = 'x';
    max[PB_AUTH_TOKEN_MAX + 1] = '\0';
    CHECK(!pb_auth_token_equal(max, PB_AUTH_TOKEN_MAX + 1, max, PB_AUTH_TOKEN_MAX + 1));
}

static void test_token_valid(void)
{
    CHECK(pb_auth_token_valid("a"));
    CHECK(pb_auth_token_valid("!~Az09-_.:/+="));
    CHECK(!pb_auth_token_valid(NULL));
    CHECK(!pb_auth_token_valid(""));
    CHECK(!pb_auth_token_valid("has space"));
    CHECK(!pb_auth_token_valid("tab\there"));
    CHECK(!pb_auth_token_valid("new\nline"));
    CHECK(!pb_auth_token_valid("del\x7f"));
    CHECK(!pb_auth_token_valid("caf\xc3\xa9"));   // UTF-8 is not ASCII

    char tok[PB_AUTH_TOKEN_MAX + 2];
    memset(tok, 'x', sizeof tok);
    tok[PB_AUTH_TOKEN_MAX] = '\0';
    CHECK(pb_auth_token_valid(tok));                // exactly the maximum
    tok[PB_AUTH_TOKEN_MAX] = 'x';
    tok[PB_AUTH_TOKEN_MAX + 1] = '\0';
    CHECK(!pb_auth_token_valid(tok));               // one over
}

static void test_local_addr(void)
{
    uint8_t ap[4] = {192, 168, 4, 1};

    // IPv4 socket.
    struct sockaddr_in v4 = {0};
    v4.sin_family = AF_INET;
    CHECK(inet_pton(AF_INET, "192.168.4.1", &v4.sin_addr) == 1);
    CHECK(pb_auth_local_addr_is(false, (const uint8_t *)&v4.sin_addr, ap));
    CHECK(inet_pton(AF_INET, "192.168.1.50", &v4.sin_addr) == 1);   // the STA address
    CHECK(!pb_auth_local_addr_is(false, (const uint8_t *)&v4.sin_addr, ap));

    // Dual-stack IPv6 socket, IPv4 peer: ::ffff:a.b.c.d.
    struct sockaddr_in6 v6 = {0};
    v6.sin6_family = AF_INET6;
    CHECK(inet_pton(AF_INET6, "::ffff:192.168.4.1", &v6.sin6_addr) == 1);
    CHECK(pb_auth_local_addr_is(true, v6.sin6_addr.s6_addr, ap));
    CHECK(inet_pton(AF_INET6, "::ffff:192.168.1.50", &v6.sin6_addr) == 1);
    CHECK(!pb_auth_local_addr_is(true, v6.sin6_addr.s6_addr, ap));

    // Native IPv6 never matches, also with the AP's IPv4 bytes at the end.
    CHECK(inet_pton(AF_INET6, "fe80::1", &v6.sin6_addr) == 1);
    CHECK(!pb_auth_local_addr_is(true, v6.sin6_addr.s6_addr, ap));
    CHECK(inet_pton(AF_INET6, "::192.168.4.1", &v6.sin6_addr) == 1);       // v4-compatible
    CHECK(!pb_auth_local_addr_is(true, v6.sin6_addr.s6_addr, ap));
    CHECK(inet_pton(AF_INET6, "64:ff9b::192.168.4.1", &v6.sin6_addr) == 1); // NAT64
    CHECK(!pb_auth_local_addr_is(true, v6.sin6_addr.s6_addr, ap));

    // No AP address (AP down): never matches, also against 0.0.0.0.
    uint8_t none[4] = {0, 0, 0, 0};
    v4.sin_addr.s_addr = 0;
    CHECK(!pb_auth_local_addr_is(false, (const uint8_t *)&v4.sin_addr, none));
    CHECK(!pb_auth_local_addr_is(false, NULL, ap));
}

static pb_auth_input_t base(void)
{
    pb_auth_input_t in = {
        .header_present = true,
        .token_set = false,
        .token_match = false,
        .require_token = false,
        .lan_reachable = true,
        .on_setup_ap = false,
        .locked_out = false,
    };
    return in;
}

static void test_decide_default_build(void)
{
    // Today's behavior: no token -> any header passes, a missing one fails.
    pb_auth_input_t in = base();
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.header_present = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISSING);

    // A token is set: exact match only.
    in = base();
    in.token_set = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISMATCH);
    in.token_match = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.header_present = false;
    in.token_match = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISSING);
}

static void test_decide_require_token(void)
{
    pb_auth_input_t in = base();
    in.require_token = true;

    // No token, LAN-reachable: refused with the specific reason, on any interface.
    CHECK(pb_auth_decide(&in) == PB_AUTH_TOKEN_REQUIRED);
    in.on_setup_ap = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_TOKEN_REQUIRED);
    // Station not associated, but the request did not arrive on the setup AP.
    in.lan_reachable = false;
    in.on_setup_ap = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_TOKEN_REQUIRED);
    // Setup AP client while the station is not associated: presence gate.
    in.on_setup_ap = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.header_present = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISSING);

    // With a token, require_token changes nothing, on either interface.
    in = base();
    in.require_token = true;
    in.token_set = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISMATCH);
    in.lan_reachable = false;
    in.on_setup_ap = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISMATCH);
    in.token_match = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
}

static void test_decide_lockout_first(void)
{
    // A lockout rejects even the correct token (else it does not stop guessing).
    pb_auth_input_t in = base();
    in.token_set = true;
    in.token_match = true;
    in.locked_out = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_LOCKED);
    in = base();
    in.locked_out = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_LOCKED);
}

static const pb_auth_lockout_cfg_t CFG = { .max_fails = 3, .window_ms = 1000, .lockout_ms = 5000 };

static void test_lockout_counts_and_expires(void)
{
    pb_auth_lockout_t s = {0};
    CHECK(!pb_auth_lockout_active(&s, &CFG, 0));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 100));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 200));
    CHECK(pb_auth_lockout_fail(&s, &CFG, 300));      // third inside the window: starts
    CHECK(pb_auth_lockout_active(&s, &CFG, 300));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 400));     // already locked: no second "start"
    CHECK(pb_auth_lockout_active(&s, &CFG, 5299));   // 4999 ms after the start
    CHECK(!pb_auth_lockout_active(&s, &CFG, 5300));  // expired
    CHECK(s.fails == 0);
    // A new count starts after the lockout.
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 5400));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 5500));
    CHECK(pb_auth_lockout_fail(&s, &CFG, 5600));
}

static void test_lockout_fixed_window(void)
{
    // The window is fixed: it starts at the first failure and does not slide.
    pb_auth_lockout_t s = {0};
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 0));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 900));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 1000));    // window ended: count restarts at 1
    CHECK(!pb_auth_lockout_fail(&s, &CFG, 1500));
    CHECK(!pb_auth_lockout_active(&s, &CFG, 1600));
    CHECK(pb_auth_lockout_fail(&s, &CFG, 1999));
}

static void test_lockout_wraps(void)
{
    // The millisecond counter wraps after about 49 days.
    pb_auth_lockout_t s = {0};
    uint32_t t = 0xFFFFFF00u;
    CHECK(!pb_auth_lockout_fail(&s, &CFG, t));
    CHECK(!pb_auth_lockout_fail(&s, &CFG, t + 0x80u));
    CHECK(pb_auth_lockout_fail(&s, &CFG, t + 0x180u));   // wrapped, still inside 1000 ms
    CHECK(pb_auth_lockout_active(&s, &CFG, t + 0x180u + 4999u));
    CHECK(!pb_auth_lockout_active(&s, &CFG, t + 0x180u + 5000u));
}

// ---- C9: sessions, the bearer token and the read token ---------------------------------

static pb_auth_input_t in_token(void)
{
    return (pb_auth_input_t){ .token_set = true, .lan_reachable = true };
}

static void test_decide_reads(void)
{
    // The test of the roadmap: read_auth on, a token set, no credential.
    pb_auth_input_t in = in_token();
    in.is_read = true;
    in.read_auth = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISSING);

    // read_auth off: reads are open, as in v2.
    in.read_auth = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    // read_auth on with no token: nothing to check, reads stay open.
    in.read_auth = true;
    in.token_set = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.token_set = true;

    in.session_valid = true;           // a session (cookie)
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.session_valid = false;
    in.bearer_present = true;          // Authorization: Bearer (Prometheus)
    in.token_match = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.token_match = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISMATCH);
    in.bearer_present = false;
    in.header_present = true;          // X-DragonBreath-Auth with the token
    in.token_match = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.locked_out = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_LOCKED);
    in.session_valid = true;           // a session is not a token guess
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
}

static void test_decide_writes_with_session(void)
{
    pb_auth_input_t in = in_token();
    in.session_valid = true;
    // A session also needs the header, with any value: the CSRF gate.
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISSING);
    in.header_present = true;          // "web", not the token
    in.token_match = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);   // never a mismatch for the lockout
    in.locked_out = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);

    // A bearer token is a credential and a CSRF gate: a form cannot set it.
    in = in_token();
    in.bearer_present = true;
    in.token_match = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
    in.token_match = false;
    CHECK(pb_auth_decide(&in) == PB_AUTH_MISMATCH);

    // The setup AP of a hardened build: unchanged.
    in = (pb_auth_input_t){ .header_present = true, .require_token = true,
                            .lan_reachable = true, .is_read = false };
    CHECK(pb_auth_decide(&in) == PB_AUTH_TOKEN_REQUIRED);
    in.lan_reachable = false;
    in.on_setup_ap = true;
    CHECK(pb_auth_decide(&in) == PB_AUTH_OK);
}

static void test_sessions(void)
{
    pb_auth_sessions_t t = {0};
    uint8_t id[5][PB_AUTH_SESSION_ID_LEN];
    for (int i = 0; i < 5; i++) memset(id[i], 0x10 + i, sizeof id[i]);
    CHECK(!pb_auth_session_find(&t, id[0]));
    for (int i = 0; i < 4; i++) pb_auth_session_add(&t, id[i]);
    for (int i = 0; i < 4; i++) CHECK(pb_auth_session_find(&t, id[i]));
    // At most 4: a fifth session ends the oldest.
    pb_auth_session_add(&t, id[4]);
    CHECK(!pb_auth_session_find(&t, id[0]));
    CHECK(pb_auth_session_find(&t, id[4]));
    pb_auth_session_remove(&t, id[2]);
    CHECK(!pb_auth_session_find(&t, id[2]));
    CHECK(pb_auth_session_find(&t, id[3]));
    pb_auth_sessions_clear(&t);   // a token change
    for (int i = 0; i < 5; i++) CHECK(!pb_auth_session_find(&t, id[i]));
}

// TLS rule: the session cookie gets Secure if the request came over HTTPS,
// the device serves HTTPS, or a TLS proxy in front tells so.
// POST /api/v3/session. A login also needs X-DragonBreath-Auth: a cross-site
// form or no-cors fetch cannot send it, so it cannot trip the lockout.
static void test_login(void)
{
    CHECK(pb_auth_login_decide(false, true, false, false) == PB_AUTH_MISSING);
    CHECK(pb_auth_login_decide(false, true, false, true) == PB_AUTH_MISSING);
    CHECK(pb_auth_login_decide(true, false, false, false) == PB_AUTH_TOKEN_REQUIRED);
    CHECK(pb_auth_login_decide(true, true, true, true) == PB_AUTH_LOCKED);
    CHECK(pb_auth_login_decide(true, true, false, false) == PB_AUTH_MISMATCH);
    CHECK(pb_auth_login_decide(true, true, false, true) == PB_AUTH_OK);
}

static void test_cookie_secure(void)
{
    CHECK(!pb_auth_cookie_secure(false, false, NULL));
    CHECK(!pb_auth_cookie_secure(false, false, "http"));
    CHECK(pb_auth_cookie_secure(false, false, "https"));
    CHECK(pb_auth_cookie_secure(false, false, "HTTPS"));
    CHECK(!pb_auth_cookie_secure(false, false, "httpsx"));
    CHECK(pb_auth_cookie_secure(true, false, NULL));    // the request came over TLS
    CHECK(pb_auth_cookie_secure(false, true, NULL));    // the setting: always
}

static void test_cookie_and_bearer(void)
{
    uint8_t id[PB_AUTH_SESSION_ID_LEN];
    const char *hex = "00112233445566778899aabbccddeeff";
    char c[128];
    snprintf(c, sizeof c, "theme=dark; db_session=%s; x=1", hex);
    CHECK(pb_auth_cookie_session(c, id));
    CHECK(id[0] == 0x00 && id[1] == 0x11 && id[15] == 0xff);
    char back[PB_AUTH_SESSION_ID_LEN * 2 + 1];
    pb_auth_session_hex(id, back);
    CHECK(!strcmp(back, hex));
    snprintf(c, sizeof c, "db_session=%s", hex);
    CHECK(pb_auth_cookie_session(c, id));
    CHECK(!pb_auth_cookie_session("db_session=0011", id));                     // short
    CHECK(!pb_auth_cookie_session("db_session=00112233445566778899aabbccddeefg", id));
    CHECK(!pb_auth_cookie_session("xdb_session=00112233445566778899aabbccddeeff", id));
    CHECK(!pb_auth_cookie_session("db_session=00112233445566778899aabbccddeeff0", id));
    CHECK(!pb_auth_cookie_session("", id));
    CHECK(!pb_auth_cookie_session(NULL, id));

    char tok[PB_AUTH_TOKEN_MAX + 1];
    CHECK(pb_auth_bearer("Bearer s3cret", tok, sizeof tok) && !strcmp(tok, "s3cret"));
    CHECK(pb_auth_bearer("bearer s3cret", tok, sizeof tok));   // the scheme is case-insensitive
    CHECK(!pb_auth_bearer("Basic czNjcmV0", tok, sizeof tok));
    CHECK(!pb_auth_bearer("Bearer ", tok, sizeof tok));
    CHECK(!pb_auth_bearer("Bearer a b", tok, sizeof tok));
    CHECK(!pb_auth_bearer(NULL, tok, sizeof tok));
    char lng[PB_AUTH_TOKEN_MAX + 16] = "Bearer ";
    memset(lng + 7, 'x', PB_AUTH_TOKEN_MAX + 1);
    lng[7 + PB_AUTH_TOKEN_MAX + 1] = '\0';
    CHECK(!pb_auth_bearer(lng, tok, sizeof tok));
}

int main(void)
{
    test_decide_reads();
    test_decide_writes_with_session();
    test_sessions();
    test_cookie_and_bearer();
    test_cookie_secure();
    test_login();
    test_token_equal();
    test_token_valid();
    test_local_addr();
    test_decide_default_build();
    test_decide_require_token();
    test_decide_lockout_first();
    test_lockout_counts_and_expires();
    test_lockout_fixed_window();
    test_lockout_wraps();
    puts("pb_auth host test: OK");
    return 0;
}
