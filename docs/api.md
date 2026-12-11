# DragonBreath API

API v3 (`/api/v3`) is the control API of DragonBreath. [`api/openapi.yaml`](../api/openapi.yaml) is the contract: it has each route, each field and each code. This document tells the rules and the safety behavior. For the fields, read the OpenAPI document.

Roadmap R3 of [`ui-roadmap.md`](ui-roadmap.md) removed API v2 (`/api/v2`, `/settings`, `/api/v2/presets`). It also removed the old page of dragon-core `dc_ui` (`/classic`). The `/api/v1` routes of the dragon-core portal stay: provisioning, the firmware update, the logs and the factory reset. The OpenAPI document also lists them.

The device serves plain HTTP on the LAN. A token, a header and a cookie are clear text on the network. The device does not enable CORS.

## Rules

- The API sends codes, not English sentences. A client keeps the text for each code. The firmware sends only the codes of `api/openapi.yaml`, because the build generates the code tables from it.
- In one major version, changes only add. A breaking change goes into a new major version. CI compares the document with the document of the last release tag (`oasdiff breaking`).
- The build generates the `/api/v3` route table from the document (`tools/gen_api_v3.py`). `tests/check_openapi_routes.py` compares the `/api/v1` routes of the source with the document.
- The state document is the source of truth, not the intent that a client remembers. `GET /api/v3/state`, each event of `GET /api/v3/events` and the response of each command have the same document.
- A read never changes the device state.
- A path under `/api` that no route has gets 404 `{"error":"not_found"}`, for GET, POST, PUT, PATCH and DELETE. This includes the paths of the removed API v2, for example `/api/v2/status`. If `read_auth` is on, a GET with no credential gets 403 or 429 first, as on each product route. The other unknown GET paths get the page, because the page is also the captive portal of the setup access point.

## Authentication

### The control header

Each write checks the header `X-DragonBreath-Auth`. A cross-origin HTML form cannot set a custom header, so the header is also the CSRF gate.

- **No control token set (default build):** a non-empty header passes. This is a CSRF gate, not authentication.
- **Control token set:** the header must equal the token. The device compares in constant time. A new token has 1-64 printable ASCII characters (0x21-0x7E), with no spaces. Set or clear it with `POST /api/v3/token`. Each token change ends all sessions.
- **Bearer token:** `Authorization: Bearer TOKEN` passes as the token, for a client that cannot set a custom header (Prometheus).
- **`CONFIG_DB_REQUIRE_CONTROL_TOKEN=y` and no token set:** each check fails with 403 `token_required`, except for one case. If the request arrived on the setup AP address and the Wi-Fi station is not associated, a non-empty header passes. Then a setup AP client can set the first token with `POST /api/v3/token` or the setup form field `ctl_token`. This build refuses to clear a token (400 `token_required`).
- **`CONFIG_DB_AUTH_LOCKOUT=y`:** after `CONFIG_DB_AUTH_LOCKOUT_MAX_FAILS` wrong tokens (default 10) in `CONFIG_DB_AUTH_LOCKOUT_WINDOW_S` (default 60 s), each check fails for `CONFIG_DB_AUTH_LOCKOUT_DURATION_S` (default 60 s). The window starts at the first wrong token. The correct token also fails during a lockout. A missing header does not count as a wrong token.

### Sessions

`POST /api/v3/session` with the token starts a session. The response sets the cookie `db_session` (`HttpOnly`, `SameSite=Strict`, `Path=/`). If a TLS proxy sends `X-Forwarded-Proto: https`, the cookie is also `Secure`. The build option `DB_SESSION_COOKIE_SECURE` also sets `Secure`. The device keeps at most 4 sessions in RAM. A fifth session ends the oldest. A reboot or a token change ends all sessions. A write with a session also needs the header `X-DragonBreath-Auth` with any value. `GET /api/v3/session` tells three values: a token is set, a token is required, and the request has a live session. `DELETE /api/v3/session` ends the session.

### Reads and `read_auth`

The reads of `/api/v3` and `/metrics` are open on the LAN by default. If the setting `read_auth` is on and a token is set, each read of a product route needs a session or the token. Else the read gets 403 `auth_failed` or 429 `auth_locked`. The dragon-core portal pages and the `/api/v1` reads are not covered.

