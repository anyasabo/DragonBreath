// SPDX-License-Identifier: MIT
// Host test for the pure parts of GET /metrics (components/pb_metrics): the
// streaming Prometheus writer, task aggregation, tick statistics and the
// temperature conversion. CHECK() works with -DNDEBUG too.
//
// "--dump" writes the text of a realistic snapshot to stdout, for the
// prometheus-client parse check in run_metrics_fmt_host_test.sh.
#include "pb_metrics_airflow.h"
#include "pb_metrics_fmt.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            exit(1); \
        } \
    } while (0)

// Sink that appends to a test buffer. fail_after < 0: never fail.
typedef struct {
    char data[262144];
    size_t len;
    int calls;
    int fail_after;
    size_t max_piece;
} capture_t;

static bool capture_sink(void *ctx, const char *data, size_t len)
{
    capture_t *c = ctx;
    if (c->fail_after >= 0 && c->calls >= c->fail_after) return false;
    c->calls++;
    if (len > c->max_piece) c->max_piece = len;
    if (len > sizeof c->data - 1 - c->len) return false;
    memcpy(c->data + c->len, data, len);
    c->len += len;
    c->data[c->len] = '\0';
    return true;
}

static capture_t cap;

// Format s through a chunk buffer of chunk_size bytes into cap.data.
static long format_with(const pb_metrics_snapshot_t *s, size_t chunk_size)
{
    memset(&cap, 0, sizeof cap);
    cap.fail_after = -1;
    char *chunk = malloc(chunk_size);
    CHECK(chunk != NULL);
    long n = pb_metrics_format(s, chunk, chunk_size, capture_sink, &cap);
    free(chunk);
    return n;
}

static long format(const pb_metrics_snapshot_t *s)
{
    return format_with(s, 1024);
}

static void known_snapshot(pb_metrics_snapshot_t *s)
{
    memset(s, 0, sizeof *s);
    s->chamber_dc = 362;
    s->ptc_dc = 731;
    s->chamber_status = 0;
    s->ptc_status = 0;
    s->heater_demand = true;
    s->relay_on = true;
    s->fan_percent = 100;
    s->mode = PB_V3_MODE_AUTO;
    s->action = PB_V3_ACTION_HOLDING;
    s->heat_reason = PB_METRICS_NO_REASON;   // null: the heater holds
    s->target_dc = 450;
    s->zone_target_dc = 500;
    s->regulation_dc = 561;
    s->regulation_source = PB_V3_REGULATION_SOURCE_PRINTER;
    s->fault_code = 0;
    s->source_connected = true;
    s->trips[1] = 1;                   // ptc_overtemp
    s->trips[5] = 2;                   // link_lost
    s->trips[6] = 9;                   // panic_off: not in the trips family
    s->panic_offs = 3;
    s->relay_on_ms = 123456;
    s->ticks = 7200;
    s->ticks_late = 1;
    s->tick_last_us = 850;
    s->tick_max_us = 41000;
    s->tick_interval_max_us = 512000;
    // 7199 ticks in the buckets, one tick above 0.1 s (only in +Inf).
    static const uint32_t buckets[PB_METRICS_TICK_BUCKETS] = { 7000, 150, 40, 5, 3, 1, 0, 0 };
    memcpy(s->tick_bucket, buckets, sizeof buckets);
    s->tick_sum_us = 6500123;
    s->tick_parts_valid = true;
    s->tick_part_us[PB_METRICS_PART_SOURCE] = 120000;
    s->tick_part_us[PB_METRICS_PART_SENSORS] = 2000000;
    s->tick_part_us[PB_METRICS_PART_POLICY] = 300000;
    s->tick_part_us[PB_METRICS_PART_HEATER] = 400000;
    s->tick_part_us[PB_METRICS_PART_OTHER] = 3680123;
    s->alloc_failures = 2;
    s->alloc_failure_last_bytes = 4096;
    s->wifi_disconnects = 5;
    s->wifi_last_reason = 201;
    s->prusa_valid = true;
    s->prusa_state = 2;                // online
    s->prusa_status_age_ms = 1500;
    s->prusa_polls = 700;
    s->prusa_failures[0] = 40;         // connect
    s->prusa_failures[3] = 2;          // auth
    s->panics_valid = true;
    s->panics = 1;
    s->last_panic_valid = true;
    strcpy(s->last_panic.task, "pb_control");
    s->last_panic.kind = PB_PANIC_KIND_TWDT;
    s->last_panic.pc = 0x4200abcd;
    s->last_panic.ra = 0x42001234;
    s->last_panic.mcause = 0x18;
    strcpy(s->last_panic.reason, "Task watchdog got \"triggered\"");
    s->last_panic.bt_n = 2;
    s->last_panic.bt[0] = 0x42000010;
    s->last_panic.bt[1] = 0x42000020;
    s->airflow_rise_permille = 412;
    s->airflow_rise_samples = 3;
    s->airflow_cool_tau_ms = 95500;
    s->airflow_cool_samples = 2;
    s->foldback_cuts = 4;
    s->heap_free = 61000;
    s->heap_min_free = 42000;
    s->heap_largest_block = 30000;
    s->task_stack_valid = true;
    s->task_cpu_valid = true;
    s->task_count = 3;
    // Two tasks share the name IDLE: one series, CPU summed, stack minimum.
    CHECK(pb_metrics_add_task(s, "pb_control", 1800, 1234567));
    CHECK(pb_metrics_add_task(s, "IDLE", 600, 5));
    CHECK(pb_metrics_add_task(s, "IDLE", 500, 1000000));
    s->uptime_ms = 3600005;
    s->boot_count = 42;
    s->reset_reason = 6;               // task_wdt
    s->version = "v1.2.0";
    s->idf_version = "v5.3.6";
    s->rssi_valid = true;
    s->rssi_dbm = -61;
    s->wifi_channel = 11;
    memcpy(s->wifi_bssid, "\x0a\x1b\x2c\xd3\xe4\xf5", 6);
    s->http_sockets = 2;
    pb_metrics_http_init(&s->http);
    CHECK(pb_metrics_http_record(&s->http, "/api/v3/state", "GET", 200, 4000));
    CHECK(pb_metrics_http_record(&s->http, "/api/v3/state", "GET", 200, 30000));
    CHECK(pb_metrics_http_record(&s->http, "/api/v3/command", "POST", 403, 12000));
    CHECK(pb_metrics_http_record(&s->http, "/api/v3/command", "POST", 0, 2000));   // no response
    pb_metrics_commands_init(&s->commands);
    CHECK(pb_metrics_commands_record(&s->commands, "off", "ok"));
    CHECK(pb_metrics_commands_record(&s->commands, "off", "ok"));
    CHECK(pb_metrics_commands_record(&s->commands, "auto", "revision_conflict"));
    s->syslog_enabled = true;
    s->syslog_sent = 1500;
    s->syslog_dropped = 12;
    s->syslog_send_errors = 3;
    s->syslog_queued = 1;
    s->time_synced = true;
}

