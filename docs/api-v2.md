# DragonBreath API v2

API v2 is the sole device control contract. It replaces the alpha `/status`,
`/target`, `/heartbeat`, and `/reset` routes; clients must not probe for or fall
back to those routes.

All bodies are JSON. Read-only routes are open on the trusted LAN. The routes in
"Checked routes" below require `X-DragonBreath-Auth`. The device does not enable CORS.

## Authentication

### Checked routes

These routes check the `X-DragonBreath-Auth` header:

- API v2 (`pb_httpd`): `POST /api/v2/command`, `/api/v2/heartbeat`,
  `/api/v2/token`, `/api/v2/calibration`, `/api/v2/zones`,
  `/api/v2/heater_method`, `/api/v2/restart`, `/api/v2/boot-inactive`,
  `/api/v2/factory-reset`, `POST /settings` and `GET /api/v2/console`.
- Product routes (`db_portal`): `POST /api/v2/presets` and
  `POST /api/v2/bambu/scan`.
- Shared portal routes (dragon-core `dc_portal`): `POST /api/v1/provisioning/ap`,
  `POST /api/v1/provisioning/product`, `GET /api/v1/system/logs`,
  `GET /api/v1/system/console`, `POST /api/v1/system/update`, `POST /update` and
  `POST /api/v1/system/reset`.

These routes do **not** check the header:

- `GET /api/v1/provisioning`, `POST /api/v1/provisioning/wifi` and
  `POST /api/v1/provisioning/scan` (a Wi-Fi scan): they are open while the
  device is in the setup portal. If the device has no saved Wi-Fi credentials,
  or if the join at boot fails, the device starts in the setup portal. This is by design: a
  new device has no token. In station mode, they check the header. After a late Wi-Fi join,
  they also check the header.
- All other `GET` routes: the pages, `/api/v2/info`, `/state`, `/events`, `/health`,
  `/logs`, `/calibration`, `/zones`, `/heater_method`, `/presets`,
  `/bambu/discovered`, `/km-config` and `/diag`.

### Rules

- **No control token set (default build):** a non-empty header passes. This is a
  CSRF gate, not authentication.
- **Control token set:** the header must equal the token. The device compares in
  constant time. Else it returns HTTP 403 `auth_failed`. A new token must have 1-64
  printable ASCII characters (0x21-0x7E), with no spaces.
- **`CONFIG_DB_REQUIRE_CONTROL_TOKEN=y` and no token set:** the device returns HTTP 403
  `token_required`, except for one case. If the request arrived on the setup AP
  address and the Wi-Fi station is not associated, a non-empty header passes. Then a setup AP client can set the first token with
  `POST /api/v2/token` or the setup form field `ctl_token`. In this build,
  `POST /api/v2/token` refuses to clear a token (HTTP 400 `token_required`).
- **`CONFIG_DB_AUTH_LOCKOUT=y`:** after `CONFIG_DB_AUTH_LOCKOUT_MAX_FAILS` wrong
  tokens (default 10) in `CONFIG_DB_AUTH_LOCKOUT_WINDOW_S` (default 60 s), every
  check fails for `CONFIG_DB_AUTH_LOCKOUT_DURATION_S` (default 60 s). The window
  starts at the first wrong token. The correct token also fails during a lockout.
  A missing header does not count as a wrong token.

### Error responses

- The API v2 and product routes return HTTP 403 `auth_failed`, HTTP 403
  `token_required` or HTTP 429 `auth_locked`.
  After the error, the device closes the connection. It does not read the
  request body.
- The shared portal routes use a callback that returns only true or false. For
  each failure kind, also a lockout, they return HTTP 403 `authorization required`.
- On an HTTP 403, the setup and settings pages of the dashboard forget the stored
  token and ask for it again. Other dashboard controls (for example presets, zones
  and commands) show only an error.

**The lockout is a denial-of-service lever.** Each host that can reach the API can
send wrong tokens: other LAN hosts, and hosts on other VLANs that can route to the
device. During a lockout, OTA, settings and all HTTP controllers (for example the Klipper
helper) get errors. A remote heat lease then expires, and the
heater fails safe to OFF. The front-panel buttons continue to operate.

## Read-only routes

- `GET /api/v2/info` — API version, stable device ID, per-boot ID, firmware,
  capabilities, `rref_kohm` (the resolved thermistor reference resistor — 82 on
  V1.0.1, 33 on V1.0 — read once at boot from the strap), and `inactive_slot`
  (`{project, version, label}` of the other OTA slot, or `null` if empty/unreadable
  — powers the "boot inactive slot" revert/rollback action).
- `GET /api/v2/state` — full authoritative snapshot. Reading never refreshes a
  lease or otherwise changes device state.
- `GET /api/v2/events` — Server-Sent Events. A `state` event is sent on connect
  and when `state_revision` changes. A full `telemetry` snapshot is sent every
  two seconds between transitions. At most two streams are held concurrently.