### The portal routes

The `/api/v1` routes of dragon-core `dc_portal` use a callback that returns only true or false. For each failure kind, also a lockout, they return 403 with the English message `authorization required`. `GET /api/v1/provisioning`, `POST /api/v1/provisioning/wifi` and `POST /api/v1/provisioning/scan` are open while the device is in the setup portal. A new device has no token, so this is by design. In station mode, and after a late Wi-Fi join, they check the header.

### Errors of the checks

A failed check gives 403 `auth_failed`, 403 `token_required` or 429 `auth_locked`. After the error, the device closes the connection.

**The lockout is a denial-of-service lever.** Each host that can reach the API can send wrong tokens: other LAN hosts, and hosts on other VLANs that can route to the device. During a lockout, OTA, settings and all HTTP controllers get errors. A heat run continues to its device deadline. "Turn off" over HTTP also fails during the lockout. The front-panel buttons continue to operate.

## Commands

`POST /api/v3/command` takes a `request_id`, the `actor` (`kind` is `web` or `klipper`, `id` has at most 31 characters), the `expected_revision` and one command. The commands are `off`, `heat`, `dry`, `auto`, `fan_only` and `clear_fault`. The fields are in `CommandRequest` of `api/openapi.yaml`.

- `off` and `fan_only` need no revision. A missing or old revision never blocks them: they stop the heat. `off` ends each mode, also a Dry run and fan only.
- `heat`, `dry`, `auto` and `clear_fault` need `expected_revision`. If the state changed since that revision, the device refuses with 409 `revision_conflict`. Thus a command never acts on a state that the client did not see.
- The device keeps a small replay cache of the responses, with the key `(actor.id, request_id)`. A retry gets the first response again while the state revision is the same. After a change, the retry gets 409 `revision_conflict`. `off` and `fan_only` are not in the cache: they are safe and idempotent, so each request runs again.
- The response of a command has the `request_id` and the new state. An error has the `error` code, the `request_id` and the state.
- `fan_only` is a mode, as `fan_only` of a Home Assistant climate entity. The blower runs and the heater does not heat. It ends the current mode, as each mode command does. It has no deadline and does not survive a reboot. It is accepted also with a latched fault, because it has no heat path. As each mode that is not `off`, fan only blocks a restart, an update and a factory reset: send `off` first. The automatic stop of the Klipper MQTT link (the link drops, the printer powers off) ends only heat, and fan only continues.
- `status.action` is `heating` or `holding` from the controller (`pb_heater`), not from a band of a sensor. `heating`: the controller drives the element now. `holding`: the controller keeps the element off, because the regulation temperature is at the target. `heater.regulation` gives that temperature and its source: the chamber sensor of the heater, or the chamber value of the printer in AUTO. A foldback cut does not change the action: `heater.constraint` tells it.
- No command stops the cool-down after heat. The blower runs until both sensors are below `cool_release_c`. During the cool-down, `fan_only` and `off` change the mode, and the blower keeps running. Then `status.action` is `cooling_down` and `fan.reason` is `cooling_down`. The device does not refuse these commands, because the result is safe and the state tells the truth.

## Safety

- Each `heat` and `dry` run ends at a device deadline: `hours` is 1-24 for `heat` and 1-12 for `dry`. If the client stops, the run continues to its deadline. A heat run that replaced AUTO goes back to AUTO at the end. The end is not a fault. `run.remaining_s` of the state tells the time to the end.
- v3 has no lease and no heartbeat (D21 of [`ui-roadmap.md`](ui-roadmap.md)). `pb_policy` keeps its lease code (`pb_policy_lease_t`) and its host tests, for a later v3 lease. A heat run of v3 has a device deadline, so the comms watchdog (`comms_timeout_s`) does not apply to it. The watchdog still stops a lease of Home Assistant or Klipper MQTT.
- A safety trip latches the heater off. `safety.fault_latched` and `safety.code` of the state tell it. A latch persists over a reboot, except panic-off. Commands that start heat get 409 `fault_latched` until `clear_fault`. An inhibit gives 409 `inhibited`, and only a reboot after a fix ends it.
- The fixed 105 °C PTC cutoff and 85 °C chamber cutoff are not settings. `PATCH /api/v3/settings` checks each field against its limits. One bad field changes nothing.
- The device refuses `POST /api/v3/device/restart`, `/boot-inactive` and `/factory-reset` with 409 `heater_active` while a mode is not Off or the relay is on. If the rollback can lose a latch, `boot-inactive` also refuses with 409 `fault_latched`. A factory reset needs `{"confirm":"factory-reset"}` and restarts only after the erase and the commit. On success, the device sends 202 and restarts after 1.2 s.
- The local chamber NTC and PTC are the safety sensors. A printer chamber sensor is only an input of AUTO regulation (`docs/SAFETY.md`).

