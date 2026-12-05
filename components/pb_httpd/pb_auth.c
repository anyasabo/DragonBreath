// SPDX-License-Identifier: MIT
#include "pb_auth.h"

#include <string.h>
#include <strings.h>

pb_auth_result_t pb_auth_decide(const pb_auth_input_t *in)
{
    if (in->is_read) {
        if (!in->read_auth || !in->token_set || in->session_valid) return PB_AUTH_OK;
        if (in->locked_out) return PB_AUTH_LOCKED;
        if (!in->header_present && !in->bearer_present) return PB_AUTH_MISSING;
        return in->token_match ? PB_AUTH_OK : PB_AUTH_MISMATCH;
    }
    if (in->session_valid && in->header_present) return PB_AUTH_OK;
    if (in->locked_out) return PB_AUTH_LOCKED;
    if (!in->header_present && !in->bearer_present) return PB_AUTH_MISSING;
    if (in->token_set) return in->token_match ? PB_AUTH_OK : PB_AUTH_MISMATCH;
    // No token: presence-only CSRF gate. A hardened build accepts that only for a
    // setup AP client while the LAN cannot reach the device.
    if (in->require_token && (in->lan_reachable || !in->on_setup_ap))
        return PB_AUTH_TOKEN_REQUIRED;
    return PB_AUTH_OK;
}

bool pb_auth_token_valid(const char *token)
{
    if (!token || !token[0]) return false;
    size_t n = 0;
    for (; token[n]; n++) {
        if (n >= PB_AUTH_TOKEN_MAX) return false;
        unsigned char ch = (unsigned char)token[n];
        if (ch < 0x21 || ch > 0x7E) return false;
    }
    return true;
}

bool pb_auth_local_addr_is(bool is_v6, const uint8_t *addr, const uint8_t ap_ip[4])
{
    static const uint8_t zero[4] = {0, 0, 0, 0};
    // lwIP has no IN6_IS_ADDR_V4MAPPED: check the ::ffff:0:0/96 prefix here.
    static const uint8_t v4mapped[12] = {0,0,0,0, 0,0,0,0, 0,0,0xff,0xff};
    if (!addr || !ap_ip || memcmp(ap_ip, zero, 4) == 0) return false;
    if (is_v6) {
        if (memcmp(addr, v4mapped, sizeof v4mapped) != 0) return false;
        addr += sizeof v4mapped;
    }
    return memcmp(addr, ap_ip, 4) == 0;
}

bool pb_auth_token_equal(const char *given, size_t given_len,
                         const char *token, size_t token_len)
{
    if (given_len > PB_AUTH_TOKEN_MAX || token_len > PB_AUTH_TOKEN_MAX) return false;
    // Fixed loop count. Bytes past each length compare as 0. The length
    // difference goes into the same accumulator, so "ab" never equals "ab\0".
    unsigned diff = (unsigned)(given_len ^ token_len);
    for (size_t i = 0; i < PB_AUTH_TOKEN_MAX; i++) {
        unsigned char a = i < given_len ? (unsigned char)given[i] : 0;
        unsigned char b = i < token_len ? (unsigned char)token[i] : 0;
        diff |= (unsigned)(a ^ b);
    }
    return diff == 0;
}

bool pb_auth_lockout_active(pb_auth_lockout_t *s, const pb_auth_lockout_cfg_t *cfg,
                            uint32_t now_ms)
{
    if (!s->locked) return false;
    if ((uint32_t)(now_ms - s->lock_start_ms) < cfg->lockout_ms) return true;
    s->locked = false;
    s->fails = 0;
    return false;
}

bool pb_auth_lockout_fail(pb_auth_lockout_t *s, const pb_auth_lockout_cfg_t *cfg,
                          uint32_t now_ms)
{
    if (pb_auth_lockout_active(s, cfg, now_ms)) return false;   // already locked
    if (s->fails == 0 || (uint32_t)(now_ms - s->window_start_ms) >= cfg->window_ms) {
        s->window_start_ms = now_ms;
        s->fails = 0;
    }
    s->fails++;
    if (s->fails < cfg->max_fails) return false;
    s->locked = true;
    s->lock_start_ms = now_ms;
    s->fails = 0;
    return true;
}

// ---- sessions ---------------------------------------------------------------------------

