// SPDX-License-Identifier: MIT
// pb_metrics_fmt — Prometheus text format 0.0.4 writer and the other pure
// parts of GET /metrics. See pb_metrics_fmt.h.
#include "pb_metrics_fmt.h"

#include <math.h>
#include <string.h>

// Keep these tables in the order of the firmware enums named in the comments.
// The mode, action and reason labels come from api/openapi.yaml (pb_api_v3_codes.h).
static const char *const k_ntc_status[] = { // pb_ntc_status_t
    "ok", "short", "open", "uninit",
};
// The cause labels are the FaultCode codes of api/openapi.yaml: the v3 state
// (safety.code) and the metric use one table. pb_httpd_metrics.c checks that
// pb_fault_reason_t has the same order.
_Static_assert(PB_V3_FAULT_CODE__COUNT == PB_METRICS_FAULT_CAUSES, "fault code table size");
_Static_assert(PB_V3_FAULT_CODE_NONE == PB_METRICS_CAUSE_NONE &&
               PB_V3_FAULT_CODE_PTC_OVERTEMP == PB_METRICS_CAUSE_PTC_OVERTEMP &&
               PB_V3_FAULT_CODE_CHAMBER_OVERTEMP == PB_METRICS_CAUSE_CHAMBER_OVERTEMP &&
               PB_V3_FAULT_CODE_CHAMBER_SENSOR == PB_METRICS_CAUSE_CHAMBER_SENSOR &&
               PB_V3_FAULT_CODE_PTC_SENSOR == PB_METRICS_CAUSE_PTC_SENSOR &&
               PB_V3_FAULT_CODE_LINK_LOST == PB_METRICS_CAUSE_LINK_LOST &&
               PB_V3_FAULT_CODE_PANIC_OFF == PB_METRICS_CAUSE_PANIC_OFF &&
               PB_V3_FAULT_CODE_INHIBITED == PB_METRICS_CAUSE_INHIBITED &&
               PB_V3_FAULT_CODE_EMERGENCY == PB_METRICS_CAUSE_EMERGENCY &&
               PB_V3_FAULT_CODE_NVS_UNREADABLE == PB_METRICS_CAUSE_NVS_UNREADABLE &&
               PB_V3_FAULT_CODE_HEATER_NO_RISE == PB_METRICS_CAUSE_HEATER_NO_RISE &&
               PB_V3_FAULT_CODE_SENSOR_ROLES == PB_METRICS_CAUSE_SENSOR_ROLES,
               "fault code table order");
static const char *k_cause(unsigned i) { return pb_v3_fault_code_str((pb_v3_fault_code_t)i); }
// The reason labels are the ResetReason codes of api/openapi.yaml (also
// the v3 state). pb_api_v3.c checks the esp_reset_reason_t order.
_Static_assert(PB_V3_RESET_REASON__COUNT == PB_METRICS_RESET_REASONS, "reset reason table size");

static const char *const k_prusa_states[PB_METRICS_PRUSA_STATES] = {  // dc_prusa_state_t
    "disabled", "connecting", "online", "auth_failed", "offline",
};
// dc_prusa_fail_kind_t order, the codes of dc_prusa_fail_kind_str().
static const char *const k_prusa_fail[PB_METRICS_PRUSA_FAIL_KINDS] = {
    "connect", "response", "http_status", "auth", "body",
};
static const char *const k_tick_parts[PB_METRICS_TICK_PARTS] = {
    [PB_METRICS_PART_SOURCE]  = "source",
    [PB_METRICS_PART_SENSORS] = "sensors",
    [PB_METRICS_PART_POLICY]  = "policy",
    [PB_METRICS_PART_HEATER]  = "heater",
    [PB_METRICS_PART_OTHER]   = "other",
};
static const uint32_t k_tick_bounds_us[PB_METRICS_TICK_BUCKETS] = PB_METRICS_TICK_BUCKET_BOUNDS_US;
// The bounds in seconds, as the "le" label. The host test checks the match.
static const char *const k_tick_le[PB_METRICS_TICK_BUCKETS] = {
    "0.0005", "0.001", "0.002", "0.005", "0.01", "0.02", "0.05", "0.1",
};

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

const char *pb_metrics_reset_reason_str(unsigned reason)
{
    return reason < PB_V3_RESET_REASON__COUNT
        ? pb_v3_reset_reason_str((pb_v3_reset_reason_t)reason) : "unknown";
}

// ---- pure helpers ----------------------------------------------------------

static const uint32_t k_http_bound_us[PB_METRICS_HTTP_BUCKETS] = PB_METRICS_HTTP_BUCKET_BOUNDS_US;
static const char *const k_http_le[PB_METRICS_HTTP_BUCKETS] = {
    "0.005", "0.025", "0.1", "0.5", "2.5", "10"
};

void pb_metrics_http_init(pb_metrics_http_t *t) { memset(t, 0, sizeof *t); }