- `GET /api/v2/health` — uptime, heap, Wi-Fi RSSI/channel and SSE client count.
- `GET /metrics`: Prometheus text format 0.0.4 (not versioned). See
  [Prometheus metrics](#prometheus-metrics).
- `GET /api/v2/logs` — the in-memory event ring (newest first) as
  `{"api_version":2,"count":N,"entries":[{"ms":<millis since boot>,"text":"…"}]}`.
  Open (read-only, no side effects).
- `GET /api/v2/console` — **auth-gated** (`X-DragonBreath-Auth`) `text/plain` snapshot
  of the firmware `ESP_LOGx` byte ring (boot log included), backing the `/console`
  page. The one GET that requires the header: raw logs are chatty and not
  world-readable. No side effects.

`GET /api/v2/info` also returns `project` (the running app's project name —
`dragonbreath`, or `panda_breath` on a reverted slot). The **configured control
source** is reported on `/api/v2/state` (`environment.control_source`), not here.

`GET /api/v2/info` additionally returns a `ui` object —
`{"schema":1,"product":"dragonbreath","display_name":"DragonBreath"}` — that lets
the shared `dc_ui` single-page dashboard (vendored from dragon-core) identify the
product and adapt its capability gating. It is additive; firmware that predates it
is handled by the SPA's compatibility fallback.

The complete snapshot, not locally remembered intent, is the source of truth:

```json
{
  "api_version": 2,
  "device_id": "dragonbreath-a1b2c3",
  "boot_id": "4f7f00004f7f00004f7f00004f7f0000",
  "firmware": "0.3.0",
  "reset_reason": "poweron",
  "state_revision": 12,
  "mode": "power_on",
  "source": "klipper",
  "target": {
    "requested_c": 45.0,
    "effective_c": 45.0,
    "maximum_c": 70.0,
    "source": "manual",
    "follow": null
  },
  "config": {
    "max": 70.0,
    "max_abs": 70.0,
    "comms_ms": 300000
  },
  "heater": {
    "demand": true,
    "output": true,
    "commanded_duty": 0.700,
    "approach_limit": 0.700,
    "constraint": "approach_limit",
    "method": "bangbang"
  },
  "fan": {
    "requested_percent": 100,
    "effective_percent": 100,
    "reason": "heater"
  },
  "sensors": {
    "chamber": {"temperature_c": 36.2, "status": "ok"},
    "ptc": {"temperature_c": 73.1, "status": "ok"}
  },
  "environment": {
    "control_source": "bambu",
    "bambu_printing": true,
    "bambu_filament": "ASA",
    "printer_chamber_temperature_c": 42.3,
    "printer_chamber_age_ms": 380,
    "moonraker_connected": true,
    "bed_temperature_c": 100.0,
    "bed_target_c": 100.0,
    "auto_engaged": false,
    "auto_filtering": false,
    "auto_bed_threshold_c": 0.0
  },
  "drying": {"active": false, "remaining_seconds": 0},
  "power_on": {"remaining_seconds": 0},
  "params": {
    "manual_target_c": 50.0,
    "auto_target_c": 60.0,
    "auto_bed_threshold_c": 100.0,
    "dry_target_c": 60.0,
    "dry_hours": 12,
    "filter_temp_c": 30.0,
    "filter_auto_enable": true,
    "auto_follow_bed": false,
    "follow_min_c": 40,
    "follow_max_c": 70,
    "follow_above_max": "clamp",
    "boot_mode": "off"
  },
  "control": {
    "lease": {
      "active": true,
      "owner": "u1-klippy",
      "expires_in_ms": 299500
    }
  },
  "first_heat": {
    "state": "pass",
    "ptc_rise_c": 22.0,
    "ch_rise_c": 2.2,
    "on_ms": 12000,
    "stored": "pass",
    "stock_hint": "none",
    "restarts": 0,
    "skipped": 0,
    "uncertain_streak": 0,
    "enforced": true,
    "advice": null
  },
  "safety": {
    "fault_latched": false,
    "inhibited": false,
    "reason": null
  }
}
```

`first_heat` reports the first-heat check (see `docs/SAFETY.md`). `state` is the
state of this session: `idle`, `armed`, `eval`, `pass`, `wrong_roles`, `no_rise`
or `uncertain`. `uncertain` means that both channels rose by similar amounts. It
reports only and does not latch. The next heat runs the check again.
In `armed`, a window is open with less than 12 s of relay ON time. In `eval`, a
window is open and a decision can come in each tick. `ptc_rise_c` and
`ch_rise_c` are the rises of the open or last window in °C (one decimal). After
a boot they are the stored rises. `on_ms` is the relay ON time of the open or
last window. `stored` is the result in NVS: `unknown`, `pass`, `wrong_roles` or
`no_rise`. A stored result counts only for the thermistor mapping and offsets
that it was measured with. `stock_hint` is the stock firmware's `ntc_bit` key:
`none` (no key), `unknown`, `crossed`, `normal` or `invalid`. It is a hint only.
`restarts` counts the windows of this boot that closed without a result (too
little ON time, or an offset change). `skipped` counts the relay-on edges of
this boot with an element that was already warm (no window).
`uncertain_streak` counts the consecutive `uncertain` results of this boot.
Another result sets it to 0. A value that stays above 0 over many heats can
mean a PTC sensor that is not on the element (see `docs/SAFETY.md`).
`enforced` is `false` on a safe dev-board build and on a build with
`CONFIG_PB_FIRST_HEAT_REPORT_ONLY=y`: the check then reports only and never latches.
A `wrong_roles` or `no_rise` result latches the heater off with the
`safety.reason` `sensor roles wrong or PTC sensor not on element (first-heat check)`
or `heater no-rise (first-heat check)`. If a `wrong_roles` result is stored,
`advice` tells the user to check the plugs before a swap. Else it is `null`.

`heater.commanded_duty` is the normalized duty admitted to the 10-second SSR
window after the PID approach policy and non-latching thermal governors. It is
not phase-angle modulation; `heater.output` remains the instantaneous on/off SSR
command. `heater.approach_limit` reports the product-owned duty ceiling selected
for the current control error. `heater.constraint` is one of `off`, `none`,
`approach_limit`, `target_reached`, `local_foldback`, `element_foldback`,
`pid_error`, or `unknown`. `approach_limit` means that the soft approach cap is
active (`heater.approach_limit` < 1.0) and no higher-priority constraint applies.

`heater.method` is the active chamber-control method: `bangbang` (the v1.1.15
hysteresis on/off drive, the **default**) or `pid` (the v1.1.16 dc_pid path with
the near-target approach cap). Both retain every safety layer (over-temp/sensor/
comms trips and the local + element foldback governors); only the duty decision
differs. In bang-bang, `commanded_duty` is 1.0 or 0.0 and `approach_limit` is 1.0.

Select it with `GET`/`POST /api/v2/heater_method`:

```
GET  /api/v2/heater_method   -> { "api_version": 2, "method": "bangbang" }
POST /api/v2/heater_method   { "method": "pid" }      (auth-gated; applies live, no reboot)
```

`method` must be `"bangbang"` or `"pid"`; the choice is persisted in NVS. This is
deliberately a v2 route rather than part of the legacy `/settings` surface.

Temperatures are JSON `null` when their sensor status is not `ok`. Public
state and SSE snapshots intentionally omit the raw lease ID; only the
authenticated response that creates a POWER_ON lease returns it.
`reset_reason` is the `esp_reset_reason()` of this boot as a stable string.
It does not change until the next boot. The values are:

```text
unknown poweron ext sw panic int_wdt task_wdt wdt deepsleep
brownout sdio usb jtag efuse pwr_glitch cpu_lockup
```

`power_on.remaining_seconds` is the time to the end of a POWER_ON run that has a deadline: a timed run (`power_on` with `hours`) or a run from the On button. It is 0 for a lease run and in the other modes.

`state_revision` changes only for control, mode, lease, fault, and safety
transitions; ordinary temperature samples and successful heartbeats do not
increment it.

`environment.control_source` is the configured control binding — for example
`klipper`, `bambu`, `prusa`, or `ha` — chosen on `/setup` (distinct from the top-level `source`, which is
the last actor that changed state). The printer's configured Bambu serial is intentionally
not exposed by the public state API; it remains internal to the Bambu MQTT connection.
`environment.bed_target_c` is the **commanded** bed setpoint from the active source and
drives the fan-only filtration band.

When the active source is Bambu, `printer_chamber_temperature_c` exposes the printer's
own chamber sensor used for chamber set-point regulation. It is `null` when that sample is
unavailable or has aged out in `dc_bambu`; `printer_chamber_age_ms` is likewise `null`
when no usable sample exists. The API fields are read-only diagnostics. DragonBreath's
local chamber NTC and PTC remain safety-authoritative; external-sensor regulation is also
bounded by the local chamber thermal limiter before the independent hard over-temperature
cutoff.

`fan.reason` is one of: `off`, `heater` (airflow while heating), `thermal_purge`
(residual-heat cooldown purge), `auto_filter` (the fan-only filtration band),
`requested` (the manual filtration fan), or `fault` (safety airflow).
`environment.auto_filtering` is `true` while the fan-only filtration band is driving
the blower — whenever `filter_auto` is enabled, Moonraker is connected, and the bed
**setpoint** is at/above `filter_temp_c`. This is a **standing** band, independent of
mode (it runs even while idle). AUTO heat engagement is separate: every source
(Klipper, Bambu, PrusaLink) uses the active print's filament-zone target.

Some printer firmware sends `printer.target_chamber` and `printer.temp_chamber` in the PrusaLink `GET /api/v1/status`. Stock Prusa firmware does not send them. If the printer sends `target_chamber`, AUTO does not use the filament zone or the bed preheat. During a print (`printer.state` `PRINTING` or `PAUSED`), AUTO heats to that target. In other states, AUTO does not heat. The reason: the printer keeps a chamber target also with no print. A menu preheat or a filament load with preheat sets it. Only the end of a print, Cooldown or `M141 S0` clears it, and the printer safety timer does not. A target of 0 means that the printer has no chamber target, so AUTO does not heat. While AUTO follows that target, it regulates from `temp_chamber`. If the printer does not send `temp_chamber`, AUTO regulates from the local chamber NTC. The local NTC and PTC remain the safety sensors (`docs/SAFETY.md`, "Regulation from a printer chamber sensor"). If the printer goes offline or its status becomes stale, AUTO stops the heat. At the end of a print, the state is no longer `PRINTING`, so AUTO stops the heat.

`target.source` tells where `target.effective_c` comes from:

| Value | Meaning |
|---|---|
| `none` | No heat target: OFF, or AUTO with no source input (no printer link, the Klipper helper is active, or no zone and no preheat). |
| `manual` | The `power_on` target (Manual). |
| `drying` | The `drying_start` target. |
| `filament_zone` | AUTO: the zone of the printing filament. The zone can be Off (0). |
| `printer_chamber` | AUTO: the chamber target of the printer (PrusaLink `target_chamber`). The effective target is 0 if the printer has no target or does not print. |
| `bed_preheat` | AUTO: the preheat target (`params.auto_target_c`). "Follow the bed" is on and no zone applies. |

In AUTO, `target.source` also names an input that holds the heat at 0. `environment.auto_engaged` tells whether AUTO heats.

### Follow range of a printer chamber target

The printer's filament presets also have low "cooling" chamber targets, for example PLA 20 °C and PETG 30 °C. A follow range limits which printer targets AUTO uses. It applies only to `printer_chamber` and only during a print. The range is in `params`:

- `follow_min_c` (default 40): AUTO does not heat for a printer target below it.
- `follow_max_c` (default 70): the upper limit. It is never above the `max` setting.
- `follow_above_max`: `clamp` (default) heats to `follow_max_c` for a higher printer target. `ignore` does not heat.

A printer target of 0 means "no target". It is not out of range.

`target.follow` is `null` unless `target.source` is `printer_chamber`. Else it is `{"requested_c":30.0,"applied_c":0.0,"status":"below_min"}`. `requested_c` is the printer target, and `applied_c` is the target after the range (0 = no heat). `status` is one of:

| Value | Meaning |
|---|---|
| `no_target` | The printer target is 0 (no target, or no print). |
| `in_range` | `applied_c` equals `requested_c`. |
| `below_min` | Warning. The target is below `follow_min_c`, so AUTO does not heat. |
| `above_max_clamped` | Warning. The target is above the maximum, so AUTO heats to the maximum. |
| `above_max_ignored` | Warning. The target is above the maximum, so AUTO does not heat. |

The maximum is the lower value of `follow_max_c` and the `max` setting. The device logs one line at each change into or out of a warning status. Set the range with `POST /settings` (`follow_min`, `follow_max`, `follow_above`). The device advertises the capability `auto_follow_range` in `/api/v2/info`.

`params` reports the *remembered* mode parameters — the values most recently
accepted for each mode, used to pre-fill the UI and to re-arm a mode when the
caller supplies no values of its own (the front-panel buttons). These are the
only policy values that survive a reboot; the active target, deadline, and
lease deliberately do not. The one exception is the boot mode
(`params.boot_mode`, set in `/settings`): with `auto`, or with `last` when AUTO
was armed at the power loss, the device boots into AUTO "waiting" with these
remembered AUTO values. A Manual or Dry run never comes back, and a latched
fault blocks the arm. Updating them is a side effect of an accepted
`power_on` / `auto` / `drying_start` command, and the value recorded is always
the clamped one the device actually applied — there is no separate write path.

## Commands

`POST /api/v2/command` takes a request ID, the revision observed by the caller,
actor identity, and one command:

```json
{
  "api_version": 2,
  "request_id": "client-generated-unique-id",
  "expected_revision": 12,
  "actor": {"kind": "klipper", "id": "u1-klippy"},
  "command": {"name": "power_on", "target_c": 45}
}
```

Supported commands:

- `{"name":"off"}` — unconditional. A missing or stale revision never blocks a
  safer OFF.
- `{"name":"power_on","target_c":45}` — creates a new device-issued remote
  lease and invalidates any previous lease.
- `{"name":"power_on","target_c":45,"hours":12}`: a timed run with no lease. The run needs no heartbeat. It ends after `hours`, as a run from the On button ends: the mode goes to OFF. A run that replaced AUTO goes back to AUTO. The end is not a fault. `hours` must be a whole number from 1 to 24. Another value, or a value that is not a number, gives HTTP 400 `invalid_command`. A bad `hours` never starts a lease run. The device advertises the capability `timed_power_on` in `/api/v2/info`. If a client does not find it, the client must use the lease run.
- `{"name":"auto","target_c":45,"bed_threshold_c":60}` — arms device AUTO.
  Filament-aware sources use the active filament-zone target; bed-follow sources
  use `target_c` once the observed bed setpoint reaches `bed_threshold_c`.
  A PrusaLink printer that sends its own chamber target replaces the zone (see `target.source`).
- `{"name":"drying_start","target_c":50,"hours":4}` — bounded to 1–12 hours.
- `{"name":"drying_stop"}` — unconditional safer stop.
- `{"name":"filter","percent":100}` — manual fan-only filtration blower (0 = off,
  1–100 = on; the blower is on/off, so any non-zero runs it). Heater untouched;
  independent of mode and revision-independent. **Enable is idle-only**: turning it
  *on* while the heater is heating or the cooldown purge is running is rejected with
  `heater_busy` (HTTP 409); turning it *off* is always allowed.
- `{"name":"clear_fault"}` — clears a recoverable fault only at the expected
  revision. Permanent inhibits require correcting the condition and rebooting.

`actor.kind` is `web` or `klipper`; `actor.id` is at most 31 characters.
Successful responses contain `ok`, the `request_id`, and the complete new
`state`. A successful `power_on` response without `hours` also contains a top-level `lease_id`.
Clients must take a POWER_ON lease only from that authenticated response, never
from public state/events and never invent or reuse one.

The device keeps a small replay cache keyed by `(actor.id, request_id)`.
Repeating the same request while its resulting revision is still current
returns the original response. Reusing it after state changed returns
`revision_conflict`. Safer `off` and `drying_stop` commands are never cached and
always execute.

## Lease heartbeat

```http
POST /api/v2/heartbeat
X-DragonBreath-Auth: ...
Content-Type: application/json

{"api_version":2,"lease_id":"exact 32-character device-issued ID"}
```

Only the currently active lease is accepted. A stale, superseded, expired, or
invented ID returns HTTP 409 `stale_lease`. Heartbeats extend the lease deadline
but do not change `state_revision`. Passive dashboards and reconnected clients
must not heartbeat a lease they did not receive from their own accepted
POWER_ON response.

## Errors

Errors are machine-readable and normally include the current authoritative
state:

```json
{
  "ok": false,
  "error": "revision_conflict",
  "message": "command rejected by authoritative policy",
  "request_id": "...",
  "state": {}
}
```

If the device answers before it reads the whole request body, it closes the
connection after the answer. Examples are `auth_failed` and a body that is too
large. A body read stops after 3 receive timeouts in a row with no data, or
after 10 s in total.

Defined error codes include `invalid_command`, `unsupported_api_version`,
`auth_failed`, `token_required` (HTTP 403), `auth_locked` (HTTP 429),
`revision_conflict`, `stale_lease`, `fault_latched`,
`inhibited`, `heater_busy` (enabling filtration while the heater is heating/cooling —
HTTP 409), and `persist_failed` (an NVS write did not commit). Separately, `busy` is
the HTTP 503 returned by `GET /api/v2/events` when both SSE slots are already in use —
a stream-capacity limit, not a command rejection.

## Prometheus metrics

`GET /metrics` returns the device telemetry in the Prometheus text format 0.0.4
(`Content-Type: text/plain; version=0.0.4`). The route is open and read-only,
like `GET /api/v2/state`. A scrape does not change device state. Prometheus or
VictoriaMetrics can scrape the device directly. Use an interval of 15–30 s.

How the device builds the response:

- It copies the policy snapshot once (the same lock as `/api/v2/state`), then
  reads the other counters with short critical sections.
- A pure writer (`components/pb_metrics`) formats the text with integer math
  only. It uses no `%f`, no cJSON and no allocation of its own.
- The writer streams the text through a 1 KB buffer on the HTTP task stack.
  The response uses chunked transfer encoding. A typical response is 12–14 KB.
  The worst case (24 task names, maximum values) is approximately 18 KB.
- The snapshot (about 1.3 KB) and the task list are on the heap only while
  the request runs.
- If the snapshot allocation fails, the response is HTTP 500. If the client
  closes the connection during the response, the device stops the response.

Rules:

- Temperatures are in °C with one decimal (tenths of a degree).
- If a sensor status is not `ok`, the temperature sample is not in the
  response. There is no `NaN`. `dragonbreath_sensor_status` tells the cause.
- If a value is not known (no filament zone, no Wi-Fi link), the sample is not
  in the response. The `# HELP` and `# TYPE` lines are always there.
- Counters (`_total`) start at 0 at each boot, except `dragonbreath_boots_total`.
- A state set (mode, sensor status) has one sample for each state. The current
  state is 1, the other states are 0.

| Metric | Type | Labels | Meaning |
|---|---|---|---|
| `dragonbreath_temperature_celsius` | gauge | `sensor` = `chamber`, `ptc` | Smoothed, calibrated temperature. |
| `dragonbreath_sensor_status` | gauge | `sensor`; `status` = `ok`, `short`, `open`, `uninit` | Thermistor status (state set). |
| `dragonbreath_heater_demand` | gauge | | 1 if a target is armed and no fault is latched. |
| `dragonbreath_heater_relay_on` | gauge | | 1 if the SSR output is on. |
| `dragonbreath_fan_percent` | gauge | | Effective blower level. |
| `dragonbreath_mode` | gauge | `mode` = `off`, `auto`, `heat`, `dry` | Control mode (state set). The labels are the mode codes of API v3 (`heat` is `power_on` of v2, `dry` is `drying`). |
| `dragonbreath_action` | gauge | `action` = the `Action` codes of `api/openapi.yaml` | What the heater does now (state set). The same value as `status.action` of the v3 state. |
| `dragonbreath_heat_reason` | gauge | `reason` = the `HeatReason` codes of `api/openapi.yaml` | Why the heater does not heat (state set). All samples are 0 while it heats. |
| `dragonbreath_target_celsius` | gauge | | Effective heater target. 0 when off. |
| `dragonbreath_zone_target_celsius` | gauge | | Filament-zone target from the control source. No sample if no zone is known. |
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
| `dragonbreath_reset_reason_info` | gauge | `reason` | `esp_reset_reason()` of this boot (the strings of `reset_reason` in `/api/v2/state`). Always 1. |
| `dragonbreath_build_info` | gauge | `version`, `idf_version` | Firmware and ESP-IDF version. Always 1. |
| `dragonbreath_wifi_rssi_dbm` | gauge | | RSSI of the station link. No sample if not connected. |
| `dragonbreath_wifi_disconnects_total` | counter | | Wi-Fi station disconnect events since boot. Each failed connect attempt also counts. |
| `dragonbreath_wifi_last_disconnect_reason` | gauge | | `wifi_err_reason_t` of the last disconnect (for example 201 = no AP found). 0 if none. |
| `dragonbreath_prusalink_state` | gauge | `state` = `disabled`, `connecting`, `online`, `auth_failed`, `offline` | PrusaLink client state (state set). Only if PrusaLink is the control source. |
| `dragonbreath_prusalink_status_age_seconds` | gauge | | Age of the last complete PrusaLink status. Only with PrusaLink. No sample before the first status. |
| `dragonbreath_panics_total` | counter | | Panics found at boot, kept in NVS (like `boots_total`). No sample if NVS failed. |
| `dragonbreath_last_panic_info` | gauge | `task`, `kind`, `pc`, `ra`, `mcause`, `reason`, `backtrace` | The last panic breadcrumb. Always 1. No sample if there is none. |
| `dragonbreath_airflow_rise_ratio` | gauge | | Report-only. Outlet (chamber NTC) rise divided by the PTC rise over the first 45 s of relay on-time after the last heat start. No sample before the first. |
| `dragonbreath_airflow_rise_samples_total` | counter | | Report-only. Rise ratio samples since boot. |
| `dragonbreath_airflow_ptc_cooldown_seconds` | gauge | | Report-only. Last PTC cooldown time constant with the fan on. No sample before the first. |
| `dragonbreath_airflow_ptc_cooldown_samples_total` | counter | | Report-only. Cooldown samples since boot. |
| `dragonbreath_heater_foldback_cuts_total` | counter | | Element foldback cuts since boot (one for each foldback cycle). |
| `dragonbreath_http_open_sockets` | gauge | | Open client sockets of the HTTP server (`httpd_get_client_list`). |
| `http_server_request_duration_seconds` | histogram | `http_route` (the registered pattern), `http_request_method`, `http_response_status_code`, or `error_type` = `no_response` | Duration of each request of a product route, from the start of the handler to the end of the response. The OpenTelemetry name and labels. Six buckets from 5 ms to 10 s. For an event stream, the duration is the time to the handoff to its task. `url.scheme` is always `http`, so it is left out. The routes of dragon-core (`/`, `/api/v1/system/*`, setup) are not in it. |
| `dragonbreath_commands_total` | counter | `command`, `result` = `ok` or an API v3 error code | API v3 commands since boot. `command` is `unknown` if the body did not parse. A refused auth check is a 403 or 429 in `http_server_request_duration_seconds`. |
| `dragonbreath_metrics_series_dropped_total` | counter | `metric` | Samples that a full series table dropped since boot (64 series of the histogram, 48 of the commands). |
| `dragonbreath_syslog_enabled` | gauge | | 1 if the device sends its log to a syslog server (`sl_host` is set and `dc_syslog` started). |
| `dragonbreath_syslog_sent_total` | counter | | Syslog datagrams that `sendto()` accepted. UDP has no acknowledgement, so the server can receive fewer. |
| `dragonbreath_syslog_dropped_total` | counter | | Log lines dropped because the syslog queue (16 lines) was full, for example during a burst of log lines or while the station has no address. |
| `dragonbreath_syslog_send_errors_total` | counter | | Failed `sendto()` calls and failed server address lookups. |
| `dragonbreath_syslog_queue_lines` | gauge | | Log lines in the syslog queue now. |
| `dragonbreath_time_synced` | gauge | | 1 after the first SNTP sync. It stays 1 until reboot. The wall clock gives only log timestamps. |

Syslog metrics: if syslog is off, the syslog samples are 0. The stack of the
sender task is in `dragonbreath_task_stack_free_minimum_bytes{task="dc_syslog"}`.

Control-tick timing: the control task records the start and the end of each
loop with `esp_timer_get_time()`. If a periodic tick starts more than 250 ms
(half a period) after its scheduled time, it is late. A wake-up by a notification
(an accepted command or a panic-off) is not a scheduled tick, so it is never
late. If `dragonbreath_control_ticks_late_total` increases, or the maximum
interval is much more than 500 ms, other work delays the control loop.

Tick parts: `source` is the read of the control source before `pb_policy_tick()`
(this includes the MQTT publish of Klipper-over-MQTT and Home Assistant).
`sensors` is the two thermistor reads in `pb_heater_tick()`. `heater` is the
rest of `pb_heater_tick()`. `policy` is `pb_policy_tick()` without
`pb_heater_tick()`. `other` is the rest: the watchdog feed, the status sample
and the metrics. The share of a part:

```promql
rate(dragonbreath_control_tick_part_seconds_total[5m])
  / ignoring(part) group_left rate(dragonbreath_control_tick_seconds_sum[5m])
histogram_quantile(0.99, rate(dragonbreath_control_tick_seconds_bucket[1h]))
```

Panic breadcrumb: at a panic, the firmware writes the task name, the PC, the
RA, the cause and a short reason (for example the `abort()` details) to RTC
no-init RAM, with a magic number and a CRC. The panic output and the reboot do
not change. At the next boot, the firmware logs the record
(`pb_metrics: last panic: task=...`) and increments the NVS counter. The record
stays until the next panic or a power cycle, so a later soft reset shows it
again, but does not count it again. `pc` and `ra` are code addresses: use
`riscv32-esp-elf-addr2line -e dragonbreath.elf ADDR` with the ELF of the same
build. `backtrace` is empty unless the build uses frame pointers
(`CONFIG_ESP_SYSTEM_USE_FRAME_POINTER`, ESP-IDF v6). Without frame pointers, a
frame walk on RISC-V is not safe, so the record has the PC and the RA only.

Airflow signs (report-only, no limits yet): the values are for a baseline
from the first good heats. A stalled or slow fan gives a lower rise ratio and
a longer cooldown time. At a heat start (a target is armed and both sensors
are ok), the rise window starts. If the relay goes off with the fan on and the
PTC is 15 °C or more above the chamber, a cooldown starts. If the excess falls
to 1/e (36.8 %), the cooldown ends. If the relay goes on again first, there is
no sample. Foldback
cycles for each hour:

```promql
increase(dragonbreath_heater_foldback_cuts_total[1h])
```

PrusaLink: dragon-core `dc_prusa` does not report the poll time, the errors or
the timeouts. The device exports the client state and the status age. A status
age much more than the poll period shows failed polls.

Per-task metrics: the `task` label is the FreeRTOS task name. Tasks with the
same name (for example two `db_sse` streams) share one series. The response
holds a maximum of 24 task names. `dragonbreath_tasks` gives the full count.
If the firmware has no FreeRTOS trace facility, the task families are not in
the response. Without the run-time stats, the CPU family is not there. The CPU
share of a task is the rate of its CPU time:

```promql
rate(dragonbreath_task_cpu_seconds_total[5m])
```

The single core gives a sum of 1 for all tasks (`IDLE` is the free CPU time).
If a task stops, its series stops. If one of two tasks with the same name
stops, the CPU counter of that name decreases. `rate()` sees this as a counter
reset.

Example scrape configuration (Prometheus, or VictoriaMetrics `vmagent` and
single-node `-promscrape.config`):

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

## Other endpoints (not versioned)

These predate/sit beside the versioned control surface and are stable:

- `GET /settings` — the runtime-configurable settings plus their bounds:
  `{"max","max_min","max_abs","comms_ms","comms_ms_min","comms_ms_max",`
  `"cool_release","cool_release_min","cool_release_max",`
  `"fb_cut","fb_cut_default","fb_cut_min","fb_cut_max",`
  `"filter_temp","filter_temp_min","filter_temp_max","filter_auto",`
  `"follow_min","follow_max","follow_above","follow_lowest","leds_enabled","boot_mode",`
  `"swap_thermistors","swap_thermistors_active","first_heat_stored","first_heat_stock_hint"}`.
  Open (read-only, no side effects). `cool_release` is the cooldown-fan "cool down
  to" temperature (30–65 °C, default 40). `fb_cut` is the element-foldback cut
  (90–104 °C; `0` = auto → the per-Rref `fb_cut_default`). `filter_temp` (20–60 °C,
  default 30) + `filter_auto` (bool, **default off** — opt-in) drive the fan-only
  filtration band (standing — runs whenever enabled + Moonraker connected + bed
  setpoint ≥ `filter_temp`, independent of mode).
  `leds_enabled` is the status-LED master enable (bool, default `true`).
  `follow_min`, `follow_max` and `follow_above` are the follow range of a printer chamber target (see "Follow range of a printer chamber target"). `follow_lowest` is the lowest permitted `follow_min` (30).
  `boot_mode` is what the device does after a reboot or a power loss: `off`
  (default) boots OFF, `auto` arms AUTO, `last` arms AUTO only if AUTO was armed
  at the power loss. AUTO comes back armed and waiting. A Manual or Dry run never
  restarts, and a latched fault blocks the arm.
- `swap_thermistors` is the requested chamber/PTC input mapping for crossed JST
  connector assignments (bool, default
  `false`); `swap_thermistors_active` reports the mapping latched at boot. A
  changed selection is saved but requires a reboot to take effect.
  `first_heat_stored` and `first_heat_stock_hint` are the same values as
  `first_heat.stored` and `first_heat.stock_hint` in the state document.
- `POST /settings?max=<°C>&comms_ms=<ms>&cool_release=<°C>&fb_cut=<°C>&filter_temp=<°C>&filter_auto=<0|1>&leds_enabled=<0|1>&boot_mode=<off|auto|last>&swap_thermistors=<0|1>&first_heat_rerun=1&first_heat_apply_swap=1` — update any subset.
  If one field is bad, the response is HTTP 400 and no field changes.
  An HTTP 500 comes after a failed save of the filtration band, the LED setting,
  the thermistor mapping or the first-heat re-run. Then the fields before it can
  already be applied.
  Auth-gated (`X-DragonBreath-Auth`). Safety values are clamped to the safe
  envelope server-side (the max-target ceiling can never exceed the absolute cap,
  the comms watchdog stays within its min/max) and the clamped effective values
  are echoed back. `leds_enabled=0` turns the four front-panel LEDs off (monitoring
  and safety are unaffected). The fixed 105 °C PTC / 85 °C chamber cutoffs are
  **not** settable.
  `swap_thermistors` exchanges the two logical sensor inputs and their cutoff
  roles; a changed mapping is applied after reboot.
- Syslog and NTP settings. They are fields of the product setup schema of
  `dc_portal`, in the section "Syslog and time" of `GET /api/v1/provisioning`
  (`product_setup`). To change them, send
  `POST /api/v1/provisioning/product` with the body
  `{"values":{"sl_host":"alloy.lan","sl_port":514,"ntp_host":"ntp.lan"}}`
  (auth-gated, each field optional):
  - `sl_host`: the syslog server, a host name or an IPv4 address (63 characters
    maximum). `""` (the default) turns syslog off.
  - `sl_port`: the UDP port of the syslog server, 1–65535 (default 514). An
    empty string keeps the saved port.
  - `ntp_host`: an NTP server, a host name or an IPv4 address. If it is set,
    SNTP uses only this server. `""` (the default) means the NTP server from
    DHCP (option 42).

  The device validates the fields before it saves any field. A host name has
  labels of letters, digits and hyphens, separated by dots. The device reads a
  text of only numbers as an address (`1.2.3` is 1.2.0.3). If all labels are
  numbers, the field must have 4 decimal octets 0–255 without leading zeros.
  If a field is not
  valid, the response is HTTP 400 and names the field. The values are in NVS
  (`app_nvs`: `sl_host`, `sl_port`, `ntp_host`). They apply after a restart.
  A factory reset erases them.

  If `sl_host` is set, the device sends its ESP-IDF log as RFC 5424 syslog over
  UDP: APP-NAME `dragonbreath`, HOSTNAME the device host name, PROCID the log
  tag, and the structured data `[dc@32473 seq="N" up="MS"]` (sequence number and
  uptime in ms). A gap in `seq` shows dropped lines. If `sl_host` or `ntp_host`
  is set, SNTP runs. The wall clock gives only the syslog TIMESTAMP. Before the
  first sync, TIMESTAMP is `-`. Nothing that is related to safety or control
  uses the wall clock. The device does not combine `ntp_host` with the DHCP
  server: a DHCP reply with option 42 replaces all SNTP servers. Syslog starts
  after the HTTP server. If the device is in the setup portal (no station in
  this boot), syslog does not start.

  DHCP-only limit: the device has its first lease before SNTP starts. With the
  current dragon-core, SNTP gets the server from DHCP only at the next DHCP
  renewal (often half the lease time) or reconnect. If the timestamps are
  important, set `ntp_host`.
  `first_heat_rerun=1` forgets the stored first-heat result. The next heat runs
  the check again. If the reset cannot be saved, the response is HTTP 500, but
  the check still runs again in this session.
  Only a relay OFF→ON edge with a cold element opens a window. Thus a re-run
  during a continuous heat has no effect until the relay turns off and on
  again. An edge with a warm element (PTC ≥ 70 °C, or ≥ the chamber + 10 °C) is
  skipped. For a clean re-run, let the element cool, then start a new heat.
  `first_heat_apply_swap=1` stages the swap for a stored `wrong_roles` result:
  the opposite of the active mapping. Check the plugs first. If the chamber and
  PTC plugs are crossed, the swap is right. A `wrong_roles` result can also
  mean a PTC sensor that is not on the element. A swap does not repair that. The
  swap applies after a reboot. A request with both `swap_thermistors` and
  `first_heat_apply_swap` gets HTTP 400. The reboot also resets the stored result, so the
  next heat checks the new mapping. Without a stored `wrong_roles` result the
  response is HTTP 409 and no field changes. The firmware never applies a swap
  by itself.
  `follow_min=<°C>&follow_max=<°C>&follow_above=<clamp|ignore>`: each field is optional. An absent field keeps its value. `follow_min` and `follow_max` must be whole numbers (digits only). The result must agree with 30 ≤ `follow_min` ≤ `follow_max` ≤ `max`. Here `max` is the value after this request, so a `max` in the same request counts. A value that is too long is a bad value. The device checks the three fields before it changes a setting. If a check fails, the answer is HTTP 400 and no setting changes. The range is persisted. A lower `max` also lowers the stored range. Then `follow_max` goes down to the new `max`. If `follow_min` is higher than the new `follow_max`, it goes down to `follow_max`. A higher `max` does not raise the range.
- `GET /api/v2/calibration` — the per-channel temperature calibration offsets plus
  their bounds and the live readings:
  `{"api_version":2,"chamber_offset_c","ptc_offset_c","min":-5,"max":5,"chamber_c","ptc_c","chamber_raw_c","ptc_raw_c"}`.
  Open (read-only). `*_c` are the calibrated readings; `*_raw_c` are the
  pre-offset readings.
- `POST /api/v2/calibration` — auth-gated. Body
  `{"chamber_offset_c":<°C>,"ptc_offset_c":<°C>}` (either optional; at least one
  required). Each offset is **hard-clamped to ±5 °C** and persisted; the clamped
  effective offsets are echoed back. The offset is applied to the reading used by
  the display, control, AUTO **and** the over-temp cutoffs alike — so the fixed
  cutoffs shift by at most 5 °C and calibration can never disable a fault
  (see `docs/SAFETY.md`).
- `POST /api/v2/restart` — authenticated soft reboot. **Refused while the heater
  is armed/on** (HTTP 409 `heater_active`). Returns `{"ok":true}` then reboots
  once the response has flushed.
- `POST /api/v2/boot-inactive` — authenticated. Sets the **inactive OTA slot** as the
  boot partition and reboots into it — revert to stock (if that slot holds a
  `panda_breath` image) or roll back to a previous DragonBreath version. Only moves
  the boot pointer; **no flash write.** **Refused while the heater is armed/on**,
  refused with `409 fault_latched` while a rollback can lose a safety latch (the
  write of the legacy key `fault_latch` is not done, or the boot could not read
  the fault keys), and returns `409 empty_slot` if the inactive slot has no
  bootable image. See
  `inactive_slot` on `/info` for what will boot.
- `POST /api/v2/factory-reset` — authenticated. **Refused while heating.** Requires
  explicit confirmation `confirm=factory-reset` (query or urlencoded body) or it
  returns HTTP 400 `confirmation_required`. On confirm it erases the whole
  `app_nvs` namespace (Wi-Fi credentials, Moonraker host, control token, safety
  limits), returns `{"ok":true}`, and reboots — the device comes back up in AP
  provisioning mode.
- `POST /api/v2/token` — authenticated. Body `{"token":"<=64 chars>"}` sets the
  control token; `{"token":""}` / `{"token":null}` / `{}` clears it. The secret is
  never echoed; the response is `{"ok":true,"token_set":<bool>}`. Once a token is
  set, every mutating request must carry it in `X-DragonBreath-Auth`. With
  `CONFIG_DB_REQUIRE_CONTROL_TOKEN=y`, a clear returns HTTP 400 `token_required`.
- `POST /update` — authenticated application-image OTA. Streams the `.bin` into the
  inactive slot, verifies it (image checksum + project identity — accepts a
  `dragonbreath` image **or** a stock `panda_breath` image so a user can revert to
  stock over WiFi; all other images are rejected), reports the SHA-256 it computed,
  sets it as the boot slot, and reboots. **Refused while the heater is armed/on.** A
  bad image that crashes before the app marks itself healthy rolls back on the next
  boot.

The device also serves the human web UI (not part of the machine control contract):
the dashboard on `GET /`, plus `/setup` (Wi-Fi + control-source selector), `/fw` (OTA),
`/diag` (live diagnostics telemetry + CSV), `/console` (firmware log viewer),
`/favicon.ico`, `/scan.json`, and `POST /save`, `/rescan`.
