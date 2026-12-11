// SPDX-License-Identifier: MIT
// pb_auth — pure decisions for the X-DragonBreath-Auth gate (no ESP-IDF deps,
// host-testable). pb_httpd collects the inputs (header, NVS token, Wi-Fi link,
// time) and applies the result.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Maximum control-token length in characters (the NVS value and the header).
#define PB_AUTH_TOKEN_MAX 64

typedef enum {
    PB_AUTH_OK = 0,
    PB_AUTH_MISSING,         // no usable header (absent, empty or too long)
    PB_AUTH_MISMATCH,        // a token is set and the header does not equal it
    PB_AUTH_TOKEN_REQUIRED,  // the build requires a token, none is set, LAN-reachable
    PB_AUTH_LOCKED,          // too many recent mismatches: all checks fail for a time
    PB_AUTH__COUNT
} pb_auth_result_t;

// The name of a result, for the log line of a refusal.
static inline const char *pb_auth_result_str(pb_auth_result_t r)
{
    static const char *const names[PB_AUTH__COUNT] = { "ok", "missing", "mismatch", "token_required",
                                                       "locked" };
    return (unsigned)r < PB_AUTH__COUNT ? names[r] : "?";
}

typedef struct {
    bool header_present;  // a non-empty header that fits PB_AUTH_TOKEN_MAX
    bool token_set;       // a control token is stored in NVS
    bool token_match;     // the header or the bearer token equals the stored token
    bool require_token;   // CONFIG_DB_REQUIRE_CONTROL_TOKEN
    bool lan_reachable;   // the STA interface is associated (LAN clients can reach us)
    bool on_setup_ap;     // the request arrived on the setup AP interface
    bool locked_out;      // pb_auth_lockout_active() at the time of the request
    bool bearer_present;  // Authorization: Bearer TOKEN (pb_auth_bearer)
    bool session_valid;   // a db_session cookie of a live session
    bool is_read;         // a read (GET): checked only if read_auth is on
    bool read_auth;       // the setting read_auth
} pb_auth_input_t;

// Reads: open (as in v2) unless read_auth is on and a token is set. Then a
// session, or the token in the header or as a bearer token.
// Writes: a session with the header (any value: the CSRF gate). Else, in this
// order: the lockout, then a header or a bearer token, then the token. With no
// token set, the header is a presence-only CSRF gate. If require_token is set,
// that gate applies only to a request that arrived on the setup AP while the
// station is not associated.
// A valid session skips the lockout and is never a mismatch: the lockout is
// for token guesses.
pb_auth_result_t pb_auth_decide(const pb_auth_input_t *in);

// ---- sessions (RAM only: a reboot ends them) ---------------------------------------------

#define PB_AUTH_SESSIONS_MAX   4
#define PB_AUTH_SESSION_ID_LEN 16     // 128 random bits
#define PB_AUTH_SESSION_COOKIE "db_session"

typedef struct {
    uint8_t id[PB_AUTH_SESSION_ID_LEN];
    uint32_t seq;                     // 0: a free slot. Higher: newer.
} pb_auth_session_t;

typedef struct {
    pb_auth_session_t s[PB_AUTH_SESSIONS_MAX];
    uint32_t seq;
} pb_auth_sessions_t;

// Add a session. If the table is full, the oldest session ends.
void pb_auth_session_add(pb_auth_sessions_t *t, const uint8_t id[PB_AUTH_SESSION_ID_LEN]);
// True if id is a live session. The compare time does not depend on the ID.
bool pb_auth_session_find(const pb_auth_sessions_t *t, const uint8_t id[PB_AUTH_SESSION_ID_LEN]);
void pb_auth_session_remove(pb_auth_sessions_t *t, const uint8_t id[PB_AUTH_SESSION_ID_LEN]);
void pb_auth_sessions_clear(pb_auth_sessions_t *t);

// The session ID of a Cookie header: db_session=<32 lowercase or uppercase hex
// digits>. False if the cookie is missing or malformed.
bool pb_auth_cookie_session(const char *cookie_header, uint8_t id[PB_AUTH_SESSION_ID_LEN]);
// The ID as 32 lowercase hex digits and a NUL.
void pb_auth_session_hex(const uint8_t id[PB_AUTH_SESSION_ID_LEN],
                         char out[PB_AUTH_SESSION_ID_LEN * 2 + 1]);

// The token of an Authorization header "Bearer TOKEN" (the scheme is
// case-insensitive, RFC 9110 11.1). False if it is not a bearer token, or if
// TOKEN is empty, has a space or is longer than PB_AUTH_TOKEN_MAX.
bool pb_auth_bearer(const char *authorization, char *out, size_t outsz);

// The decision of a login (POST /api/v3/session). header_present: the header
// X-DragonBreath-Auth with any value, the CSRF gate. Only PB_AUTH_MISMATCH
// counts for the lockout.
pb_auth_result_t pb_auth_login_decide(bool header_present, bool token_set, bool locked_out,
                                      bool token_match);

// True if the session cookie needs the attribute Secure: the request came over
// TLS (tls), the build always sets it (always), or a TLS proxy sent the header
// X-Forwarded-Proto: https (forwarded_proto, NULL if absent). Secure only
// limits where the browser sends the cookie, so a forged header does no harm.
bool pb_auth_cookie_secure(bool tls, bool always, const char *forwarded_proto);

// True if token is 1..PB_AUTH_TOKEN_MAX characters, each printable ASCII
// without space (0x21-0x7E). Use it before a token is stored.
bool pb_auth_token_valid(const char *token);

// True if a socket's local address equals the IPv4 address ap_ip (4 bytes in
// network order, as in sin_addr). addr is the 4-byte sin_addr (is_v6 false) or
// the 16-byte sin6_addr (is_v6 true). An IPv6 address matches only in the
// IPv4-mapped form ::ffff:a.b.c.d (dual-stack httpd socket). An ap_ip of
// 0.0.0.0 never matches.
bool pb_auth_local_addr_is(bool is_v6, const uint8_t *addr, const uint8_t ap_ip[4]);

// Compare two tokens in time that does not depend on where they differ.
// The loop always runs PB_AUTH_TOKEN_MAX steps. A length above
// PB_AUTH_TOKEN_MAX never matches.
bool pb_auth_token_equal(const char *given, size_t given_len,
                         const char *token, size_t token_len);

// Failed-attempt limiter (global, RAM-only). After max_fails mismatches inside
// window_ms, every auth check fails for lockout_ms. Times are a free-running
// millisecond counter. Unsigned arithmetic handles the wrap.
typedef struct {
    uint32_t max_fails;
    uint32_t window_ms;
    uint32_t lockout_ms;
} pb_auth_lockout_cfg_t;

typedef struct {
    uint32_t window_start_ms;
    uint32_t fails;
    uint32_t lock_start_ms;
    bool locked;
} pb_auth_lockout_t;

// True while a lockout is active. Ends an expired lockout (and resets the count).
bool pb_auth_lockout_active(pb_auth_lockout_t *s, const pb_auth_lockout_cfg_t *cfg,
                            uint32_t now_ms);

// Record one mismatch. Returns true only for the failure that starts a lockout,
// so the caller can log once per lockout.
bool pb_auth_lockout_fail(pb_auth_lockout_t *s, const pb_auth_lockout_cfg_t *cfg,
                          uint32_t now_ms);