bool pb_metrics_http_record(pb_metrics_http_t *t, const char *route, const char *method,
                            uint16_t status, uint64_t duration_us)
{
    if (!route) route = "unknown";
    if (!method) method = "unknown";
    pb_metrics_http_row_t *row = NULL;
    for (unsigned i = 0; i < t->n && !row; i++) {
        pb_metrics_http_row_t *r = &t->rows[i];
        if (r->status == status && strcmp(r->route, route) == 0 && strcmp(r->method, method) == 0) row = r;
    }
    if (!row) {
        if (t->n >= PB_METRICS_HTTP_ROWS) {
            t->dropped++;
            return false;
        }
        row = &t->rows[t->n++];
        *row = (pb_metrics_http_row_t){ .route = route, .method = method, .status = status };
    }
    for (unsigned i = 0; i < PB_METRICS_HTTP_BUCKETS; i++) {
        if (duration_us <= k_http_bound_us[i]) {
            row->bucket[i]++;
            break;
        }
    }
    row->count++;
    row->sum_us += duration_us;
    return true;
}

uint16_t pb_metrics_http_status_line(const char *buf, size_t len)
{
    static const char prefix[] = "HTTP/1.1 ";
    const size_t p = sizeof prefix - 1;
    if (!buf || len < p + 3 || memcmp(buf, prefix, p) != 0) return 0;
    uint16_t code = 0;
    for (size_t i = p; i < p + 3; i++) {
        if (buf[i] < '0' || buf[i] > '9') return 0;
        code = (uint16_t)(code * 10 + (uint16_t)(buf[i] - '0'));
    }
    return code >= 100 && code <= 599 ? code : 0;
}

uint16_t pb_metrics_http_capture(uint16_t current, int request_fd, int send_fd, const char *buf,
                                 size_t len, int sent)
{
    if (current != 0 || send_fd != request_fd || sent <= 0) return current;
    return pb_metrics_http_status_line(buf, len);
}

void pb_metrics_commands_init(pb_metrics_commands_t *t) { memset(t, 0, sizeof *t); }

bool pb_metrics_commands_record(pb_metrics_commands_t *t, const char *command, const char *result)
{
    if (!command) command = "unknown";
    if (!result) result = "unknown";
    for (unsigned i = 0; i < t->n; i++) {
        pb_metrics_command_row_t *r = &t->rows[i];
        if (strcmp(r->command, command) == 0 && strcmp(r->result, result) == 0) {
            r->count++;
            return true;
        }
    }
    if (t->n >= PB_METRICS_COMMAND_ROWS) {
        t->dropped++;
        return false;
    }
    t->rows[t->n++] = (pb_metrics_command_row_t){ .command = command, .result = result, .count = 1 };
    return true;
}

bool pb_metrics_add_task(pb_metrics_snapshot_t *s, const char *name,
                         uint32_t stack_free_bytes, uint64_t cpu_us)
{
    if (!s || !name) return false;
    char key[PB_METRICS_TASK_NAME_LEN + 1];
    strncpy(key, name, PB_METRICS_TASK_NAME_LEN);
    key[PB_METRICS_TASK_NAME_LEN] = '\0';
    unsigned n = s->n_tasks < PB_METRICS_MAX_TASKS ? s->n_tasks : PB_METRICS_MAX_TASKS;
    for (unsigned i = 0; i < n; i++) {
        pb_metrics_task_t *t = &s->tasks[i];
        if (strcmp(t->name, key) != 0) continue;
        if (t->instances < UINT16_MAX) t->instances++;
        if (stack_free_bytes < t->stack_free_min_bytes) t->stack_free_min_bytes = stack_free_bytes;
        t->cpu_us += cpu_us;
        return true;
    }
    if (n >= PB_METRICS_MAX_TASKS) return false;
    pb_metrics_task_t *t = &s->tasks[n];
    memcpy(t->name, key, sizeof t->name);
    t->instances = 1;
    t->stack_free_min_bytes = stack_free_bytes;
    t->cpu_us = cpu_us;
    s->n_tasks = (uint16_t)(n + 1);
    return true;
}

int32_t pb_metrics_tenths(float c)
{
    if (!isfinite(c) || c > 100000.0f || c < -100000.0f) return PB_METRICS_TEMP_UNKNOWN;
    float t = c * 10.0f;
    return (int32_t)(t >= 0.0f ? t + 0.5f : t - 0.5f);
}

static uint32_t clamp_u32(int64_t v)
{
    if (v < 0) return 0;
    return v > (int64_t)UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}