## The event stream

`GET /api/v3/events` sends Server-Sent Events. A `state` event (with the revision as its `id`) comes at each revision change, and a `telemetry` event each 2 s. The data of each event is the state document. The device holds at most two streams. A third stream gets 503 `busy`.

## Bambu discovery

The Bambu LAN section of the setup page finds printers on the LAN. Since R3, these routes are in v3:

- `POST /api/v3/bambu/scan` starts a one-shot LAN scan. It checks the control header. The response is `{"scanning": true}` or `{"scanning": false}`.
- `GET /api/v3/bambu/discovered` gives the printers of the last scan: `{"scanning": bool, "printers": [{"host", "serial", "model", "name", "age_s"}]}`.

The product setup schema of `GET /api/v1/provisioning` names these two routes.

## Request bodies

If the device answers before it reads the whole request body, it closes the connection after the answer. Examples are `auth_failed` and a body that is too large. A body read stops after 3 receive timeouts in a row with no data, or after 10 s in total.

## Prometheus metrics

`GET /metrics` returns the device telemetry in the Prometheus text format 0.0.4 (`Content-Type: text/plain; version=0.0.4`). The route is open and read-only, like `GET /api/v3/state`. If the setting `read_auth` is on, a scrape needs the bearer token. A scrape does not change device state. Prometheus or VictoriaMetrics can scrape the device directly. Use an interval of 15–30 s.

How the device builds the response:

- It copies the policy snapshot once (the same lock as `/api/v3/state`), then reads the other counters with short critical sections.
- A pure writer (`components/pb_metrics`) formats the text with integer math only. It uses no `%f`, no cJSON and no allocation of its own.
- The writer streams the text through a 1 KB buffer on the HTTP task stack. The response uses chunked transfer encoding. A typical response is 12–14 KB. The worst case (24 task names, maximum values) is approximately 18 KB.
- The snapshot (about 1.3 KB) and the task list are on the heap only while the request runs.
- If the snapshot allocation fails, the response is HTTP 500. If the client closes the connection during the response, the device stops the response.

Rules:

- Temperatures are in °C with one decimal (tenths of a degree).
- If a sensor status is not `ok`, the temperature sample is not in the response. There is no `NaN`. `dragonbreath_sensor_status` tells the cause.
- If a value is not known (no filament zone, no Wi-Fi link), the sample is not in the response. The `# HELP` and `# TYPE` lines are always there.
- Counters (`_total`) start at 0 at each boot, except `dragonbreath_boots_total`.
- A state set (mode, sensor status) has one sample for each state. The current state is 1, the other states are 0.