static const char k_expected[] =
    "# HELP dragonbreath_temperature_celsius Smoothed sensor temperature. No sample if the sensor status is not ok.\n"
    "# TYPE dragonbreath_temperature_celsius gauge\n"
    "dragonbreath_temperature_celsius{sensor=\"chamber\"} 36.2\n"
    "dragonbreath_temperature_celsius{sensor=\"ptc\"} 73.1\n"
    "# HELP dragonbreath_sensor_status Thermistor status. 1 for the current status, 0 for the others.\n"
    "# TYPE dragonbreath_sensor_status gauge\n"
    "dragonbreath_sensor_status{sensor=\"chamber\",status=\"ok\"} 1\n"
    "dragonbreath_sensor_status{sensor=\"chamber\",status=\"short\"} 0\n"
    "dragonbreath_sensor_status{sensor=\"chamber\",status=\"open\"} 0\n"
    "dragonbreath_sensor_status{sensor=\"chamber\",status=\"uninit\"} 0\n"
    "dragonbreath_sensor_status{sensor=\"ptc\",status=\"ok\"} 1\n"
    "dragonbreath_sensor_status{sensor=\"ptc\",status=\"short\"} 0\n"
    "dragonbreath_sensor_status{sensor=\"ptc\",status=\"open\"} 0\n"
    "dragonbreath_sensor_status{sensor=\"ptc\",status=\"uninit\"} 0\n"
    "# HELP dragonbreath_heater_demand 1 if a target is armed and no fault is latched.\n"
    "# TYPE dragonbreath_heater_demand gauge\n"
    "dragonbreath_heater_demand 1\n"
    "# HELP dragonbreath_heater_relay_on 1 if the SSR output is on.\n"
    "# TYPE dragonbreath_heater_relay_on gauge\n"
    "dragonbreath_heater_relay_on 1\n"
    "# HELP dragonbreath_fan_percent Effective blower level in percent.\n"
    "# TYPE dragonbreath_fan_percent gauge\n"
    "dragonbreath_fan_percent 100\n"
    "# HELP dragonbreath_mode Control mode. 1 for the current mode, 0 for the others.\n"
    "# TYPE dragonbreath_mode gauge\n"
    "dragonbreath_mode{mode=\"off\"} 0\n"
    "dragonbreath_mode{mode=\"auto\"} 1\n"
    "dragonbreath_mode{mode=\"heat\"} 0\n"
    "dragonbreath_mode{mode=\"dry\"} 0\n"
    "dragonbreath_mode{mode=\"fan_only\"} 0\n"
    "# HELP dragonbreath_action What the heater does now. 1 for the current action, 0 for the others.\n"
    "# TYPE dragonbreath_action gauge\n"
    "dragonbreath_action{action=\"off\"} 0\n"
    "dragonbreath_action{action=\"idle\"} 0\n"
    "dragonbreath_action{action=\"waiting\"} 0\n"
    "dragonbreath_action{action=\"heating\"} 0\n"
    "dragonbreath_action{action=\"holding\"} 1\n"
    "dragonbreath_action{action=\"drying\"} 0\n"
    "dragonbreath_action{action=\"cooling_down\"} 0\n"
    "dragonbreath_action{action=\"filtering\"} 0\n"
    "dragonbreath_action{action=\"fault\"} 0\n"
    "# HELP dragonbreath_heat_reason Why the heater does not heat. 1 for the current reason, 0 for the others. All 0 while it heats.\n"
    "# TYPE dragonbreath_heat_reason gauge\n"
    "dragonbreath_heat_reason{reason=\"mode_off\"} 0\n"
    "dragonbreath_heat_reason{reason=\"mode_fan_only\"} 0\n"
    "dragonbreath_heat_reason{reason=\"run_ended\"} 0\n"
    "dragonbreath_heat_reason{reason=\"no_print\"} 0\n"
    "dragonbreath_heat_reason{reason=\"no_printer_target\"} 0\n"
    "dragonbreath_heat_reason{reason=\"printer_offline\"} 0\n"
    "dragonbreath_heat_reason{reason=\"source_not_configured\"} 0\n"
    "dragonbreath_heat_reason{reason=\"target_below_follow_min\"} 0\n"
    "dragonbreath_heat_reason{reason=\"target_above_follow_max\"} 0\n"
    "dragonbreath_heat_reason{reason=\"klipper_helper_owns_heat\"} 0\n"
    "dragonbreath_heat_reason{reason=\"fault_latched\"} 0\n"
    "dragonbreath_heat_reason{reason=\"inhibited\"} 0\n"
    "dragonbreath_heat_reason{reason=\"no_target\"} 0\n"
    "# HELP dragonbreath_target_celsius Effective heater target. 0 when off.\n"
    "# TYPE dragonbreath_target_celsius gauge\n"
    "dragonbreath_target_celsius 45.0\n"
    "# HELP dragonbreath_zone_target_celsius Filament-zone target from the control source. No sample if no zone is known.\n"
    "# TYPE dragonbreath_zone_target_celsius gauge\n"
    "dragonbreath_zone_target_celsius 50.0\n"
    "# HELP dragonbreath_regulation_temperature_celsius The temperature that the controller regulates on, by source: chamber_sensor (the heater) or printer. No sample if it is unknown.\n"
    "# TYPE dragonbreath_regulation_temperature_celsius gauge\n"
    "dragonbreath_regulation_temperature_celsius{source=\"printer\"} 56.1\n"
    "# HELP dragonbreath_fault_latched 1 if a safety fault or an inhibit is latched.\n"
    "# TYPE dragonbreath_fault_latched gauge\n"
    "dragonbreath_fault_latched 0\n"
    "# HELP dragonbreath_fault Cause of the latched fault. 1 for the current cause (none if no latch), 0 for the others.\n"
    "# TYPE dragonbreath_fault gauge\n"
    "dragonbreath_fault{cause=\"none\"} 1\n"
    "dragonbreath_fault{cause=\"ptc_overtemp\"} 0\n"
    "dragonbreath_fault{cause=\"chamber_overtemp\"} 0\n"
    "dragonbreath_fault{cause=\"chamber_sensor\"} 0\n"
    "dragonbreath_fault{cause=\"ptc_sensor\"} 0\n"
    "dragonbreath_fault{cause=\"link_lost\"} 0\n"
    "dragonbreath_fault{cause=\"panic_off\"} 0\n"
    "dragonbreath_fault{cause=\"inhibited\"} 0\n"
    "dragonbreath_fault{cause=\"emergency\"} 0\n"
    "dragonbreath_fault{cause=\"nvs_unreadable\"} 0\n"
    "dragonbreath_fault{cause=\"heater_no_rise\"} 0\n"
    "dragonbreath_fault{cause=\"sensor_roles\"} 0\n"
    "# HELP dragonbreath_heater_inhibited 1 if heat is inhibited until reboot.\n"
    "# TYPE dragonbreath_heater_inhibited gauge\n"
    "dragonbreath_heater_inhibited 0\n"
    "# HELP dragonbreath_source_connected 1 if the control source link is up.\n"
    "# TYPE dragonbreath_source_connected gauge\n"
    "dragonbreath_source_connected 1\n"
    "# HELP dragonbreath_safety_trips_total Safety trips since boot, by cause. Panic-offs are in dragonbreath_panic_offs_total.\n"
    "# TYPE dragonbreath_safety_trips_total counter\n"
    "dragonbreath_safety_trips_total{cause=\"ptc_overtemp\"} 1\n"
    "dragonbreath_safety_trips_total{cause=\"chamber_overtemp\"} 0\n"
    "dragonbreath_safety_trips_total{cause=\"chamber_sensor\"} 0\n"
    "dragonbreath_safety_trips_total{cause=\"ptc_sensor\"} 0\n"
    "dragonbreath_safety_trips_total{cause=\"link_lost\"} 2\n"
    "dragonbreath_safety_trips_total{cause=\"inhibited\"} 0\n"
    "dragonbreath_safety_trips_total{cause=\"emergency\"} 0\n"
    "dragonbreath_safety_trips_total{cause=\"heater_no_rise\"} 0\n"
    "dragonbreath_safety_trips_total{cause=\"sensor_roles\"} 0\n"
    "# HELP dragonbreath_panic_offs_total Front-panel panic-off requests since boot.\n"
    "# TYPE dragonbreath_panic_offs_total counter\n"
    "dragonbreath_panic_offs_total 3\n"
    "# HELP dragonbreath_relay_on_seconds_total Time with the SSR output on since boot.\n"
    "# TYPE dragonbreath_relay_on_seconds_total counter\n"
    "dragonbreath_relay_on_seconds_total 123.456\n"
    "# HELP dragonbreath_control_ticks_total Control loop iterations since boot.\n"
    "# TYPE dragonbreath_control_ticks_total counter\n"
    "dragonbreath_control_ticks_total 7200\n"
    "# HELP dragonbreath_control_ticks_late_total Periodic control ticks that started more than 250 ms after the scheduled time.\n"
    "# TYPE dragonbreath_control_ticks_late_total counter\n"
    "dragonbreath_control_ticks_late_total 1\n"
    "# HELP dragonbreath_control_tick_duration_seconds Duration of the last control tick.\n"
    "# TYPE dragonbreath_control_tick_duration_seconds gauge\n"
    "dragonbreath_control_tick_duration_seconds 0.000850\n"
    "# HELP dragonbreath_control_tick_duration_max_seconds Longest control tick since boot.\n"
    "# TYPE dragonbreath_control_tick_duration_max_seconds gauge\n"
    "dragonbreath_control_tick_duration_max_seconds 0.041000\n"
    "# HELP dragonbreath_control_tick_interval_max_seconds Longest time between the starts of two control ticks since boot.\n"
    "# TYPE dragonbreath_control_tick_interval_max_seconds gauge\n"
    "dragonbreath_control_tick_interval_max_seconds 0.512000\n"
    "# HELP dragonbreath_control_tick_seconds Duration of each control tick since boot.\n"
    "# TYPE dragonbreath_control_tick_seconds histogram\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.0005\"} 7000\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.001\"} 7150\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.002\"} 7190\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.005\"} 7195\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.01\"} 7198\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.02\"} 7199\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.05\"} 7199\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"0.1\"} 7199\n"
    "dragonbreath_control_tick_seconds_bucket{le=\"+Inf\"} 7200\n"
    "dragonbreath_control_tick_seconds_sum 6.500123\n"
    "dragonbreath_control_tick_seconds_count 7200\n"
    "# HELP dragonbreath_control_tick_part_seconds_total Time in each part of the control tick since boot.\n"
    "# TYPE dragonbreath_control_tick_part_seconds_total counter\n"
    "dragonbreath_control_tick_part_seconds_total{part=\"source\"} 0.120000\n"
    "dragonbreath_control_tick_part_seconds_total{part=\"sensors\"} 2.000000\n"
    "dragonbreath_control_tick_part_seconds_total{part=\"policy\"} 0.300000\n"
    "dragonbreath_control_tick_part_seconds_total{part=\"heater\"} 0.400000\n"
    "dragonbreath_control_tick_part_seconds_total{part=\"other\"} 3.680123\n"
    "# HELP dragonbreath_heap_free_bytes Free heap.\n"
    "# TYPE dragonbreath_heap_free_bytes gauge\n"
    "dragonbreath_heap_free_bytes 61000\n"
    "# HELP dragonbreath_heap_minimum_free_bytes Lowest free heap since boot.\n"
    "# TYPE dragonbreath_heap_minimum_free_bytes gauge\n"
    "dragonbreath_heap_minimum_free_bytes 42000\n"
    "# HELP dragonbreath_heap_largest_free_block_bytes Largest free heap block.\n"
    "# TYPE dragonbreath_heap_largest_free_block_bytes gauge\n"
    "dragonbreath_heap_largest_free_block_bytes 30000\n"
    "# HELP dragonbreath_heap_alloc_failures_total Heap allocations that failed since boot.\n"
    "# TYPE dragonbreath_heap_alloc_failures_total counter\n"
    "dragonbreath_heap_alloc_failures_total 2\n"
    "# HELP dragonbreath_heap_alloc_failure_last_bytes Size of the last allocation that failed. 0 if none.\n"
    "# TYPE dragonbreath_heap_alloc_failure_last_bytes gauge\n"
    "dragonbreath_heap_alloc_failure_last_bytes 4096\n"
    "# HELP dragonbreath_tasks Number of FreeRTOS tasks.\n"
    "# TYPE dragonbreath_tasks gauge\n"
    "dragonbreath_tasks 3\n"
    "# HELP dragonbreath_task_instances Number of tasks with this name.\n"
    "# TYPE dragonbreath_task_instances gauge\n"
    "dragonbreath_task_instances{task=\"pb_control\"} 1\n"
    "dragonbreath_task_instances{task=\"IDLE\"} 2\n"
    "# HELP dragonbreath_task_stack_free_minimum_bytes Stack high-water mark: the least free stack since start (minimum over tasks with this name).\n"
    "# TYPE dragonbreath_task_stack_free_minimum_bytes gauge\n"
    "dragonbreath_task_stack_free_minimum_bytes{task=\"pb_control\"} 1800\n"
    "dragonbreath_task_stack_free_minimum_bytes{task=\"IDLE\"} 500\n"
    "# HELP dragonbreath_task_cpu_seconds_total CPU time of the tasks with this name. rate() gives the CPU share.\n"
    "# TYPE dragonbreath_task_cpu_seconds_total counter\n"
    "dragonbreath_task_cpu_seconds_total{task=\"pb_control\"} 1.234567\n"
    "dragonbreath_task_cpu_seconds_total{task=\"IDLE\"} 1.000005\n"
    "# HELP dragonbreath_uptime_seconds Time since boot.\n"
    "# TYPE dragonbreath_uptime_seconds gauge\n"
    "dragonbreath_uptime_seconds 3600.005\n"
    "# HELP dragonbreath_boots_total Boot count, kept in NVS. A factory reset sets it to 0. No sample if NVS failed.\n"
    "# TYPE dragonbreath_boots_total counter\n"
    "dragonbreath_boots_total 42\n"
    "# HELP dragonbreath_reset_reason_info esp_reset_reason() of this boot as a label.\n"
    "# TYPE dragonbreath_reset_reason_info gauge\n"
    "dragonbreath_reset_reason_info{reason=\"task_wdt\"} 1\n"
    "# HELP dragonbreath_build_info Firmware version.\n"
    "# TYPE dragonbreath_build_info gauge\n"
    "dragonbreath_build_info{version=\"v1.2.0\",idf_version=\"v5.3.6\"} 1\n"
    "# HELP dragonbreath_wifi_rssi_dbm Wi-Fi RSSI of the station link. No sample if not connected.\n"
    "# TYPE dragonbreath_wifi_rssi_dbm gauge\n"
    "dragonbreath_wifi_rssi_dbm -61\n"
    "# HELP dragonbreath_wifi_ap_info The AP of the station link: BSSID and channel. No sample if not connected.\n"
    "# TYPE dragonbreath_wifi_ap_info gauge\n"
    "dragonbreath_wifi_ap_info{bssid=\"0a:1b:2c:d3:e4:f5\",channel=\"11\"} 1\n"
    "# HELP dragonbreath_wifi_disconnects_total Wi-Fi station disconnect events since boot (each failed connect attempt counts).\n"
    "# TYPE dragonbreath_wifi_disconnects_total counter\n"
    "dragonbreath_wifi_disconnects_total 5\n"
    "# HELP dragonbreath_wifi_last_disconnect_reason wifi_err_reason_t of the last disconnect. 0 if none.\n"
    "# TYPE dragonbreath_wifi_last_disconnect_reason gauge\n"
    "dragonbreath_wifi_last_disconnect_reason 201\n"
    "# HELP dragonbreath_prusalink_state PrusaLink client state. 1 for the current state, 0 for the others.\n"
    "# TYPE dragonbreath_prusalink_state gauge\n"
    "dragonbreath_prusalink_state{state=\"disabled\"} 0\n"
    "dragonbreath_prusalink_state{state=\"connecting\"} 0\n"
    "dragonbreath_prusalink_state{state=\"online\"} 1\n"
    "dragonbreath_prusalink_state{state=\"auth_failed\"} 0\n"
    "dragonbreath_prusalink_state{state=\"offline\"} 0\n"
    "# HELP dragonbreath_prusalink_status_age_seconds Age of the last complete PrusaLink status. No sample before the first.\n"
    "# TYPE dragonbreath_prusalink_status_age_seconds gauge\n"
    "dragonbreath_prusalink_status_age_seconds 1.500\n"
    "# HELP dragonbreath_prusalink_polls_total PrusaLink status polls since boot, also the failed ones.\n"
    "# TYPE dragonbreath_prusalink_polls_total counter\n"
    "dragonbreath_prusalink_polls_total 700\n"
    "# HELP dragonbreath_prusalink_poll_failures_total Failed PrusaLink status polls since boot, by reason.\n"
    "# TYPE dragonbreath_prusalink_poll_failures_total counter\n"
    "dragonbreath_prusalink_poll_failures_total{reason=\"connect\"} 40\n"
    "dragonbreath_prusalink_poll_failures_total{reason=\"response\"} 0\n"
    "dragonbreath_prusalink_poll_failures_total{reason=\"http_status\"} 0\n"
    "dragonbreath_prusalink_poll_failures_total{reason=\"auth\"} 2\n"
    "dragonbreath_prusalink_poll_failures_total{reason=\"body\"} 0\n"
    "# HELP dragonbreath_panics_total Panics found at boot (breadcrumb in RTC RAM), kept in NVS. No sample if NVS failed.\n"
    "# TYPE dragonbreath_panics_total counter\n"
    "dragonbreath_panics_total 1\n"
    "# HELP dragonbreath_last_panic_info The last panic breadcrumb as labels. It survives soft resets, not a power cycle.\n"
    "# TYPE dragonbreath_last_panic_info gauge\n"
    "dragonbreath_last_panic_info{task=\"pb_control\",kind=\"task_wdt\",pc=\"0x4200abcd\",ra=\"0x42001234\",mcause=\"0x00000018\",reason=\"Task watchdog got \\\"triggered\\\"\",backtrace=\"0x42000010 0x42000020\"} 1\n"
    "# HELP dragonbreath_airflow_rise_ratio Report-only. Outlet rise / PTC rise over the first 45 s of relay on-time of the last heat start.\n"
    "# TYPE dragonbreath_airflow_rise_ratio gauge\n"
    "dragonbreath_airflow_rise_ratio 0.412\n"
    "# HELP dragonbreath_airflow_rise_samples_total Report-only. Rise ratio samples since boot.\n"
    "# TYPE dragonbreath_airflow_rise_samples_total counter\n"
    "dragonbreath_airflow_rise_samples_total 3\n"
    "# HELP dragonbreath_airflow_ptc_cooldown_seconds Report-only. Last PTC cooldown time constant with the fan on (excess over the chamber to 1/e).\n"
    "# TYPE dragonbreath_airflow_ptc_cooldown_seconds gauge\n"
    "dragonbreath_airflow_ptc_cooldown_seconds 95.500\n"
    "# HELP dragonbreath_airflow_ptc_cooldown_samples_total Report-only. PTC cooldown samples since boot.\n"
    "# TYPE dragonbreath_airflow_ptc_cooldown_samples_total counter\n"
    "dragonbreath_airflow_ptc_cooldown_samples_total 2\n"
    "# HELP dragonbreath_heater_foldback_cuts_total Element foldback cuts since boot. rate() * 3600 gives cycles per hour.\n"
    "# TYPE dragonbreath_heater_foldback_cuts_total counter\n"
    "dragonbreath_heater_foldback_cuts_total 4\n"
    "# HELP dragonbreath_http_open_sockets Open client sockets of the HTTP server.\n"
    "# TYPE dragonbreath_http_open_sockets gauge\n"
    "dragonbreath_http_open_sockets 2\n"
    "# HELP http_server_request_duration_seconds Duration of the HTTP requests of the product routes since boot, from the start of the handler to the end of the response.\n"
    "# TYPE http_server_request_duration_seconds histogram\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"0.005\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"0.025\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"0.1\"} 2\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"0.5\"} 2\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"2.5\"} 2\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"10\"} 2\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\",le=\"+Inf\"} 2\n"
    "http_server_request_duration_seconds_sum{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\"} 0.034000\n"
    "http_server_request_duration_seconds_count{http_route=\"/api/v3/state\",http_request_method=\"GET\",http_response_status_code=\"200\"} 2\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"0.005\"} 0\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"0.025\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"0.1\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"0.5\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"2.5\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"10\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\",le=\"+Inf\"} 1\n"
    "http_server_request_duration_seconds_sum{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\"} 0.012000\n"
    "http_server_request_duration_seconds_count{http_route=\"/api/v3/command\",http_request_method=\"POST\",http_response_status_code=\"403\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"0.005\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"0.025\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"0.1\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"0.5\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"2.5\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"10\"} 1\n"
    "http_server_request_duration_seconds_bucket{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\",le=\"+Inf\"} 1\n"
    "http_server_request_duration_seconds_sum{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\"} 0.002000\n"
    "http_server_request_duration_seconds_count{http_route=\"/api/v3/command\",http_request_method=\"POST\",error_type=\"no_response\"} 1\n"
    "# HELP dragonbreath_commands_total API v3 commands since boot, by command and result: ok or the error code.\n"
    "# TYPE dragonbreath_commands_total counter\n"
    "dragonbreath_commands_total{command=\"off\",result=\"ok\"} 2\n"
    "dragonbreath_commands_total{command=\"auto\",result=\"revision_conflict\"} 1\n"
    "# HELP dragonbreath_metrics_series_dropped_total Samples that a full series table of the device dropped since boot, by metric.\n"
    "# TYPE dragonbreath_metrics_series_dropped_total counter\n"
    "dragonbreath_metrics_series_dropped_total{metric=\"http_server_request_duration_seconds\"} 0\n"
    "dragonbreath_metrics_series_dropped_total{metric=\"dragonbreath_commands_total\"} 0\n"
    "# HELP dragonbreath_syslog_enabled 1 if the device sends its log to a syslog server.\n"
    "# TYPE dragonbreath_syslog_enabled gauge\n"
    "dragonbreath_syslog_enabled 1\n"
    "# HELP dragonbreath_syslog_sent_total Syslog datagrams sent since boot.\n"
    "# TYPE dragonbreath_syslog_sent_total counter\n"
    "dragonbreath_syslog_sent_total 1500\n"
    "# HELP dragonbreath_syslog_dropped_total Log lines dropped since boot because the syslog queue was full.\n"
    "# TYPE dragonbreath_syslog_dropped_total counter\n"
    "dragonbreath_syslog_dropped_total 12\n"
    "# HELP dragonbreath_syslog_send_errors_total Failed syslog sends and server address lookups since boot.\n"
    "# TYPE dragonbreath_syslog_send_errors_total counter\n"
    "dragonbreath_syslog_send_errors_total 3\n"
    "# HELP dragonbreath_syslog_queue_lines Log lines in the syslog queue now.\n"
    "# TYPE dragonbreath_syslog_queue_lines gauge\n"
    "dragonbreath_syslog_queue_lines 1\n"
    "# HELP dragonbreath_time_synced 1 after the first SNTP sync. The wall clock is for log timestamps only.\n"
    "# TYPE dragonbreath_time_synced gauge\n"
    "dragonbreath_time_synced 1\n";