void pb_metrics_tick_update(pb_metrics_tick_state_t *st, int64_t start_us,
                            int64_t end_us, int64_t scheduled_us)
{
    uint32_t duration = clamp_u32(end_us - start_us);
    st->ticks++;
    if (scheduled_us != 0 && start_us - scheduled_us > PB_METRICS_TICK_LATE_US) st->late++;
    st->last_us = duration;
    if (duration > st->max_us) st->max_us = duration;
    if (st->prev_start_us != 0) {
        uint32_t interval = clamp_u32(start_us - st->prev_start_us);
        if (interval > st->interval_max_us) st->interval_max_us = interval;
    }
    st->prev_start_us = start_us;
    st->sum_us += duration;
    for (unsigned i = 0; i < PB_METRICS_TICK_BUCKETS; i++) {
        if (duration <= k_tick_bounds_us[i]) {
            st->bucket[i]++;
            break;
        }
    }
}

void pb_metrics_tick_add_parts(pb_metrics_tick_state_t *st,
                               const uint32_t part_us[PB_METRICS_TICK_PARTS])
{
    if (!st || !part_us) return;
    for (unsigned i = 0; i < PB_METRICS_TICK_PARTS; i++) st->part_us[i] += part_us[i];
    st->parts_valid = true;
}

static uint32_t sub_sat(uint32_t a, uint32_t b)
{
    return a > b ? a - b : 0;
}

void pb_metrics_tick_split(uint32_t tick_us, uint32_t source_us, uint32_t policy_tick_us,
                           uint32_t heater_tick_us, uint32_t sensors_us,
                           uint32_t part_us[PB_METRICS_TICK_PARTS])
{
    if (!part_us) return;
    if (heater_tick_us > policy_tick_us) heater_tick_us = policy_tick_us;
    if (sensors_us > heater_tick_us) sensors_us = heater_tick_us;
    part_us[PB_METRICS_PART_SOURCE] = source_us;
    part_us[PB_METRICS_PART_SENSORS] = sensors_us;
    part_us[PB_METRICS_PART_POLICY] = policy_tick_us - heater_tick_us;
    part_us[PB_METRICS_PART_HEATER] = heater_tick_us - sensors_us;
    part_us[PB_METRICS_PART_OTHER] = sub_sat(tick_us, source_us + policy_tick_us);
}

// ---- streaming writer --------------------------------------------------------

typedef struct {
    char *buf;
    size_t cap;
    size_t len;          // bytes in buf, not yet given to the sink
    long total;          // bytes given to the sink
    pb_metrics_sink_fn sink;
    void *ctx;
    bool failed;
    bool labels_open;
} writer_t;

static void flush(writer_t *w)
{
    if (w->failed || w->len == 0) return;
    if (!w->sink(w->ctx, w->buf, w->len)) w->failed = true;
    else w->total += (long)w->len;
    w->len = 0;
}

static void put(writer_t *w, const char *s, size_t n)
{
    while (n && !w->failed) {
        if (w->len == w->cap) flush(w);
        if (w->failed) return;
        size_t room = w->cap - w->len;
        size_t k = n < room ? n : room;
        memcpy(w->buf + w->len, s, k);
        w->len += k;
        s += k;
        n -= k;
    }
}

static void put_str(writer_t *w, const char *s)
{
    put(w, s, strlen(s));
}

static void put_u64(writer_t *w, uint64_t v)
{
    char tmp[20];
    size_t i = sizeof tmp;
    do {
        tmp[--i] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v);
    put(w, tmp + i, sizeof tmp - i);
}

static void put_i64(writer_t *w, int64_t v)
{
    if (v < 0) {
        put(w, "-", 1);
        put_u64(w, (uint64_t)0 - (uint64_t)v);
    } else {
        put_u64(w, (uint64_t)v);
    }
}

// Write v / 10^decimals with exactly `decimals` digits after the point.
static void put_fixed(writer_t *w, uint64_t v, unsigned decimals)
{
    // The callers pass 1, 3 or 6. frac holds at most 8 digits: clamp, never overflow.
    if (decimals > 8) decimals = 8;
    uint64_t scale = 1;
    for (unsigned i = 0; i < decimals; i++) scale *= 10u;
    put_u64(w, v / scale);
    put(w, ".", 1);
    char frac[8] = {0};
    uint64_t f = v % scale;
    for (unsigned i = decimals; i > 0; i--) {
        frac[i - 1] = (char)('0' + (f % 10u));
        f /= 10u;
    }
    put(w, frac, decimals);
}

// Tenths of a degree as "%d.%d": -5 -> "-0.5", 362 -> "36.2".
static void put_tenths(writer_t *w, int32_t v)
{
    uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)(int64_t)v : (uint64_t)v;
    if (v < 0) put(w, "-", 1);
    put_fixed(w, mag, 1);
}

// "0x" and 8 hex digits.
static void hex32(char out[11], uint32_t v)
{
    static const char hex[] = "0123456789abcdef";
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 8; i++) out[2 + i] = hex[(v >> (28 - 4 * i)) & 0xF];
    out[10] = '\0';
}