static bool id_equal(const uint8_t *a, const uint8_t *b)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < PB_AUTH_SESSION_ID_LEN; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0;
}

void pb_auth_session_add(pb_auth_sessions_t *t, const uint8_t id[PB_AUTH_SESSION_ID_LEN])
{
    size_t slot = 0;
    for (size_t i = 1; i < PB_AUTH_SESSIONS_MAX; i++)
        if (t->s[i].seq < t->s[slot].seq) slot = i;   // a free slot (0) or the oldest
    memcpy(t->s[slot].id, id, PB_AUTH_SESSION_ID_LEN);
    t->s[slot].seq = ++t->seq ? t->seq : ++t->seq;   // never 0 (free) after a wrap
}

bool pb_auth_session_find(const pb_auth_sessions_t *t, const uint8_t id[PB_AUTH_SESSION_ID_LEN])
{
    bool found = false;
    for (size_t i = 0; i < PB_AUTH_SESSIONS_MAX; i++)
        found |= t->s[i].seq != 0 && id_equal(t->s[i].id, id);
    return found;
}

void pb_auth_session_remove(pb_auth_sessions_t *t, const uint8_t id[PB_AUTH_SESSION_ID_LEN])
{
    for (size_t i = 0; i < PB_AUTH_SESSIONS_MAX; i++)
        if (t->s[i].seq != 0 && id_equal(t->s[i].id, id)) memset(&t->s[i], 0, sizeof t->s[i]);
}

void pb_auth_sessions_clear(pb_auth_sessions_t *t)
{
    memset(t, 0, sizeof *t);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool pb_auth_cookie_session(const char *h, uint8_t id[PB_AUTH_SESSION_ID_LEN])
{
    static const char name[] = PB_AUTH_SESSION_COOKIE "=";
    const size_t nlen = sizeof name - 1;
    if (!h) return false;
    // Cookie: a=1; b=2 (RFC 6265 4.2.1): pairs split by "; ".
    for (const char *p = h; *p; ) {
        while (*p == ' ' || *p == ';') p++;
        if (strncmp(p, name, nlen) == 0) {
            const char *v = p + nlen;
            for (size_t i = 0; i < PB_AUTH_SESSION_ID_LEN; i++) {
                int hi = hex_digit(v[2 * i]);
                int lo = hi < 0 ? -1 : hex_digit(v[2 * i + 1]);
                if (lo < 0) return false;
                id[i] = (uint8_t)(hi << 4 | lo);
            }
            char end = v[2 * PB_AUTH_SESSION_ID_LEN];
            return end == '\0' || end == ';' || end == ' ';
        }
        while (*p && *p != ';') p++;
    }
    return false;
}

void pb_auth_session_hex(const uint8_t id[PB_AUTH_SESSION_ID_LEN],
                         char out[PB_AUTH_SESSION_ID_LEN * 2 + 1])
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < PB_AUTH_SESSION_ID_LEN; i++) {
        out[2 * i] = digits[id[i] >> 4];
        out[2 * i + 1] = digits[id[i] & 0xf];
    }
    out[2 * PB_AUTH_SESSION_ID_LEN] = '\0';
}

bool pb_auth_bearer(const char *h, char *out, size_t outsz)
{
    static const char scheme[] = "bearer ";
    if (!h || outsz < PB_AUTH_TOKEN_MAX + 1) return false;
    for (size_t i = 0; i < sizeof scheme - 1; i++) {
        char c = h[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != scheme[i]) return false;
    }
    const char *tok = h + sizeof scheme - 1;
    size_t n = strlen(tok);
    if (n == 0 || n > PB_AUTH_TOKEN_MAX || strchr(tok, ' ')) return false;
    memcpy(out, tok, n + 1);
    return true;
}

pb_auth_result_t pb_auth_login_decide(bool header_present, bool token_set, bool locked_out,
                                      bool token_match)
{
    if (!header_present) return PB_AUTH_MISSING;   // not counted: no CSRF signal
    if (!token_set) return PB_AUTH_TOKEN_REQUIRED;
    if (locked_out) return PB_AUTH_LOCKED;
    return token_match ? PB_AUTH_OK : PB_AUTH_MISMATCH;
}

bool pb_auth_cookie_secure(bool tls, bool always, const char *forwarded_proto)
{
    return tls || always || (forwarded_proto && strcasecmp(forwarded_proto, "https") == 0);
}