static void diff_fail(const char *got, const char *want)
{
    size_t i = 0;
    while (got[i] && got[i] == want[i]) i++;
    size_t from = i > 60 ? i - 60 : 0;
    fprintf(stderr, "first difference at byte %zu\n got: %.120s\nwant: %.120s\n",
            i, got + from, want + from);
    exit(1);
}

static void test_known_snapshot(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    long n = format(&s);
    CHECK(n > 0);
    CHECK((size_t)n == cap.len);
    if (strcmp(cap.data, k_expected) != 0) diff_fail(cap.data, k_expected);
}

// The chunk size must not change the text: 1 byte, 64 bytes, exact, large.
static void test_chunk_sizes(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    const size_t len = strlen(k_expected);
    const size_t sizes[] = { 1, 2, 7, 64, 1024, len, len + 1, 20000 };
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        long n = format_with(&s, sizes[i]);
        CHECK(n == (long)len);
        CHECK(strcmp(cap.data, k_expected) == 0);
        CHECK(cap.max_piece <= sizes[i]);
    }
    // 64-byte chunks: each piece except the last is full.
    CHECK(format_with(&s, 64) == (long)len);
    CHECK(cap.calls == (int)((len + 63) / 64));
}

static void test_sink_failure(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    char chunk[64];
    for (int fail_after = 0; fail_after < 5; fail_after++) {
        memset(&cap, 0, sizeof cap);
        cap.fail_after = fail_after;
        CHECK(pb_metrics_format(&s, chunk, sizeof chunk, capture_sink, &cap) == -1);
        CHECK(cap.calls == fail_after);   // no sink call after the failure
    }
    CHECK(pb_metrics_format(NULL, chunk, sizeof chunk, capture_sink, &cap) == -1);
    CHECK(pb_metrics_format(&s, NULL, sizeof chunk, capture_sink, &cap) == -1);
    CHECK(pb_metrics_format(&s, chunk, 0, capture_sink, &cap) == -1);
    CHECK(pb_metrics_format(&s, chunk, sizeof chunk, NULL, &cap) == -1);
}