// Label value escaping of the text format: backslash, double quote, newline.
static void put_escaped(writer_t *w, const char *s)
{
    if (!s) return;
    const char *run = s;
    for (; *s; s++) {
        const char *esc = NULL;
        if (*s == '\\') esc = "\\\\";
        else if (*s == '"') esc = "\\\"";
        else if (*s == '\n') esc = "\\n";
        if (!esc) continue;
        put(w, run, (size_t)(s - run));
        put(w, esc, 2);
        run = s + 1;
    }
    put(w, run, (size_t)(s - run));
}

static void family(writer_t *w, const char *name, const char *type, const char *help)
{
    put_str(w, "# HELP ");
    put_str(w, name);
    put(w, " ", 1);
    put_str(w, help);
    put_str(w, "\n# TYPE ");
    put_str(w, name);
    put(w, " ", 1);
    put_str(w, type);
    put(w, "\n", 1);
}

static void sample(writer_t *w, const char *name)
{
    put_str(w, name);
    w->labels_open = false;
}

static void label(writer_t *w, const char *key, const char *value)
{
    put(w, w->labels_open ? "," : "{", 1);
    w->labels_open = true;
    put_str(w, key);
    put(w, "=\"", 2);
    put_escaped(w, value);
    put(w, "\"", 1);
}

static void value_begin(writer_t *w)
{
    if (w->labels_open) put(w, "}", 1);
    w->labels_open = false;
    put(w, " ", 1);
}

static void end_u64(writer_t *w, uint64_t v)
{
    value_begin(w);
    put_u64(w, v);
    put(w, "\n", 1);
}

static void end_i64(writer_t *w, int64_t v)
{
    value_begin(w);
    put_i64(w, v);
    put(w, "\n", 1);
}

static void end_tenths(writer_t *w, int32_t v)
{
    value_begin(w);
    put_tenths(w, v);
    put(w, "\n", 1);
}

static void end_fixed(writer_t *w, uint64_t v, unsigned decimals)
{
    value_begin(w);
    put_fixed(w, v, decimals);
    put(w, "\n", 1);
}

// One family with one unlabeled integer sample.
static void gauge_u64(writer_t *w, const char *name, const char *help, uint64_t v)
{
    family(w, name, "gauge", help);
    sample(w, name);
    end_u64(w, v);
}

static void counter_u64(writer_t *w, const char *name, const char *help, uint64_t v)
{
    family(w, name, "counter", help);
    sample(w, name);
    end_u64(w, v);
}

// A sample of http_server_request_duration_seconds with the labels of its row. A request
// with no response has error_type in place of the status code, as in OpenTelemetry.
static void http_sample(writer_t *w, const char *name, const pb_metrics_http_row_t *row)
{
    sample(w, name);
    label(w, "http_route", row->route);
    label(w, "http_request_method", row->method);
    if (row->status) {
        // pb_metrics_http_status_line() gives 100-599 or 0, so 3 digits.
        const char code[4] = { (char)('0' + row->status / 100 % 10), (char)('0' + row->status / 10 % 10),
                               (char)('0' + row->status % 10), '\0' };
        label(w, "http_response_status_code", code);
    } else {
        label(w, "error_type", "no_response");
    }
}

// One family with one unlabeled sample: microseconds written as seconds.
static void gauge_us(writer_t *w, const char *name, const char *help, uint64_t us)
{
    family(w, name, "gauge", help);
    sample(w, name);
    end_fixed(w, us, 6);
}

static void sensor_temp(writer_t *w, const char *sensor, int32_t dc)
{
    if (dc == PB_METRICS_TEMP_UNKNOWN) return;   // no sample for an invalid reading
    sample(w, "dragonbreath_temperature_celsius");
    label(w, "sensor", sensor);
    end_tenths(w, dc);
}

static void sensor_status(writer_t *w, const char *sensor, uint8_t status)
{
    for (unsigned i = 0; i < COUNT_OF(k_ntc_status); i++) {
        sample(w, "dragonbreath_sensor_status");
        label(w, "sensor", sensor);
        label(w, "status", k_ntc_status[i]);
        end_u64(w, status == i);
    }
}

static void tenths_gauge(writer_t *w, const char *name, const char *help, int32_t dc)
{
    family(w, name, "gauge", help);
    if (dc == PB_METRICS_TEMP_UNKNOWN) return;
    sample(w, name);
    end_tenths(w, dc);
}