| Metric | Type | Labels | Meaning |
|---|---|---|---|
| `dragonbreath_temperature_celsius` | gauge | `sensor` = `chamber`, `ptc` | Smoothed, calibrated temperature. |
| `dragonbreath_sensor_status` | gauge | `sensor`; `status` = `ok`, `short`, `open`, `uninit` | Thermistor status (state set). |
| `dragonbreath_heater_demand` | gauge | | 1 if a target is armed and no fault is latched. |
| `dragonbreath_heater_relay_on` | gauge | | 1 if the SSR output is on. |
| `dragonbreath_fan_percent` | gauge | | Effective blower level. |
| `dragonbreath_mode` | gauge | `mode` = `off`, `auto`, `heat`, `dry`, `fan_only` | Control mode (state set). The labels are the mode codes of API v3. |
| `dragonbreath_action` | gauge | `action` = the `Action` codes of `api/openapi.yaml` | What the heater does now (state set). The same value as `status.action` of the v3 state. |
| `dragonbreath_heat_reason` | gauge | `reason` = the `HeatReason` codes of `api/openapi.yaml` | Why the heater does not heat (state set). All samples are 0 while it heats. |
| `dragonbreath_target_celsius` | gauge | | Effective heater target. 0 when off. |
| `dragonbreath_zone_target_celsius` | gauge | | Filament-zone target from the control source. No sample if no zone is known. |
| `dragonbreath_regulation_temperature_celsius` | gauge | `source` = `chamber_sensor`, `printer` | The temperature that the controller regulates on. The same value as `heater.regulation` of the v3 state. No sample if it is unknown. |
| `dragonbreath_fault_latched` | gauge | | 1 if a safety fault or an inhibit is latched. |
| `dragonbreath_fault` | gauge | `cause` = `none`, `ptc_overtemp`, `chamber_overtemp`, `chamber_sensor`, `ptc_sensor`, `link_lost`, `panic_off`, `inhibited`, `emergency`, `nvs_unreadable`, `heater_no_rise`, `sensor_roles` | Cause of the latch (state set). `none` is 1 if no fault is latched. |
| `dragonbreath_heater_inhibited` | gauge | | 1 if heat is inhibited until reboot. |
| `dragonbreath_source_connected` | gauge | | 1 if the control-source link is up. |
| `dragonbreath_safety_trips_total` | counter | `cause` = `ptc_overtemp`, `chamber_overtemp`, `chamber_sensor`, `ptc_sensor`, `link_lost`, `inhibited`, `emergency`, `heater_no_rise`, `sensor_roles` | Trips since boot. Each cause counts once in a latch episode, also if the latch was already active. A fault clear starts a new episode. The boot restore of a persisted latch does not count. |
| `dragonbreath_panic_offs_total` | counter | | Front-panel panic-off requests since boot. |
| `dragonbreath_relay_on_seconds_total` | counter | | SSR on-time since boot. |
| `dragonbreath_control_ticks_total` | counter | | Control-loop iterations since boot (periodic and wake-up). |
| `dragonbreath_control_ticks_late_total` | counter | | Periodic ticks that started more than 250 ms after the scheduled time. |
| `dragonbreath_control_tick_duration_seconds` | gauge | | Duration of the last control tick (1 µs resolution). |
| `dragonbreath_control_tick_duration_max_seconds` | gauge | | Longest control tick since boot. |
| `dragonbreath_control_tick_interval_max_seconds` | gauge | | Longest time between the starts of two ticks since boot. The period is 0.5 s. |
| `dragonbreath_control_tick_seconds` | histogram | `le` = `0.0005`, `0.001`, `0.002`, `0.005`, `0.01`, `0.02`, `0.05`, `0.1`, `+Inf` | Duration of each control tick since boot. `_count` is the tick count. |
| `dragonbreath_control_tick_part_seconds_total` | counter | `part` = `source`, `sensors`, `policy`, `heater`, `other` | Time in each part of the control tick since boot. No sample before the first tick. |
| `dragonbreath_heap_free_bytes` | gauge | | Free heap. |
| `dragonbreath_heap_minimum_free_bytes` | gauge | | Lowest free heap since boot. |
| `dragonbreath_heap_largest_free_block_bytes` | gauge | | Largest free heap block (8-bit capable). |
| `dragonbreath_heap_alloc_failures_total` | counter | | Heap allocations that failed since boot (`heap_caps_register_failed_alloc_callback`). |
| `dragonbreath_heap_alloc_failure_last_bytes` | gauge | | Size of the last allocation that failed. 0 if none. |
| `dragonbreath_tasks` | gauge | | Number of FreeRTOS tasks. |
| `dragonbreath_task_instances` | gauge | `task` | Number of tasks with this name. |
| `dragonbreath_task_stack_free_minimum_bytes` | gauge | `task` | Stack high-water mark: the least free stack since start. The minimum of the tasks with this name. |
| `dragonbreath_task_cpu_seconds_total` | counter | `task` | CPU time from the FreeRTOS run-time stats. The sum of the tasks with this name. |
| `dragonbreath_uptime_seconds` | gauge | | Time since boot. |
| `dragonbreath_boots_total` | counter | | Boot count in NVS. It increments once at each boot. A factory reset or the Power + Auto reset sets it to 0. No sample if the NVS write failed. |
| `dragonbreath_reset_reason_info` | gauge | `reason` | `esp_reset_reason()` of this boot (the codes of `boot.reset_reason` in `/api/v3/state`). Always 1. |
| `dragonbreath_build_info` | gauge | `version`, `idf_version` | Firmware and ESP-IDF version. Always 1. |
| `dragonbreath_wifi_rssi_dbm` | gauge | | RSSI of the station link. No sample if not connected. |
| `dragonbreath_wifi_ap_info` | gauge | `bssid`, `channel` | The AP of the station link: its BSSID (lower-case hex with colons) and its primary channel. Always 1. No sample if not connected. A new `bssid` shows a join to another AP. |
| `dragonbreath_wifi_disconnects_total` | counter | | Wi-Fi station disconnect events since boot. Each failed connect attempt also counts. |
| `dragonbreath_wifi_last_disconnect_reason` | gauge | | `wifi_err_reason_t` of the last disconnect (for example 201 = no AP found). 0 if none. |
| `dragonbreath_prusalink_state` | gauge | `state` = `disabled`, `connecting`, `online`, `auth_failed`, `offline` | PrusaLink client state (state set). Only if PrusaLink is the control source. |
| `dragonbreath_prusalink_status_age_seconds` | gauge | | Age of the last complete PrusaLink status. Only with PrusaLink. No sample before the first status. |
| `dragonbreath_prusalink_polls_total` | counter | | PrusaLink status polls since boot, also the failed ones. Only with PrusaLink. The poll is each 5 s. While the connect fails, the delay doubles up to 30 s. |
| `dragonbreath_prusalink_poll_failures_total` | counter | `reason` = `connect`, `response`, `http_status`, `auth`, `body` | Failed PrusaLink status polls since boot. Only with PrusaLink. `connect`: no TCP connection (the printer is off, or the link failed). `response`: no HTTP response header in time. `http_status`: a status other than 200 and 401. `auth`: 401, a wrong or missing password (`X-Api-Key`). `body`: a 200 with no valid status JSON. The log has one line when a failure starts or changes and one each 10 min while it continues, so this counter is the full count. |
| `dragonbreath_panics_total` | counter | | Panics found at boot, kept in NVS (like `boots_total`). No sample if NVS failed. |
| `dragonbreath_last_panic_info` | gauge | `task`, `kind`, `pc`, `ra`, `mcause`, `reason`, `backtrace` | The last panic breadcrumb. Always 1. No sample if there is none. |
| `dragonbreath_airflow_rise_ratio` | gauge | | Report-only. Outlet (chamber NTC) rise divided by the PTC rise over the first 45 s of relay on-time after the last heat start. No sample before the first. |
| `dragonbreath_airflow_rise_samples_total` | counter | | Report-only. Rise ratio samples since boot. |
| `dragonbreath_airflow_ptc_cooldown_seconds` | gauge | | Report-only. Last PTC cooldown time constant with the fan on. No sample before the first. |
| `dragonbreath_airflow_ptc_cooldown_samples_total` | counter | | Report-only. Cooldown samples since boot. |
| `dragonbreath_heater_foldback_cuts_total` | counter | | Element foldback cuts since boot (one for each foldback cycle). |
| `dragonbreath_http_open_sockets` | gauge | | Open client sockets of the HTTP server (`httpd_get_client_list`). |
| `http_server_request_duration_seconds` | histogram | `http_route` (the registered pattern), `http_request_method`, `http_response_status_code`, or `error_type` = `no_response` | Duration of each request of a route, from the start of the handler to the end of the response. The OpenTelemetry name and labels. Six buckets from 5 ms to 10 s. For an event stream, the duration is the time to the handoff to its task. `url.scheme` is always `http`, so it is left out. The routes of dragon-core are in it too: `/`, `/setup`, `/console`, the `/api/v1` routes, the firmware upload `/update`, and the catch-all `/*` (the page at each other path and the captive portal). A request that restarts the device is not counted: a successful firmware upload, Wi-Fi setup, access point setup or factory reset. A request that matches no route (httpd sends its own 404 or 405) is not in it. |
| `dragonbreath_commands_total` | counter | `command`, `result` = `ok` or an API v3 error code | API v3 commands since boot. `command` is `unknown` if the body did not parse. A refused auth check is a 403 or 429 in `http_server_request_duration_seconds`. |
| `dragonbreath_metrics_series_dropped_total` | counter | `metric` | Samples that a full series table dropped since boot (64 series of the histogram, 48 of the commands). |
| `dragonbreath_syslog_enabled` | gauge | | 1 if the device sends its log to a syslog server (`sl_host` is set and `dc_syslog` started). |
| `dragonbreath_syslog_sent_total` | counter | | Syslog datagrams that `sendto()` accepted. UDP has no acknowledgement, so the server can receive fewer. |
| `dragonbreath_syslog_dropped_total` | counter | | Log lines dropped because the syslog queue (16 lines) was full, for example during a burst of log lines or while the station has no address. |
| `dragonbreath_syslog_send_errors_total` | counter | | Failed `sendto()` calls and failed server address lookups. |
| `dragonbreath_syslog_queue_lines` | gauge | | Log lines in the syslog queue now. |
| `dragonbreath_time_synced` | gauge | | 1 after the first SNTP sync. It stays 1 until reboot. The wall clock gives only log timestamps. |