static void test_negative_temperatures(void)
{
    static const struct { int32_t dc; const char *text; } cases[] = {
        { -52, "-5.2" }, { -5, "-0.5" }, { -10, "-1.0" }, { 0, "0.0" },
        { 9, "0.9" }, { 1055, "105.5" }, { -2147483647, "-214748364.7" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        pb_metrics_snapshot_t s;
        known_snapshot(&s);
        s.chamber_dc = cases[i].dc;
        s.target_dc = cases[i].dc;
        CHECK(format(&s) > 0);
        char line[96];
        snprintf(line, sizeof line,
                 "\ndragonbreath_temperature_celsius{sensor=\"chamber\"} %s\n", cases[i].text);
        CHECK(strstr(cap.data, line) != NULL);
        snprintf(line, sizeof line, "\ndragonbreath_target_celsius %s\n", cases[i].text);
        CHECK(strstr(cap.data, line) != NULL);
    }
}

// Choice: an invalid reading has no temperature sample (no NaN in the output).
// dragonbreath_sensor_status tells why. HELP and TYPE stay, so the family is stable.
static void test_unknown_values(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.chamber_dc = PB_METRICS_TEMP_UNKNOWN;
    s.chamber_status = 2;              // open
    s.zone_target_dc = PB_METRICS_TEMP_UNKNOWN;
    s.regulation_dc = PB_METRICS_TEMP_UNKNOWN;
    s.rssi_valid = false;
    s.http_sockets = -1;
    s.boot_count = 0;
    CHECK(format(&s) > 0);
    const char *o = cap.data;
    CHECK(strstr(o, "sensor=\"chamber\"} ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_temperature_celsius{sensor=\"ptc\"} 73.1\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_sensor_status{sensor=\"chamber\",status=\"open\"} 1\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_sensor_status{sensor=\"chamber\",status=\"ok\"} 0\n") != NULL);
    CHECK(strstr(o, "# TYPE dragonbreath_zone_target_celsius gauge\n# HELP") != NULL);
    CHECK(strstr(o, "# TYPE dragonbreath_regulation_temperature_celsius gauge\n# HELP") != NULL);
    CHECK(strstr(o, "\ndragonbreath_wifi_rssi_dbm ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_wifi_ap_info{") == NULL);
    CHECK(strstr(o, "\ndragonbreath_http_open_sockets ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_boots_total ") == NULL);
    CHECK(strstr(o, "# TYPE dragonbreath_boots_total counter\n# HELP") != NULL);
    CHECK(strstr(o, "NaN") == NULL && strstr(o, "nan") == NULL);
}

// Syslog off and no clock: the families stay, with the value 0.
static void test_syslog_off(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.syslog_enabled = false;
    s.syslog_sent = s.syslog_dropped = s.syslog_send_errors = s.syslog_queued = 0;
    s.time_synced = false;
    CHECK(format(&s) > 0);
    const char *o = cap.data;
    CHECK(strstr(o, "\ndragonbreath_syslog_enabled 0\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_syslog_sent_total 0\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_syslog_dropped_total 0\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_syslog_send_errors_total 0\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_syslog_queue_lines 0\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_time_synced 0\n") != NULL);
}

// Without the trace facility or the run-time stats, the task families are not
// in the output.
static void test_task_families_optional(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.task_cpu_valid = false;
    CHECK(format(&s) > 0);
    CHECK(strstr(cap.data, "dragonbreath_task_cpu_seconds_total") == NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_task_stack_free_minimum_bytes{task=\"IDLE\"} 500\n") != NULL);
    s.task_stack_valid = false;
    CHECK(format(&s) > 0);
    CHECK(strstr(cap.data, "dragonbreath_task") == NULL);
    CHECK(strstr(cap.data, "dragonbreath_tasks") == NULL);
}

static void test_label_escaping(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    strcpy(s.tasks[0].name, "a\"b\\c\nd");
    s.version = "1.0\"x";
    s.idf_version = NULL;
    CHECK(format(&s) > 0);
    CHECK(strstr(cap.data, "{task=\"a\\\"b\\\\c\\nd\"} 1800\n") != NULL);
    CHECK(strstr(cap.data, "{version=\"1.0\\\"x\",idf_version=\"\"} 1\n") != NULL);
}

static void test_state_sets_and_ranges(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.mode = 9;                        // out of range: every mode is 0
    s.action = 99;                     // out of range: every action is 0
    s.heat_reason = PB_V3_HEAT_REASON_NO_PRINT;
    s.fault_code = 6;                  // panic_off
    s.reset_reason = 200;
    s.n_tasks = 60;                    // capped at PB_METRICS_MAX_TASKS
    CHECK(format(&s) > 0);
    CHECK(strstr(cap.data, "\ndragonbreath_mode{mode=\"off\"} 0\n") != NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_mode{mode=\"auto\"} 0\n") != NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_action{action=\"holding\"} 0\n") != NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_heat_reason{reason=\"no_print\"} 1\n") != NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_fault{cause=\"none\"} 0\n") != NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_fault{cause=\"panic_off\"} 1\n") != NULL);
    // One table for the metric and the v3 state (safety.code): each FaultCode
    // of api/openapi.yaml is a cause label.
    for (unsigned i = 0; i < PB_V3_FAULT_CODE__COUNT; i++) {
        char want[96];
        snprintf(want, sizeof want, "\ndragonbreath_fault{cause=\"%s\"} ",
                 pb_v3_fault_code_str((pb_v3_fault_code_t)i));
        CHECK(strstr(cap.data, want) != NULL);
    }
    CHECK(strstr(cap.data, "dragonbreath_reset_reason_info{reason=\"unknown\"} 1\n") != NULL);
    CHECK(strcmp(pb_metrics_reset_reason_str(1), "poweron") == 0);
    CHECK(strcmp(pb_metrics_reset_reason_str(15), "cpu_lockup") == 0);
    CHECK(strcmp(pb_metrics_reset_reason_str(PB_METRICS_RESET_REASONS), "unknown") == 0);
}

static void test_add_task(void)
{
    pb_metrics_snapshot_t s;
    memset(&s, 0, sizeof s);
    // The same tasks in two orders give the same entries.
    CHECK(pb_metrics_add_task(&s, "db_sse", 900, 10));
    CHECK(pb_metrics_add_task(&s, "db_sse", 700, 20));
    CHECK(pb_metrics_add_task(&s, "db_sse", 800, 30));
    CHECK(s.n_tasks == 1 && s.tasks[0].instances == 3);
    CHECK(s.tasks[0].stack_free_min_bytes == 700 && s.tasks[0].cpu_us == 60);
    // A long name is cut to PB_METRICS_TASK_NAME_LEN and still matches.
    CHECK(pb_metrics_add_task(&s, "abcdefghijklmnopqrstuvwxyz", 1, 1));
    CHECK(pb_metrics_add_task(&s, "abcdefghijklmnopZZZ", 2, 2));
    CHECK(s.n_tasks == 2 && strlen(s.tasks[1].name) == PB_METRICS_TASK_NAME_LEN);
    CHECK(s.tasks[1].instances == 2);
    // Full table: a new name is refused, a known name still adds.
    memset(&s, 0, sizeof s);
    for (int i = 0; i < PB_METRICS_MAX_TASKS; i++) {
        char name[8];
        snprintf(name, sizeof name, "t%d", i);
        CHECK(pb_metrics_add_task(&s, name, 100, 1));
    }
    CHECK(!pb_metrics_add_task(&s, "extra", 100, 1));
    CHECK(pb_metrics_add_task(&s, "t3", 50, 1));
    CHECK(s.n_tasks == PB_METRICS_MAX_TASKS && s.tasks[3].stack_free_min_bytes == 50);
    CHECK(!pb_metrics_add_task(NULL, "x", 0, 0) && !pb_metrics_add_task(&s, NULL, 0, 0));
}

static void test_tick_update(void)
{
    pb_metrics_tick_state_t st;
    memset(&st, 0, sizeof st);
    // First tick: no interval, never late (not scheduled).
    pb_metrics_tick_update(&st, 1000000, 1000800, 0);
    CHECK(st.ticks == 1 && st.late == 0 && st.last_us == 800 && st.max_us == 800);
    CHECK(st.interval_max_us == 0 && st.prev_start_us == 1000000);
    // On time, then exactly at the limit: not late.
    pb_metrics_tick_update(&st, 1500000, 1500300, 1500000);
    pb_metrics_tick_update(&st, 2250000, 2250100, 2000000);
    CHECK(st.late == 0 && st.last_us == 100 && st.max_us == 800);
    CHECK(st.interval_max_us == 750000);
    // 1 us over the limit: late.
    pb_metrics_tick_update(&st, 3000001, 3000100, 2750000);
    CHECK(st.late == 1);
    // A notified wake is never late, even long after the last schedule.
    pb_metrics_tick_update(&st, 9000000, 9000050, 0);
    CHECK(st.late == 1 && st.ticks == 5 && st.interval_max_us == 5999999);
    // Clamps: negative duration gives 0, a huge one gives UINT32_MAX.
    pb_metrics_tick_update(&st, 9500000, 9400000, 0);
    CHECK(st.last_us == 0);
    pb_metrics_tick_update(&st, 10000000, 10000000 + 5000000000LL, 0);
    CHECK(st.last_us == UINT32_MAX && st.max_us == UINT32_MAX);
    pb_metrics_tick_update(&st, 10000000 + 6000000000LL, 10000000 + 6000000001LL, 0);
    CHECK(st.interval_max_us == UINT32_MAX);
}

// Histogram buckets: a tick goes into the first bucket whose bound is not
// below its duration. Longer than the last bound: only the +Inf bucket.
static void test_tick_histogram(void)
{
    static const uint32_t bounds[PB_METRICS_TICK_BUCKETS] = PB_METRICS_TICK_BUCKET_BOUNDS_US;
    pb_metrics_tick_state_t st;
    memset(&st, 0, sizeof st);
    int64_t t = 1000000;
    for (unsigned i = 0; i < PB_METRICS_TICK_BUCKETS; i++) {
        pb_metrics_tick_update(&st, t, t + bounds[i], 0);          // on the bound
        t += 500000;
        pb_metrics_tick_update(&st, t, t + bounds[i] + 1, 0);      // 1 us over it
        t += 500000;
    }
    CHECK(st.bucket[0] == 1);                                       // 500 us
    for (unsigned i = 1; i < PB_METRICS_TICK_BUCKETS; i++)
        CHECK(st.bucket[i] == 2);                                   // own bound + 1 over the last
    CHECK(st.ticks == 2 * PB_METRICS_TICK_BUCKETS);                 // 100001 us: +Inf only
    uint64_t sum = 0;
    for (unsigned i = 0; i < PB_METRICS_TICK_BUCKETS; i++) sum += 2ull * bounds[i] + 1;
    CHECK(st.sum_us == sum);

    // The le labels are the bounds in seconds, and the buckets are cumulative.
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    memcpy(s.tick_bucket, st.bucket, sizeof s.tick_bucket);
    s.ticks = st.ticks;
    CHECK(format(&s) > 0);
    uint64_t cum = 0;
    for (unsigned i = 0; i < PB_METRICS_TICK_BUCKETS; i++) {
        cum += st.bucket[i];
        char want[96];
        unsigned us = bounds[i];
        char le[16];
        snprintf(le, sizeof le, "%u.%06u", us / 1000000u, us % 1000000u);
        size_t n = strlen(le);
        while (le[n - 1] == '0') le[--n] = '\0';
        snprintf(want, sizeof want, "\ndragonbreath_control_tick_seconds_bucket{le=\"%s\"} %llu\n",
                 le, (unsigned long long)cum);
        CHECK(strstr(cap.data, want) != NULL);
    }
    CHECK(strstr(cap.data, "\ndragonbreath_control_tick_seconds_bucket{le=\"+Inf\"} 16\n") != NULL);
    CHECK(strstr(cap.data, "\ndragonbreath_control_tick_seconds_count 16\n") != NULL);
}

static void test_tick_parts(void)
{
    uint32_t p[PB_METRICS_TICK_PARTS];
    // tick 1000 = source 100 + policy tick 700 (heater 500 with sensors 300) + other 200.
    pb_metrics_tick_split(1000, 100, 700, 500, 300, p);
    CHECK(p[PB_METRICS_PART_SOURCE] == 100 && p[PB_METRICS_PART_SENSORS] == 300);
    CHECK(p[PB_METRICS_PART_POLICY] == 200 && p[PB_METRICS_PART_HEATER] == 200);
    CHECK(p[PB_METRICS_PART_OTHER] == 200);
    // Spans that do not nest (clock jitter) never give a negative part.
    pb_metrics_tick_split(500, 300, 400, 450, 470, p);
    CHECK(p[PB_METRICS_PART_HEATER] == 0 && p[PB_METRICS_PART_POLICY] == 0);
    CHECK(p[PB_METRICS_PART_SENSORS] == 400 && p[PB_METRICS_PART_OTHER] == 0);
    pb_metrics_tick_split(1, 2, 3, 4, 5, NULL);                    // no crash

    pb_metrics_tick_state_t st;
    memset(&st, 0, sizeof st);
    CHECK(!st.parts_valid);
    pb_metrics_tick_split(1000, 100, 700, 500, 300, p);
    pb_metrics_tick_add_parts(&st, p);
    pb_metrics_tick_add_parts(&st, p);
    pb_metrics_tick_add_parts(&st, NULL);
    CHECK(st.parts_valid && st.part_us[PB_METRICS_PART_SENSORS] == 600);

    // No part samples before the first record.
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.tick_parts_valid = false;
    CHECK(format(&s) > 0);
    CHECK(strstr(cap.data, "dragonbreath_control_tick_part_seconds_total{") == NULL);
    CHECK(strstr(cap.data, "# TYPE dragonbreath_control_tick_part_seconds_total counter\n") != NULL);
}

// Optional diagnostics: no sample (or no family) when the value is not known.
static void test_optional_diagnostics(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.prusa_valid = false;
    s.panics_valid = false;
    s.last_panic_valid = false;
    s.airflow_rise_permille = PB_METRICS_TEMP_UNKNOWN;
    s.airflow_cool_tau_ms = 0;
    CHECK(format(&s) > 0);
    const char *o = cap.data;
    CHECK(strstr(o, "prusalink") == NULL);
    CHECK(strstr(o, "\ndragonbreath_panics_total ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_last_panic_info{") == NULL);
    CHECK(strstr(o, "\ndragonbreath_airflow_rise_ratio ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_airflow_ptc_cooldown_seconds ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_airflow_rise_samples_total 3\n") != NULL);

    known_snapshot(&s);
    s.prusa_status_age_ms = UINT32_MAX;     // no status yet
    s.prusa_state = 1;
    s.airflow_rise_permille = -37;          // the outlet cooled: a negative ratio
    s.last_panic.bt_n = 0;                  // no frame pointers: no backtrace
    s.last_panic.task[0] = '\0';
    CHECK(format(&s) > 0);
    o = cap.data;
    CHECK(strstr(o, "\ndragonbreath_prusalink_state{state=\"connecting\"} 1\n") != NULL);
    CHECK(strstr(o, "\ndragonbreath_prusalink_status_age_seconds ") == NULL);
    CHECK(strstr(o, "\ndragonbreath_airflow_rise_ratio -0.037\n") != NULL);
    CHECK(strstr(o, "{task=\"\",kind=\"task_wdt\",") != NULL);
    CHECK(strstr(o, ",backtrace=\"\"} 1\n") != NULL);
}

static void test_tenths(void)
{
    CHECK(pb_metrics_tenths(36.24f) == 362);
    CHECK(pb_metrics_tenths(36.25f) == 363);     // 36.25 is exact in binary: half away from 0
    CHECK(pb_metrics_tenths(-5.25f) == -53);
    CHECK(pb_metrics_tenths(-0.04f) == 0);
    CHECK(pb_metrics_tenths(-0.06f) == -1);
    CHECK(pb_metrics_tenths(0.0f) == 0);
    CHECK(pb_metrics_tenths(105.0f) == 1050);
    CHECK(pb_metrics_tenths(NAN) == PB_METRICS_TEMP_UNKNOWN);
    CHECK(pb_metrics_tenths(INFINITY) == PB_METRICS_TEMP_UNKNOWN);
    CHECK(pb_metrics_tenths(-INFINITY) == PB_METRICS_TEMP_UNKNOWN);
    CHECK(pb_metrics_tenths(100001.0f) == PB_METRICS_TEMP_UNKNOWN);
    CHECK(pb_metrics_tenths(-100001.0f) == PB_METRICS_TEMP_UNKNOWN);
}

// Worst case on the device: all task slots used, 15-character names, 31-character
// version strings (the app descriptor fields are char[32]) and maximum values.
// The response streams, so this is for information (docs) only.
static void worst_case_snapshot(pb_metrics_snapshot_t *s)
{
    known_snapshot(s);
    s->chamber_dc = -2147483647;
    s->ptc_dc = -2147483647;
    s->target_dc = -2147483647;
    s->zone_target_dc = -2147483647;
    for (int i = 0; i < PB_METRICS_FAULT_CAUSES; i++) s->trips[i] = UINT32_MAX;
    s->panic_offs = s->ticks = s->ticks_late = UINT32_MAX;
    s->relay_on_ms = s->uptime_ms = UINT64_MAX;
    s->tick_last_us = s->tick_max_us = s->tick_interval_max_us = UINT32_MAX;
    s->heap_free = s->heap_min_free = s->heap_largest_block = UINT32_MAX;
    s->task_count = UINT16_MAX;
    s->n_tasks = 0;
    for (int i = 0; i < PB_METRICS_MAX_TASKS; i++) {
        char name[PB_METRICS_TASK_NAME_LEN + 1];
        snprintf(name, sizeof name, "abcdefghijklm%02d", i);
        CHECK(pb_metrics_add_task(s, name, UINT32_MAX, UINT64_MAX / 2));
    }
    s->boot_count = UINT32_MAX;
    s->version = "v1.2.3-45-gabcdef0-dirty-abcdef";
    s->idf_version = "v5.3.6-dirty-abcdefghijklmnopqr";
    s->rssi_dbm = -128;
    s->http_sockets = INT16_MAX;
    s->syslog_sent = s->syslog_dropped = s->syslog_send_errors = UINT32_MAX;
    s->syslog_queued = UINT32_MAX;
    for (int i = 0; i < PB_METRICS_TICK_BUCKETS; i++) s->tick_bucket[i] = UINT32_MAX;
    s->tick_sum_us = UINT64_MAX;
    for (int i = 0; i < PB_METRICS_TICK_PARTS; i++) s->tick_part_us[i] = UINT64_MAX;
    s->alloc_failures = s->alloc_failure_last_bytes = s->wifi_disconnects = UINT32_MAX;
    s->wifi_last_reason = UINT16_MAX;
    s->prusa_status_age_ms = UINT32_MAX - 1;
    s->prusa_polls = UINT32_MAX;
    for (int i = 0; i < PB_METRICS_PRUSA_FAIL_KINDS; i++) s->prusa_failures[i] = UINT32_MAX;
    s->wifi_channel = UINT8_MAX;
    memset(s->wifi_bssid, 0xff, sizeof s->wifi_bssid);
    s->panics = UINT32_MAX;
    memset(s->last_panic.task, 'T', sizeof s->last_panic.task - 1);
    memset(s->last_panic.reason, '"', sizeof s->last_panic.reason - 1);   // each one escaped
    s->last_panic.bt_n = PB_PANIC_BT_DEPTH;
    for (int i = 0; i < PB_PANIC_BT_DEPTH; i++) s->last_panic.bt[i] = UINT32_MAX;
    s->airflow_rise_permille = INT32_MIN + 1;
    s->airflow_rise_samples = s->airflow_cool_tau_ms = s->airflow_cool_samples = UINT32_MAX;
    s->foldback_cuts = UINT32_MAX;
    // Full tables, with names longer than the real ones (route patterns up to 32 characters).
    pb_metrics_http_init(&s->http);
    static char routes[PB_METRICS_HTTP_ROWS][40];
    for (int i = 0; i < PB_METRICS_HTTP_ROWS; i++) {
        snprintf(routes[i], sizeof routes[i], "/api/v3/a-long-route-pattern-%03d", i);
        CHECK(pb_metrics_http_record(&s->http, routes[i], "OPTIONS", 599, UINT32_MAX));
        s->http.rows[i].count = UINT32_MAX;
        s->http.rows[i].sum_us = UINT64_MAX;
        for (int b = 0; b < PB_METRICS_HTTP_BUCKETS; b++) s->http.rows[i].bucket[b] = UINT32_MAX / PB_METRICS_HTTP_BUCKETS;
    }
    pb_metrics_commands_init(&s->commands);
    static char cmds[PB_METRICS_COMMAND_ROWS][32];
    for (int i = 0; i < PB_METRICS_COMMAND_ROWS; i++) {
        snprintf(cmds[i], sizeof cmds[i], "a_long_command_name_%03d", i);
        CHECK(pb_metrics_commands_record(&s->commands, cmds[i], "a_long_error_code_name_x"));
        s->commands.rows[i].count = UINT32_MAX;
    }
}

static void test_worst_case_size(void)
{
    pb_metrics_snapshot_t s;
    worst_case_snapshot(&s);
    long n = format(&s);
    CHECK(n > 0 && (size_t)n == cap.len);
    printf("worst-case /metrics size: %ld bytes\n", n);
}

// A realistic device snapshot for the parse check.
static void dump(void)
{
    pb_metrics_snapshot_t s;
    known_snapshot(&s);
    s.chamber_dc = -52;
    s.ptc_dc = PB_METRICS_TEMP_UNKNOWN;
    s.ptc_status = 2;
    static const char *const names[] = {
        "IDLE", "Tmr Svc", "esp_timer", "sys_evt", "tiT", "wifi", "httpd",
        "pb_control", "pb_buttons", "pb_leds", "mdns", "dc_prusa", "db_sse",
        "db_sse", "evlog \"q\\",
    };
    s.n_tasks = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        CHECK(pb_metrics_add_task(&s, names[i], 1000 + (uint32_t)i, 1000000ull * i + 7));
    s.task_count = (uint16_t)(sizeof names / sizeof names[0]);
    s.version = "abc\"1";
    CHECK(format(&s) > 0);
    fputs(cap.data, stdout);
}

// The tables are full: a new series is dropped and counted, a known one still counts.
static void test_http_and_commands_tables(void)
{
    pb_metrics_http_t h;
    pb_metrics_http_init(&h);
    char route[PB_METRICS_HTTP_ROWS][16];
    for (int i = 0; i < PB_METRICS_HTTP_ROWS; i++) {
        snprintf(route[i], sizeof route[i], "/r%d", i);
        CHECK(pb_metrics_http_record(&h, route[i], "GET", 200, 1));
    }
    CHECK(!pb_metrics_http_record(&h, "/new", "GET", 200, 1));
    CHECK(h.dropped == 1);
    CHECK(pb_metrics_http_record(&h, "/r0", "GET", 200, 20000000));   // 20 s: only +Inf
    CHECK(h.rows[0].count == 2 && h.rows[0].bucket[0] == 1);
    for (int i = 1; i < PB_METRICS_HTTP_BUCKETS; i++) CHECK(h.rows[0].bucket[i] == 0);
    CHECK(pb_metrics_http_record(&h, "/r0", "GET", 404, 1) == false);   // a new series: full

    pb_metrics_commands_t c;
    pb_metrics_commands_init(&c);
    static char names[PB_METRICS_COMMAND_ROWS][16];
    for (int i = 0; i < PB_METRICS_COMMAND_ROWS; i++) {
        snprintf(names[i], sizeof names[i], "c%d", i);
        CHECK(pb_metrics_commands_record(&c, names[i], "ok"));
    }
    CHECK(pb_metrics_commands_record(&c, "c0", "ok") && c.rows[0].count == 2);
    CHECK(!pb_metrics_commands_record(&c, "new", "ok"));
    CHECK(c.dropped == 1);
}

// The status code from the first bytes that httpd sends.
static void test_http_status_line(void)
{
    CHECK(pb_metrics_http_status_line("HTTP/1.1 403 Forbidden\r\n", 24) == 403);
    CHECK(pb_metrics_http_status_line("HTTP/1.1 200 OK\r\n", 12) == 200);
    CHECK(pb_metrics_http_status_line("HTTP/1.1 20", 11) == 0);        // too short
    CHECK(pb_metrics_http_status_line("data: {}\n\n", 10) == 0);     // an SSE frame
    CHECK(pb_metrics_http_status_line("HTTP/1.1 2x0 OK", 15) == 0);
    CHECK(pb_metrics_http_status_line("HTTP/1.1 099 X", 14) == 0);     // not 100-599
    CHECK(pb_metrics_http_status_line(NULL, 0) == 0);
}

// Only the first status line on the socket of the request counts.
static void test_http_capture(void)
{
    const char ok[] = "HTTP/1.1 200 OK\r\n";
    const char conflict[] = "HTTP/1.1 409 Conflict\r\n";
    CHECK(pb_metrics_http_capture(0, 7, 7, conflict, sizeof conflict - 1, 24) == 409);
    CHECK(pb_metrics_http_capture(0, 7, 9, ok, sizeof ok - 1, 17) == 0);          // a stream task
    CHECK(pb_metrics_http_capture(409, 7, 7, ok, sizeof ok - 1, 17) == 409);      // the first counts
    CHECK(pb_metrics_http_capture(0, 7, 7, conflict, sizeof conflict - 1, -1) == 0);  // send failed
    CHECK(pb_metrics_http_capture(0, -1, 7, ok, sizeof ok - 1, 17) == 0);         // no request
    // The scenario of the review: a stream sends 200 while a command waits, then the command sends 409.
    uint16_t st = 0;
    st = pb_metrics_http_capture(st, 7, 9, ok, sizeof ok - 1, 17);
    st = pb_metrics_http_capture(st, 7, 7, conflict, sizeof conflict - 1, 24);
    CHECK(st == 409);
}

// A NULL name (a code out of range) counts as "unknown" and does not crash.
static void test_null_names(void)
{
    pb_metrics_commands_t c;
    pb_metrics_commands_init(&c);
    CHECK(pb_metrics_commands_record(&c, NULL, NULL));
    CHECK(strcmp(c.rows[0].command, "unknown") == 0 && strcmp(c.rows[0].result, "unknown") == 0);
    pb_metrics_http_t h;
    pb_metrics_http_init(&h);
    CHECK(pb_metrics_http_record(&h, NULL, NULL, 200, 1));
    CHECK(strcmp(h.rows[0].route, "unknown") == 0);
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--dump") == 0) {
        dump();
        return 0;
    }
    test_known_snapshot();
    test_chunk_sizes();
    test_sink_failure();
    test_negative_temperatures();
    test_unknown_values();
    test_syslog_off();
    test_task_families_optional();
    test_label_escaping();
    test_state_sets_and_ranges();
    test_add_task();
    test_tick_update();
    test_tick_histogram();
    test_tick_parts();
    test_optional_diagnostics();
    test_tenths();
    test_http_and_commands_tables();
    test_http_status_line();
    test_http_capture();
    test_null_names();
    test_worst_case_size();
    printf("pb_metrics_fmt host test: PASS\n");
    return 0;
}