long pb_metrics_format(const pb_metrics_snapshot_t *s, char *buf, size_t cap,
                       pb_metrics_sink_fn sink, void *ctx)
{
    if (!s || !buf || cap == 0 || !sink) return -1;
    writer_t w = { .buf = buf, .cap = cap, .sink = sink, .ctx = ctx };

    family(&w, "dragonbreath_temperature_celsius", "gauge",
           "Smoothed sensor temperature. No sample if the sensor status is not ok.");
    sensor_temp(&w, "chamber", s->chamber_dc);
    sensor_temp(&w, "ptc", s->ptc_dc);

    family(&w, "dragonbreath_sensor_status", "gauge",
           "Thermistor status. 1 for the current status, 0 for the others.");
    sensor_status(&w, "chamber", s->chamber_status);
    sensor_status(&w, "ptc", s->ptc_status);

    gauge_u64(&w, "dragonbreath_heater_demand", "1 if a target is armed and no fault is latched.",
              s->heater_demand);
    gauge_u64(&w, "dragonbreath_heater_relay_on", "1 if the SSR output is on.", s->relay_on);
    gauge_u64(&w, "dragonbreath_fan_percent", "Effective blower level in percent.", s->fan_percent);

    family(&w, "dragonbreath_mode", "gauge", "Control mode. 1 for the current mode, 0 for the others.");
    for (unsigned i = 0; i < PB_V3_MODE__COUNT; i++) {
        sample(&w, "dragonbreath_mode");
        label(&w, "mode", pb_v3_mode_str((pb_v3_mode_t)i));
        end_u64(&w, s->mode == i);
    }
    family(&w, "dragonbreath_action", "gauge",
           "What the heater does now. 1 for the current action, 0 for the others.");
    for (unsigned i = 0; i < PB_V3_ACTION__COUNT; i++) {
        sample(&w, "dragonbreath_action");
        label(&w, "action", pb_v3_action_str((pb_v3_action_t)i));
        end_u64(&w, s->action == i);
    }
    family(&w, "dragonbreath_heat_reason", "gauge",
           "Why the heater does not heat. 1 for the current reason, 0 for the others. "
           "All 0 while it heats.");
    for (unsigned i = 0; i < PB_V3_HEAT_REASON__COUNT; i++) {
        sample(&w, "dragonbreath_heat_reason");
        label(&w, "reason", pb_v3_heat_reason_str((pb_v3_heat_reason_t)i));
        end_u64(&w, s->heat_reason == i);
    }

    tenths_gauge(&w, "dragonbreath_target_celsius", "Effective heater target. 0 when off.",
                 s->target_dc);
    tenths_gauge(&w, "dragonbreath_zone_target_celsius",
                 "Filament-zone target from the control source. No sample if no zone is known.",
                 s->zone_target_dc);
    family(&w, "dragonbreath_regulation_temperature_celsius", "gauge",
           "The temperature that the controller regulates on, by source: chamber_sensor "
           "(the heater) or printer. No sample if it is unknown.");
    if (s->regulation_dc != PB_METRICS_TEMP_UNKNOWN) {
        sample(&w, "dragonbreath_regulation_temperature_celsius");
        label(&w, "source", pb_v3_regulation_source_str(
            s->regulation_source < PB_V3_REGULATION_SOURCE__COUNT
                ? (pb_v3_regulation_source_t)s->regulation_source
                : PB_V3_REGULATION_SOURCE_CHAMBER_SENSOR));
        end_tenths(&w, s->regulation_dc);
    }

    gauge_u64(&w, "dragonbreath_fault_latched", "1 if a safety fault or an inhibit is latched.",
              s->fault_latched);
    family(&w, "dragonbreath_fault", "gauge",
           "Cause of the latched fault. 1 for the current cause (none if no latch), 0 for the others.");
    for (unsigned i = 0; i < PB_METRICS_FAULT_CAUSES; i++) {
        sample(&w, "dragonbreath_fault");
        label(&w, "cause", k_cause(i));
        end_u64(&w, s->fault_code == i);
    }
    gauge_u64(&w, "dragonbreath_heater_inhibited", "1 if heat is inhibited until reboot.",
              s->inhibited);
    gauge_u64(&w, "dragonbreath_source_connected", "1 if the control source link is up.",
              s->source_connected);

    family(&w, "dragonbreath_safety_trips_total", "counter",
           "Safety trips since boot, by cause. Panic-offs are in dragonbreath_panic_offs_total.");
    for (unsigned i = 1; i < PB_METRICS_FAULT_CAUSES; i++) {
        if (i == PB_METRICS_CAUSE_PANIC_OFF || i == PB_METRICS_CAUSE_NVS_UNREADABLE) continue;
        sample(&w, "dragonbreath_safety_trips_total");
        label(&w, "cause", k_cause(i));
        end_u64(&w, s->trips[i]);
    }
    counter_u64(&w, "dragonbreath_panic_offs_total", "Front-panel panic-off requests since boot.",
                s->panic_offs);
    family(&w, "dragonbreath_relay_on_seconds_total", "counter", "Time with the SSR output on since boot.");
    sample(&w, "dragonbreath_relay_on_seconds_total");
    end_fixed(&w, s->relay_on_ms, 3);

    counter_u64(&w, "dragonbreath_control_ticks_total", "Control loop iterations since boot.", s->ticks);
    counter_u64(&w, "dragonbreath_control_ticks_late_total",
                "Periodic control ticks that started more than 250 ms after the scheduled time.",
                s->ticks_late);
    gauge_us(&w, "dragonbreath_control_tick_duration_seconds",
             "Duration of the last control tick.", s->tick_last_us);
    gauge_us(&w, "dragonbreath_control_tick_duration_max_seconds",
             "Longest control tick since boot.", s->tick_max_us);
    gauge_us(&w, "dragonbreath_control_tick_interval_max_seconds",
             "Longest time between the starts of two control ticks since boot.",
             s->tick_interval_max_us);

    family(&w, "dragonbreath_control_tick_seconds", "histogram",
           "Duration of each control tick since boot.");
    {
        uint64_t cum = 0;
        for (unsigned i = 0; i < PB_METRICS_TICK_BUCKETS; i++) {
            cum += s->tick_bucket[i];
            sample(&w, "dragonbreath_control_tick_seconds_bucket");
            label(&w, "le", k_tick_le[i]);
            end_u64(&w, cum);
        }
        sample(&w, "dragonbreath_control_tick_seconds_bucket");
        label(&w, "le", "+Inf");
        end_u64(&w, s->ticks);
        sample(&w, "dragonbreath_control_tick_seconds_sum");
        end_fixed(&w, s->tick_sum_us, 6);
        sample(&w, "dragonbreath_control_tick_seconds_count");
        end_u64(&w, s->ticks);
    }
    family(&w, "dragonbreath_control_tick_part_seconds_total", "counter",
           "Time in each part of the control tick since boot.");
    if (s->tick_parts_valid) {
        for (unsigned i = 0; i < PB_METRICS_TICK_PARTS; i++) {
            sample(&w, "dragonbreath_control_tick_part_seconds_total");
            label(&w, "part", k_tick_parts[i]);
            end_fixed(&w, s->tick_part_us[i], 6);
        }
    }

    gauge_u64(&w, "dragonbreath_heap_free_bytes", "Free heap.", s->heap_free);
    gauge_u64(&w, "dragonbreath_heap_minimum_free_bytes", "Lowest free heap since boot.",
              s->heap_min_free);
    gauge_u64(&w, "dragonbreath_heap_largest_free_block_bytes", "Largest free heap block.",
              s->heap_largest_block);

    counter_u64(&w, "dragonbreath_heap_alloc_failures_total", "Heap allocations that failed since boot.",
                s->alloc_failures);
    gauge_u64(&w, "dragonbreath_heap_alloc_failure_last_bytes",
              "Size of the last allocation that failed. 0 if none.", s->alloc_failure_last_bytes);

    unsigned n = s->n_tasks < PB_METRICS_MAX_TASKS ? s->n_tasks : PB_METRICS_MAX_TASKS;
    if (s->task_stack_valid || s->task_cpu_valid) {
        gauge_u64(&w, "dragonbreath_tasks", "Number of FreeRTOS tasks.", s->task_count);
        family(&w, "dragonbreath_task_instances", "gauge", "Number of tasks with this name.");
        for (unsigned i = 0; i < n; i++) {
            sample(&w, "dragonbreath_task_instances");
            label(&w, "task", s->tasks[i].name);
            end_u64(&w, s->tasks[i].instances);
        }
    }
    if (s->task_stack_valid) {
        family(&w, "dragonbreath_task_stack_free_minimum_bytes", "gauge",
               "Stack high-water mark: the least free stack since start (minimum over tasks with this name).");
        for (unsigned i = 0; i < n; i++) {
            sample(&w, "dragonbreath_task_stack_free_minimum_bytes");
            label(&w, "task", s->tasks[i].name);
            end_u64(&w, s->tasks[i].stack_free_min_bytes);
        }
    }
    if (s->task_cpu_valid) {
        family(&w, "dragonbreath_task_cpu_seconds_total", "counter",
               "CPU time of the tasks with this name. rate() gives the CPU share.");
        for (unsigned i = 0; i < n; i++) {
            sample(&w, "dragonbreath_task_cpu_seconds_total");
            label(&w, "task", s->tasks[i].name);
            end_fixed(&w, s->tasks[i].cpu_us, 6);
        }
    }

    family(&w, "dragonbreath_uptime_seconds", "gauge", "Time since boot.");
    sample(&w, "dragonbreath_uptime_seconds");
    end_fixed(&w, s->uptime_ms, 3);
    family(&w, "dragonbreath_boots_total", "counter",
           "Boot count, kept in NVS. A factory reset sets it to 0. No sample if NVS failed.");
    if (s->boot_count) {
        sample(&w, "dragonbreath_boots_total");
        end_u64(&w, s->boot_count);
    }
    family(&w, "dragonbreath_reset_reason_info", "gauge", "esp_reset_reason() of this boot as a label.");
    sample(&w, "dragonbreath_reset_reason_info");
    label(&w, "reason", pb_metrics_reset_reason_str(s->reset_reason));
    end_u64(&w, 1);
    family(&w, "dragonbreath_build_info", "gauge", "Firmware version.");
    sample(&w, "dragonbreath_build_info");
    label(&w, "version", s->version ? s->version : "");
    label(&w, "idf_version", s->idf_version ? s->idf_version : "");
    end_u64(&w, 1);

    family(&w, "dragonbreath_wifi_rssi_dbm", "gauge", "Wi-Fi RSSI of the station link. No sample if not connected.");
    if (s->rssi_valid) {
        sample(&w, "dragonbreath_wifi_rssi_dbm");
        end_i64(&w, s->rssi_dbm);
    }
    family(&w, "dragonbreath_wifi_ap_info", "gauge",
           "The AP of the station link: BSSID and channel. No sample if not connected.");
    if (s->rssi_valid) {
        static const char hex[] = "0123456789abcdef";
        char bssid[18], channel[4];
        for (unsigned i = 0; i < 6; i++) {
            bssid[i * 3] = hex[s->wifi_bssid[i] >> 4];
            bssid[i * 3 + 1] = hex[s->wifi_bssid[i] & 0xf];
            bssid[i * 3 + 2] = i < 5 ? ':' : '\0';
        }
        unsigned ch = s->wifi_channel, n = 0;
        if (ch >= 100) channel[n++] = (char)('0' + ch / 100);
        if (ch >= 10) channel[n++] = (char)('0' + ch / 10 % 10);
        channel[n++] = (char)('0' + ch % 10);
        channel[n] = '\0';
        sample(&w, "dragonbreath_wifi_ap_info");
        label(&w, "bssid", bssid);
        label(&w, "channel", channel);
        end_u64(&w, 1);
    }
    counter_u64(&w, "dragonbreath_wifi_disconnects_total",
                "Wi-Fi station disconnect events since boot (each failed connect attempt counts).",
                s->wifi_disconnects);
    gauge_u64(&w, "dragonbreath_wifi_last_disconnect_reason",
              "wifi_err_reason_t of the last disconnect. 0 if none.", s->wifi_last_reason);

    if (s->prusa_valid) {
        family(&w, "dragonbreath_prusalink_state", "gauge",
               "PrusaLink client state. 1 for the current state, 0 for the others.");
        for (unsigned i = 0; i < PB_METRICS_PRUSA_STATES; i++) {
            sample(&w, "dragonbreath_prusalink_state");
            label(&w, "state", k_prusa_states[i]);
            end_u64(&w, s->prusa_state == i);
        }
        family(&w, "dragonbreath_prusalink_status_age_seconds", "gauge",
               "Age of the last complete PrusaLink status. No sample before the first.");
        if (s->prusa_status_age_ms != UINT32_MAX) {
            sample(&w, "dragonbreath_prusalink_status_age_seconds");
            end_fixed(&w, s->prusa_status_age_ms, 3);
        }
        counter_u64(&w, "dragonbreath_prusalink_polls_total",
                    "PrusaLink status polls since boot, also the failed ones.", s->prusa_polls);
        family(&w, "dragonbreath_prusalink_poll_failures_total", "counter",
               "Failed PrusaLink status polls since boot, by reason.");
        for (unsigned i = 0; i < PB_METRICS_PRUSA_FAIL_KINDS; i++) {
            sample(&w, "dragonbreath_prusalink_poll_failures_total");
            label(&w, "reason", k_prusa_fail[i]);
            end_u64(&w, s->prusa_failures[i]);
        }
    }

    family(&w, "dragonbreath_panics_total", "counter",
           "Panics found at boot (breadcrumb in RTC RAM), kept in NVS. No sample if NVS failed.");
    if (s->panics_valid) {
        sample(&w, "dragonbreath_panics_total");
        end_u64(&w, s->panics);
    }
    family(&w, "dragonbreath_last_panic_info", "gauge",
           "The last panic breadcrumb as labels. It survives soft resets, not a power cycle.");
    if (s->last_panic_valid) {
        const pb_panic_record_t *p = &s->last_panic;
        char pc[11], ra[11], mcause[11], bt[PB_PANIC_BT_TEXT + 1];
        hex32(pc, p->pc);
        hex32(ra, p->ra);
        hex32(mcause, p->mcause);
        pb_panic_bt_text(p, bt, sizeof bt);
        sample(&w, "dragonbreath_last_panic_info");
        label(&w, "task", p->task);
        label(&w, "kind", pb_panic_kind_str(p->kind));
        label(&w, "pc", pc);
        label(&w, "ra", ra);
        label(&w, "mcause", mcause);
        label(&w, "reason", p->reason);
        label(&w, "backtrace", bt);
        end_u64(&w, 1);
    }

    family(&w, "dragonbreath_airflow_rise_ratio", "gauge",
           "Report-only. Outlet rise / PTC rise over the first 45 s of relay on-time of the last heat start.");
    if (s->airflow_rise_permille != PB_METRICS_TEMP_UNKNOWN) {
        sample(&w, "dragonbreath_airflow_rise_ratio");
        value_begin(&w);
        int32_t v = s->airflow_rise_permille;
        if (v < 0) put(&w, "-", 1);
        put_fixed(&w, v < 0 ? (uint64_t)0 - (uint64_t)(int64_t)v : (uint64_t)v, 3);
        put(&w, "\n", 1);
    }
    counter_u64(&w, "dragonbreath_airflow_rise_samples_total", "Report-only. Rise ratio samples since boot.",
                s->airflow_rise_samples);
    family(&w, "dragonbreath_airflow_ptc_cooldown_seconds", "gauge",
           "Report-only. Last PTC cooldown time constant with the fan on (excess over the chamber to 1/e).");
    if (s->airflow_cool_tau_ms) {
        sample(&w, "dragonbreath_airflow_ptc_cooldown_seconds");
        end_fixed(&w, s->airflow_cool_tau_ms, 3);
    }
    counter_u64(&w, "dragonbreath_airflow_ptc_cooldown_samples_total",
                "Report-only. PTC cooldown samples since boot.", s->airflow_cool_samples);
    counter_u64(&w, "dragonbreath_heater_foldback_cuts_total",
                "Element foldback cuts since boot. rate() * 3600 gives cycles per hour.",
                s->foldback_cuts);

    family(&w, "dragonbreath_http_open_sockets", "gauge", "Open client sockets of the HTTP server.");
    if (s->http_sockets >= 0) {
        sample(&w, "dragonbreath_http_open_sockets");
        end_i64(&w, s->http_sockets);
    }

    family(&w, "http_server_request_duration_seconds", "histogram",
           "Duration of the HTTP requests of the product routes since boot, from the start of "
           "the handler to the end of the response.");
    for (unsigned r = 0; r < s->http.n && r < PB_METRICS_HTTP_ROWS; r++) {
        const pb_metrics_http_row_t *row = &s->http.rows[r];
        uint64_t cum = 0;
        for (unsigned b = 0; b < PB_METRICS_HTTP_BUCKETS; b++) {
            cum += row->bucket[b];
            http_sample(&w, "http_server_request_duration_seconds_bucket", row);
            label(&w, "le", k_http_le[b]);
            end_u64(&w, cum);
        }
        http_sample(&w, "http_server_request_duration_seconds_bucket", row);
        label(&w, "le", "+Inf");
        end_u64(&w, row->count);
        http_sample(&w, "http_server_request_duration_seconds_sum", row);
        end_fixed(&w, row->sum_us, 6);
        http_sample(&w, "http_server_request_duration_seconds_count", row);
        end_u64(&w, row->count);
    }

    family(&w, "dragonbreath_commands_total", "counter",
           "API v3 commands since boot, by command and result: ok or the error code.");
    for (unsigned r = 0; r < s->commands.n && r < PB_METRICS_COMMAND_ROWS; r++) {
        sample(&w, "dragonbreath_commands_total");
        label(&w, "command", s->commands.rows[r].command);
        label(&w, "result", s->commands.rows[r].result);
        end_u64(&w, s->commands.rows[r].count);
    }
    family(&w, "dragonbreath_metrics_series_dropped_total", "counter",
           "Samples that a full series table of the device dropped since boot, by metric.");
    sample(&w, "dragonbreath_metrics_series_dropped_total");
    label(&w, "metric", "http_server_request_duration_seconds");
    end_u64(&w, s->http.dropped);
    sample(&w, "dragonbreath_metrics_series_dropped_total");
    label(&w, "metric", "dragonbreath_commands_total");
    end_u64(&w, s->commands.dropped);

    gauge_u64(&w, "dragonbreath_syslog_enabled", "1 if the device sends its log to a syslog server.",
              s->syslog_enabled);
    counter_u64(&w, "dragonbreath_syslog_sent_total", "Syslog datagrams sent since boot.",
                s->syslog_sent);
    counter_u64(&w, "dragonbreath_syslog_dropped_total",
                "Log lines dropped since boot because the syslog queue was full.",
                s->syslog_dropped);
    counter_u64(&w, "dragonbreath_syslog_send_errors_total",
                "Failed syslog sends and server address lookups since boot.",
                s->syslog_send_errors);
    gauge_u64(&w, "dragonbreath_syslog_queue_lines", "Log lines in the syslog queue now.",
              s->syslog_queued);
    gauge_u64(&w, "dragonbreath_time_synced",
              "1 after the first SNTP sync. The wall clock is for log timestamps only.",
              s->time_synced);

    flush(&w);
    return w.failed ? -1 : w.total;
}