Syslog metrics: if syslog is off, the syslog samples are 0. The stack of the sender task is in `dragonbreath_task_stack_free_minimum_bytes{task="dc_syslog"}`.

Control-tick timing: the control task records the start and the end of each loop with `esp_timer_get_time()`. If a periodic tick starts more than 250 ms (half a period) after its scheduled time, it is late. A wake-up by a notification (an accepted command or a panic-off) is not a scheduled tick, so it is never late. If `dragonbreath_control_ticks_late_total` increases, or the maximum interval is much more than 500 ms, other work delays the control loop.

Tick parts: `source` is the read of the control source before `pb_policy_tick()` (this includes the MQTT publish of Klipper-over-MQTT and Home Assistant). `sensors` is the two thermistor reads in `pb_heater_tick()`. `heater` is the rest of `pb_heater_tick()`. `policy` is `pb_policy_tick()` without `pb_heater_tick()`. `other` is the rest: the watchdog feed, the status sample and the metrics. The share of a part:

```promql
rate(dragonbreath_control_tick_part_seconds_total[5m])
  / ignoring(part) group_left rate(dragonbreath_control_tick_seconds_sum[5m])
histogram_quantile(0.99, rate(dragonbreath_control_tick_seconds_bucket[1h]))
```

Panic breadcrumb: at a panic, the firmware writes a record to RTC no-init RAM, with a magic number and a CRC. The record has the task name, the PC, the RA, the cause and a short reason (for example the `abort()` details). The panic output and the reboot do not change. At the next boot, the firmware logs the record (`pb_metrics: last panic: task=...`) and increments the NVS counter. The record stays until the next panic or a power cycle, so a later soft reset shows it again, but does not count it again. `pc` and `ra` are code addresses: use `riscv32-esp-elf-addr2line -e dragonbreath.elf ADDR` with the ELF of the same build. `backtrace` is empty unless the build uses frame pointers (`CONFIG_ESP_SYSTEM_USE_FRAME_POINTER`, ESP-IDF v6). Without frame pointers, a frame walk on RISC-V is not safe, so the record has the PC and the RA only.

