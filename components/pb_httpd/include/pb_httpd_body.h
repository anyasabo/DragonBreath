// SPDX-License-Identifier: MIT
#pragma once
// Bounded read of a request body. httpd_req_recv() can return a part of the
// body, because TCP can deliver it in parts. It returns HTTPD_SOCK_ERR_TIMEOUT
// after recv_wait_timeout (3 s in db_portal_start()) with no data. The httpd task serves one request
// at a time. Thus a body read must not wait for a stalled or slow client
// without a limit.
//
// This is a copy of dc_portal_read_body() in dragon-core dc_portal_body.h, with
// the same limits and the same tests. DragonBreath pins the upstream
// dragon-core, so it keeps its own copy. pb_httpd_discard_body_bounded() and
// pb_httpd_body_finish() are only in this copy.
//
// This header has no ESP-IDF dependency, so a host test can drive it with a
// fake receive function and a fake clock. pb_httpd_read_body() in pb_httpd.c
// connects it to httpd_req_recv() and esp_timer_get_time().

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The value that the receive function returns for "no data before the socket
// timeout". It is the same as HTTPD_SOCK_ERR_TIMEOUT.
#define PB_HTTPD_BODY_RECV_TIMEOUT (-3)

typedef struct {
    // Most consecutive timeouts with no data. Data resets the count.
    int idle_timeouts_max;
    // Most time for the whole body, in microseconds. 0 = no limit.
    int64_t deadline_us;
} pb_httpd_body_limits_t;

typedef int (*pb_httpd_recv_fn)(void *ctx, char *buf, size_t len);
typedef int64_t (*pb_httpd_now_fn)(void);

// The largest request body of a product route, in bytes.
#define PB_HTTPD_BODY_MAX 1536

// Bodies are small (PB_HTTPD_BODY_MAX or less). Stop after 3 idle
// timeouts in a row, or after 10 s in total. The read checks the deadline
// before each receive, and one receive can wait for one recv_wait_timeout
// (3 s). Thus a client that sends one byte for each timeout holds the httpd
// task for about 13 s at most.
#define PB_HTTPD_BODY_LIMITS ((pb_httpd_body_limits_t){ .idle_timeouts_max = 3, .deadline_us = 10 * 1000000LL })

// Read exactly len bytes into buf. Return true if all bytes arrived. Return
// false if the client closed the socket, gave an error, sent no data for
// idle_timeouts_max timeouts in a row, or passed the deadline.
static inline bool pb_httpd_read_body_bounded(pb_httpd_recv_fn recv, pb_httpd_now_fn now, void *ctx,
                                              char *buf, size_t len, pb_httpd_body_limits_t lim)
{
    const int64_t start = now ? now() : 0;
    size_t got = 0;
    int idle = 0;
    while (got < len) {
        if (lim.deadline_us > 0 && now && now() - start > lim.deadline_us) return false;
        int r = recv(ctx, buf + got, len - got);
        if (r == PB_HTTPD_BODY_RECV_TIMEOUT) {
            if (++idle >= lim.idle_timeouts_max) return false;
            continue;
        }
        if (r <= 0) return false;
        idle = 0;
        got += (size_t)r;
    }
    return true;
}

// True if the handler did not read all of the body. httpd_req_delete() reads and
// discards the rest of the body with no time limit, and ESP-IDF does not limit
// Content-Length. Thus httpd must not get ESP_OK with a rest: see pb_httpd_body_finish().
static inline bool pb_httpd_body_unread(size_t content_len, size_t body_read)
{
    return body_read < content_len;
}

// The results of a handler, the values of ESP_OK and ESP_FAIL (pb_httpd.c checks them).
#define PB_HTTPD_RESULT_OK   0
#define PB_HTTPD_RESULT_FAIL (-1)

// Read and discard len bytes, with the same limits as pb_httpd_read_body_bounded().
static inline bool pb_httpd_discard_body_bounded(pb_httpd_recv_fn recv, pb_httpd_now_fn now, void *ctx,
                                                 size_t len, pb_httpd_body_limits_t lim)
{
    const int64_t start = now ? now() : 0;
    char scratch[128];
    int idle = 0;
    while (len > 0) {
        if (lim.deadline_us > 0 && now && now() - start > lim.deadline_us) return false;
        int r = recv(ctx, scratch, len < sizeof scratch ? len : sizeof scratch);
        if (r == PB_HTTPD_BODY_RECV_TIMEOUT) {
            if (++idle >= lim.idle_timeouts_max) return false;
            continue;
        }
        if (r <= 0) return false;
        idle = 0;
        len -= (size_t)r;
    }
    return true;
}

// The result for httpd after a handler sent its answer. If the handler left body bytes
// unread, httpd must not discard them itself (see pb_httpd_body_unread()). But if the
// handler only returns ESP_FAIL, httpd closes a socket that has unread bytes, and lwIP
// then sends a TCP reset in place of a FIN. The browser drops the answer that it did not
// read yet: a refused command (403 auth_failed) shows "the heater did not answer", not the
// sign-in. Seen on the heater on 2026-12-11: "uri handler execution failed" and 0 bytes in
// the browser. Thus if the body is at most drain_max (the largest body of a route), read
// its rest with the limits of a body read, then keep the result of the handler. A larger
// body, a slow client or a closed socket gives FAIL, and httpd closes at once.
// The deadline is for the whole request: elapsed_us is the time since the start of the
// request, and the drain gets only the rest of lim.deadline_us. Thus a request holds the
// httpd task as long as one body read at most (the deadline and one receive timeout).
static inline int pb_httpd_body_finish(int result, size_t content_len, size_t body_read, size_t drain_max,
                                       int64_t elapsed_us, pb_httpd_recv_fn recv, pb_httpd_now_fn now,
                                       void *ctx, pb_httpd_body_limits_t lim)
{
    if (!pb_httpd_body_unread(content_len, body_read)) return result;
    if (content_len > drain_max) return PB_HTTPD_RESULT_FAIL;
    if (lim.deadline_us > 0) {
        if (elapsed_us >= lim.deadline_us) return PB_HTTPD_RESULT_FAIL;
        lim.deadline_us -= elapsed_us;
    }
    if (!pb_httpd_discard_body_bounded(recv, now, ctx, content_len - body_read, lim)) return PB_HTTPD_RESULT_FAIL;
    return result;
}