Airflow signs (report-only, no limits yet): the values are for a baseline from the first good heats. A stalled or slow fan gives a lower rise ratio and a longer cooldown time. At a heat start (a target is armed and both sensors are ok), the rise window starts. If the relay goes off with the fan on and the PTC is 15 °C or more above the chamber, a cooldown starts. If the excess falls to 1/e (36.8 %), the cooldown ends. If the relay goes on again first, there is no sample. Foldback cycles for each hour:

```promql
increase(dragonbreath_heater_foldback_cuts_total[1h])
```

PrusaLink: dragon-core `dc_prusa` does not report the poll time, the errors or the timeouts. The device exports the client state and the status age. A status age much more than the poll period shows failed polls.

Per-task metrics: the `task` label is the FreeRTOS task name. Tasks with the same name (for example two `db_sse` streams) share one series. The response holds a maximum of 24 task names. `dragonbreath_tasks` gives the full count. If the firmware has no FreeRTOS trace facility, the task families are not in the response. Without the run-time stats, the CPU family is not there. The CPU share of a task is the rate of its CPU time:

```promql
rate(dragonbreath_task_cpu_seconds_total[5m])
```

The single core gives a sum of 1 for all tasks (`IDLE` is the free CPU time). If a task stops, its series stops. If one of two tasks with the same name stops, the CPU counter of that name decreases. `rate()` sees this as a counter reset.

Example scrape settings (Prometheus, or VictoriaMetrics `vmagent` and single-node `-promscrape.config`):

```yaml
scrape_configs:
  - job_name: dragonbreath
    scrape_interval: 15s
    scrape_timeout: 5s
    metrics_path: /metrics
    static_configs:
      - targets: ["dragonbreath.local:80"]   # a static DHCP address is more reliable
        labels:
          device: chamber-heater
```

Example alerts (PromQL):

```promql
increase(dragonbreath_control_ticks_late_total[10m]) > 0
dragonbreath_fault_latched == 1
dragonbreath_reset_reason_info{reason=~"panic|int_wdt|task_wdt|wdt|brownout"}
min(dragonbreath_task_stack_free_minimum_bytes) < 512
increase(dragonbreath_syslog_dropped_total[10m]) > 0
dragonbreath_syslog_enabled == 1 and dragonbreath_time_synced == 0
increase(dragonbreath_panics_total[1d]) > 0
increase(dragonbreath_heap_alloc_failures_total[1h]) > 0
```


## Syslog and NTP

Syslog and NTP settings. They are fields of the product setup schema of `dc_portal`, in the section "Syslog and time" of `GET /api/v1/provisioning` (`product_setup`). To change them, send `POST /api/v1/provisioning/product` with the body `{"values":{"sl_host":"alloy.lan","sl_port":514,"ntp_host":"ntp.lan"}}` (auth-gated, each field optional):
- `sl_host`: the syslog server, a host name or an IPv4 address (63 characters maximum). `""` (the default) turns syslog off.
- `sl_port`: the UDP port of the syslog server, 1–65535 (default 514). An empty string keeps the saved port.
- `ntp_host`: an NTP server, a host name or an IPv4 address. If it is set, SNTP uses only this server. `""` (the default) means the NTP server from DHCP (option 42).

The device checks the fields before it saves any field. A host name has labels of letters, digits and hyphens, separated by dots. The device reads a text of only numbers as an address (`1.2.3` is 1.2.0.3). If all labels are numbers, the field must have 4 decimal octets 0–255 without leading zeros. If a field is not valid, the response is HTTP 400 and names the field. The values are in NVS (`app_nvs`: `sl_host`, `sl_port`, `ntp_host`). They apply after a restart. A factory reset erases them.

If `sl_host` is set, the device sends its ESP-IDF log as RFC 5424 syslog over UDP: APP-NAME `dragonbreath`, HOSTNAME the device host name, PROCID the log tag, and the structured data `[dc@32473 seq="N" up="MS"]` (sequence number and uptime in ms). A gap in `seq` shows dropped lines. If `sl_host` or `ntp_host` is set, SNTP runs. The wall clock gives only the syslog TIMESTAMP. Before the first sync, TIMESTAMP is `-`. Nothing that is related to safety or control uses the wall clock. The device does not combine `ntp_host` with the DHCP server: a DHCP reply with option 42 replaces all SNTP servers. Syslog starts after the HTTP server. If the device is in the setup portal (no station in this boot), syslog does not start.

