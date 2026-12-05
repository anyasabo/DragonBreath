# Web UI roadmap: a new UI for DragonBreath

## Goal

This roadmap tells the order of the work on a new web UI for the DragonBreath chamber heater. The new UI replaces the old page of dragon-core (`components/dc_ui/www/app.html`). It is for DragonBreath only. The source is in `web/` of this repository. The firmware embeds the built UI as one gzip file and serves it from flash.

The brief is in [`CLAUDE.md`](../CLAUDE.md). Its priorities rule the plan:

1. Safety and a correct state. A wrong or stale state is the worst defect. A heating action is never one accidental tap.
2. Accessibility: WCAG 2.2 AA in the light and the dark theme.
3. Maintainability: simple, typed, tested code.
4. A plain, familiar appearance (Home Assistant, Fluidd, Mainsail, a thermostat).

Phase 1 (the API) and phase 2 (the build and the tests) come first. Each later UI item needs a written contract and a test that fails.

## How to use this roadmap

- Commit each item on `fork`, as one or more commits. Items are not pull requests. If two agents work at the same time, each uses a branch `anya/ui-ITEM` and merges it into `fork`.
- Do the items of a phase in the order of their IDs, unless the dependencies of an item allow a different order. Phase 1 and phase 2 can run in parallel.
- Before you start an item, read its dependencies and the open questions. If an open question blocks the item and Anya did not decide it, stop and ask.
- Write the test of the item first. Make sure that it fails. Then make the change.
- If an item changes an API field or a metric, change all of its users in the same item. The users are `api/openapi.yaml`, `docs/api-v2.md`, the UI and the Grafana dashboard (`~/dotfiles/homeserver/files/monitoring/dashboards/dragonbreath.json`).
- Never send a request to the real heater or to a different LAN device. Never point a browser at it. Use the fixtures and the mocks. Only Anya captures new fixtures from the heater.
- Do not do firmware builds on the laptop. Run one CPU-heavy job at a time on `nasty`.
- Sizes: S is less than 1 day of work, M is 1 to 3 days, L is more than 3 days.
- Line references are to DragonBreath `fork` [f304f50][db-root] and to dragon-core `fork` [1a6a077][dc-root]. The firmware pins dragon-core 9456989 ([main/idf_component.yml][db-idf-comp]). Its `app.html` is the same file as at 1a6a077.

The research base:

- The review of 2026-12-05: `~/dotfiles/todo/prusa/dragonbreath/ui-review.md`.
- The older roadmap for a repair of the old page: [dragon-core `docs/ui-roadmap.md`][dc-old-roadmap]. Its measurements (old M1 to M6) and its findings still apply. Its repair items (source split, migration of the old file, a baseline of old violations) do not apply.

## Decisions

All decisions are by Anya, on 2026-12-05. The sources are `~/dotfiles/todo/prusa/decisions.md`, the OD table of the old roadmap and the brief of this plan. D2, D12 and D16 are not in `decisions.md` yet.

| ID | Decision |
|----|----------|
| D1 | A new UI from scratch, for DragonBreath only. It lives in `web/` of the DragonBreath fork. The old page leaves the image at the end (phase 8). |
| D2 | Stack: Svelte 5 with Vite, not SvelteKit. One HTML file with the script and the CSS inline (`vite-plugin-singlefile`). TypeScript `strict`, `svelte-check`, ESLint (`eslint.config.js`, flat format), Prettier, Playwright with `@axe-core/playwright`, a unit test runner. Follow the conventions of `anyasabo/calibrarytracker`. |
| D3 | The build output is not in git. The firmware build runs the UI build. One Node version pin, which CI and local builds read. A committed lock file. |
| D4 | The API is a contract first: an OpenAPI document in the repository. CI checks it against the firmware. The UI generates its TypeScript types from it. |
| D5 | The API is also for integrations: machine codes, not English sentences. Use the Home Assistant climate vocabulary for mode and action where it fits. Versioning: change `/api/v2` freely until the first outside integration exists. After that, only additive changes in a version. See Q1. |
| D6 | We own the firmware, the API, the metrics and the Grafana dashboard. If a field or a metric does not make sense, change it, with the dashboard in the same item. |
| D7 | A read token is a setting, off by default. The browser uses an `HttpOnly`, `SameSite=Strict` session cookie, because `EventSource` cannot send a header. API clients send a bearer token. No `prompt()` dialogs. |
| D8 | The release check (a request from the browser to `api.github.com`) is a setting, on by default, at most once a day. |
| D9 | No temperature history on the device and no link to Grafana. The chart shows the live data since the page opened. |
| D10 | No iframe embedding now: `frame-ancestors 'none'`. A later item adds a setting with a list of hosts for Klipper users (L1). |
| D11 | No one-tap temperature presets that start a 12 h Manual run. Manual has its own Start. |
| D12 | Translation: one message catalog, `Intl` for numbers, units (a °C or °F setting) and times, pseudo-localization in the tests as the proof. No second real language now. |
| D13 | The boot mode setting (`off`, `auto`, `last`, `POST /settings?boot_mode=`) is in the firmware. The UI needs a control for it. |
| D14 | No fake device server. The Vite dev server with mocks (MSW, handlers typed from the OpenAPI types) and fixtures captured from the real heater. |
| D15 | Roadmap items are commits on `fork`, not pull requests. |
| D16 | The SBOM of the image includes the npm packages that are in the UI bundle. The same license check and the same Grype scan apply. Renovate updates the npm dependencies. An audit finding is a warning, not a failure. |

## Open questions

Each question has a recommendation. If Anya agrees, the recommendation is the default.

| ID | Question | Recommendation | Blocks |
|----|----------|----------------|--------|
| Q1 | An outside integration already uses API v2: the upstream `dragonbreath-klipper` helper ([KLIPPER_DISTRIBUTION_INTEGRATION.md][db-klipper]). Its source is not in this repository, so the fields that it reads are not known. Does the additive-only rule start now? | Yes. Make only additive changes in v2. Keep the `mode` values `power_on` and `drying`. The UI shows them as Manual and Dry. Put the Home Assistant names in the new `status` object and in `pb_ha` (I2). Make a rename only in a later `/api/v3`. Get the list of fields from the helper source in I1. | C3, C5, C6 |
| Q2 | Where does the firmware serve the new UI before it has parity? | At `/next`. DragonBreath registers that route itself, so no dragon-core change is necessary before R1. The old page stays at `/` until R1. | B7 |
| Q3 | Is the temperature unit a device setting or a browser setting? | A device setting (`ui.temperature_unit`). Then the phone and the desktop show the same unit. | C9, T2 |
| Q4 | The release check never runs for Anya. Fork builds have a git hash as the version, and `info.update.repo` is the upstream repository `plastikman/DragonBreath` ([pb_httpd.c:593][db-info-update]). Does the fork make its own releases? | Yes. Tag fork releases `vX.Y.Z` in `anyasabo/DragonBreath`. The build sets the repository from a CMake cache value. For a build that is not tagged, the UI shows "Development build. No update check." | C9, F6 |
| Q5 | `/settings` is outside `/api/v2` and answers errors as plain text. Does the UI use a new `/api/v2/settings` with JSON? | Yes (C6). Keep `/settings` as an alias until R2. | C6, F1 |

## Feature parity

The old page does these things for DragonBreath ([app.html][dc-app]). "Stays" means the same function with the new conventions.

| Feature (old page lines) | Route | New UI | Reason |
|--------------------------|-------|--------|--------|
| Live state ([2735-2751][dc-app-conn]) | `GET /api/v2/state`, `/api/v2/events` (SSE) | Stays. Adds stale detection (S2). | The old page shows "Online" and "Heating" with a stream that sends nothing (old M4). |
| Status text from a guess ([1928-1971][dc-app-display]) | state | Changes: mode, action, target and reason from the firmware (C3, S3). | The guess gave stale and wrong texts. |
| Chamber, PTC, target | state | Stays (S3). | |
| Progress bar ([2599-2603][dc-app-progress]) | state | Goes. | It starts at 0 °C: 27 °C of 60 °C shows 45 %. |
| Chart of 4 min, one axis for chamber and PTC ([1885-1925][dc-app-chart]) | state | Changes: chamber and target on one axis, PTC as a number or on its own axis (S11). | The PTC at 95 °C flattens the chamber line. |
| One-tap temperature presets ([2771-2773][dc-app-quick]) and their settings | `/api/v2/presets` | Goes (D11). R2 removes the routes. | One tap starts 12 h of heat. |
| Stop, which also turns the filter off ([2655-2661][dc-app-setoff]) | `command` `off`, `filter` | Changes: "Turn off" sends only `off` (S5). | Stop also disarmed AUTO to stop the filter. |
| Filter, on only ([2532-2545][dc-app-filter]) | `command` `filter` | Changes: a toggle (S9). | The filter had no off control. |
| Clear fault ([2827][dc-app-clear]) | `command` `clear_fault` | Stays, in the fault banner (S10). | |
| Lease warning banner and heartbeat ([2663-2733][dc-app-lease]) | `POST /api/v2/heartbeat` | Goes. Manual is always a timed run (S6). | A background tab stopped the heartbeat and the lease expired ([pb_policy.c:1418-1424][db-watchdog-reason]). |
| Manual: target, hours, Start, Stop ([2884-2910][dc-app-manual]) | `command` `power_on` with `hours` | Changes: two steps, a dialog if it replaces AUTO (S6). | Safety priority. |
| AUTO: arm with target, bed threshold and bed follow, disengage, helper block, source text ([2911-3027][dc-app-auto], [3092-3095][dc-app-autoarm]) | `command` `auto` (`target_c`, `bed_threshold_c`, `follow_bed`), state | Changes: "Arm AUTO" and "Turn AUTO off", text from the source kind, the same three values (S7). | Labels told behavior, not the action. The bed text is wrong on a printer with a chamber target. |
| Follow range ([2995-3027][dc-app-auto]) | `/settings?follow_*` | Moves to Settings, AUTO group (F3). | One save model. |
| Dry: presets, target, hours, Start, Stop ([3028-3033][dc-app-dry], [3076-3078][dc-app-drypresets]) | `drying_start`, `drying_stop` | Changes: a preset fills the values only (S8). | No heat from one tap. |
| Safety and watchdog, cooldown fan, foldback cut, filtration band ([952-1057][dc-app-safety]) | `/settings` | Stays, in groups with one Save (F2). | Some fields saved at once, others on Save. |
| Heater method ([3271-3281][dc-app-method]) | `/api/v2/heater_method` | Stays (F2). | |
| Calibration offsets ([3283-3322][dc-app-cal]) | `/api/v2/calibration` | Stays (F4). | |
| Thermistor swap ([3339-3368][dc-app-swap]) | `/settings?swap_thermistors` | Stays (F4). Adds the first-heat result and its actions, which only `/diag` shows today. | A safety result needs a place in the UI. |
| Filament zones ([2004-2066][dc-app-zones]) | `/api/v2/zones` | Stays, with labels (F3). Hidden when the printer sends a chamber target. | The zones never apply then. |
| LEDs ([3324-3337][dc-app-leds]) | `/settings?leds_enabled` | Stays (F5). | |
| Theme Auto, Light, Dark ([1851-1869][dc-app-theme]) | none (local storage) | Stays (F5). | |
| Event log, time in ms since boot ([3390-3411][dc-app-log]) | `/api/v2/logs` | Changes: clock times (F8). | Raw ms is not useful. |
| Maintenance: firmware, IDs, inactive slot, Restart, Factory reset, Boot inactive slot ([3413-3439][dc-app-maint]) | `/api/v2/info`, `restart`, `factory-reset`, `boot-inactive`, `POST /api/v1/system/reset?confirm=factory-reset` ([1768][dc-app-reset1]) | Stays, with dialogs (F5). One factory reset route is enough: use the v2 route. | `confirm()` blocks the page. |
| Setup overlay: provisioning, product sections from a schema (source, PrusaLink, Klipper, Bambu discovery, syslog, NTP) ([1536-1713][dc-app-setup]) | `/api/v1/provisioning*`, `POST /api/v2/bambu/scan`, `GET /api/v2/bambu/discovered` | Stays (F7). Loads only on demand or in AP mode. | Today a 403 at each load opens a token prompt. |
| Wi-Fi scan and join, AP settings ([1716-1721][dc-app-wifi]) | `/api/v1/provisioning/{scan,wifi,ap}` | Stays (F7). | |
| Control token set and clear ([3370-3388][dc-app-token]) | `POST /api/v2/token` | Stays (F7). Adds sign-in, sign-out and the read-token setting (C8). | D7. |
| Firmware update with progress ([1724-1744][dc-app-ota]) | `POST /api/v1/system/update` | Stays (F6). | |
| Release check ([1745-1767][dc-app-release]) | `api.github.com` | Changes: a device setting, once a day, text only (C9, F6). | D8. The old code writes GitHub data into `innerHTML`. |
| Console log in the overlay ([1722][dc-app-console]) | `/api/v1/system/logs` | Changes: a link to the `/console` page of the firmware (F8). | One log view in the UI is enough. |
| Capability gating and the product identity ([1772-1849][dc-app-identity]) | `/api/v2/info` `ui`, `capabilities` | Goes. The UI checks `api_version` only. | One product. |
| Boot mode | `/settings?boot_mode` | New (F3). | D13. |
| Temperature unit | new setting | New (C9, T2). | D12. |
| Firmware pages `/diag`, `/console`, `/km-config`, `/metrics` ([db_portal.c:957-981][db-portal-routes]) | firmware | Stay as firmware pages. Device settings link to them (F8). L3 moves them into the UI later. | Not in scope. |

## Size budget

- The app partition is 0x1E0000 = 1,966,080 bytes ([partitions.csv:11-12][db-partitions]).
- The release image was 1.31 MB with 33 % of the partition free (the notes, `handoff.md`). This plan did not build an image.
- The old page is 58,402 bytes after `gzip -9 -n`, for five products (old M1).
- The budget for the new UI is 64 KiB (65,536 bytes) after `gzip -9 -n`. If the file is larger, the build fails. The target is 40 KiB.
- Phases 2 to 7 have both pages in the image. That is at most 124 KiB, which fits in the free space.
- B7 adds a check of the image size: if the image is more than 90 % of the app partition, the build fails.

## Versions checked on 2026-12-05

When an item starts, check each version again with `npm view PKG version`. Write the reason next to each pin that is not the latest.

| Tool | Version | Note |
|------|---------|------|
| Node | 26.14.0 LTS | `https://nodejs.org/dist/index.json`. calibrarytracker uses 24.x. The latest LTS rule wins. |
| npm | 11.20.0 | Comes with Node. |
| svelte | 5.60.2 | |
| vite | 8.4.1 | |
| @sveltejs/vite-plugin-svelte | 7.3.3 | |
| vite-plugin-singlefile | 2.3.4 | Peer `vite ^8`. |
| typescript | 6.0.3 | 7.0.2 is the latest. Pin 6.0.3: `typescript-eslint` 8.74.0 needs `<6.1.0`, `svelte-check` 4.7.9 needs `^5 \|\| ^6`. |
| svelte-check | 4.7.9 | |
| eslint, @eslint/js | 10.16.0, 10.0.1 | |
| typescript-eslint | 8.74.0 | |
| eslint-plugin-svelte, svelte-eslint-parser | 3.24.1, 1.13.0 | |
| globals | 17.15.0 | |
| prettier, prettier-plugin-svelte | 3.10.2, 4.2.0 | |
| @tsconfig/svelte | 5.0.9 | calibrarytracker extends the `tsconfig.json` of SvelteKit. Plain Svelte uses this one. |
| vitest | 5.1.2 | The unit test runner. |
| @playwright/test | 1.65.2 | |
| @axe-core/playwright | 4.14.1 | |
| msw, @msw/playwright | 3.0.9, 0.7.0 | MSW 3 has `msw/sse`. `@msw/playwright` is before 1.0. |
| openapi-typescript | 7.13.0 | Peer `typescript ^5.x`. Add an npm `overrides` entry for TypeScript 6, with the reason. |
| ajv | 8.20.0 | Fixture validation. |
| @redocly/cli | 2.87.0 | OpenAPI lint. |
| oasdiff | v1.42.0 | A Go binary from GitHub releases. Breaking-change check (I1). |
| lighthouse | 13.7.0 | A5. |
| @cyclonedx/cyclonedx-npm | 7.0.1 | Not used: `npm sbom` gives the toolchain SBOM (B10). |
| esp-idf-sbom | 1.5.0 | Already in `tools/sbom/sbom.sh`. Its manifests have a `purl` key. |
| Renovate | 45.15.3 | `config:best-practices` at this tag ([preset][renovate-preset]). |

## Phase 1: the API contract and the firmware changes

Repos: DragonBreath, unless the item says otherwise. The UI must not guess a value that the firmware knows.

### C1. An OpenAPI document of API v2 and a route check

- **Problem:** The contract is prose in [`docs/api-v2.md`][db-apidoc-other]. Some of the prose is stale: it lists `/fw`, `/scan.json`, `POST /save` and `/rescan`. The contract check greps C source and the old page ([check_api_v2_contract.sh][db-contract]). No type comes from the contract.
- **Change:**
  - Add `api/openapi.yaml` (OpenAPI 3.1) for each route that the firmware registers: [pb_httpd.c:1562-1582][db-routes], [db_portal.c:957-981][db-portal-routes] and the `dc_portal` routes [dc_portal.c:687-701][dc-builtins].
  - Describe the current behavior, also the stale or odd parts. Later items change them.
  - Add `tests/check_openapi_routes.py`. It reads the `.uri` and `.method` of each registration and compares the set with the `paths` of the document, in both directions.
  - Lint the document with `@redocly/cli lint`.
  - The check also counts the URI handlers. The limit is 48 ([db_portal.c:993][db-uri-max]), and 43 are in use. If the count is more than the limit minus 4, the check fails. C6, C7, C8, B7 and R1 add routes. Raise the limit in the first of them, and change the grep of `check_api_v2_contract.sh` for `max_uri_handlers = 48`.
  - Change `docs/api-v2.md`: keep the rules and the safety text, link to the document for the fields, and remove the stale route list.
- **Acceptance:** The route check passes. A route in the firmware that is not in the document fails it. A path in the document that the firmware does not register fails it. The lint has zero errors.
- **Test first:** Remove `/api/v2/heater_method` from the document. The route check must fail.
- **Depends on:** nothing. **Repos:** DragonBreath (reads dragon-core). **Size:** M.

### C2. Check the JSON documents of the firmware against the schema

- **Problem:** Nothing checks that `state_json()` ([pb_httpd.c:257-448][db-state]) gives what the contract says. A new field without documentation passes CI.
- **Change:**
  - Move the JSON builders of the state, `info` and settings into `pb_httpd_json.c`. The state builder also calls getters of `pb_heater`, `dc_bambu`, `dc_moonraker` and `dc_prusa`. Give the host build stubs for them, as `tests/stubs` does for other host tests.
  - Add a host program that prints the documents for a list of snapshot fixtures (OFF, AUTO armed, AUTO heating, Manual timed, Dry, fault, inhibited).
  - Check each document against the schemas of `api/openapi.yaml` with `additionalProperties: false`.
  - Remove the server-side greps of `check_api_v2_contract.sh` that the schema now covers.
- **Acceptance:** The host test runs in the host-test job of CI. A field that the schema does not have fails it. A missing required field fails it.
- **Test first:** Add a field `"x": 1` to the state builder. The check must fail.
- **Depends on:** C1. **Size:** L.

### C3. Thermostat status: action and reason

- **Problem:** The state has no "what the heater does now" and no "why there is no heat". The old page guessed both and showed "Idle" for mode OFF while the printer printed ASA (the incident of 2026-12-04).
- **Change:**
  - Add a pure function `pb_policy_status(const pb_policy_snapshot_t *)` in `pb_policy`. It returns an action and a reason.
  - Add `status.action` to the state: `off`, `idle`, `waiting`, `heating`, `holding`, `drying`, `cooling_down`, `filtering` or `fault`. `off`, `idle`, `heating` and `drying` are the Home Assistant `hvac_action` names.
  - Write the Home Assistant mapping in the document: `waiting` and `holding` map to `idle`, `cooling_down` and `filtering` map to `fan`, `fault` maps to `off`.
  - Add `status.reason`: `null` while the heater heats or holds, else one code. The first list: `mode_off`, `no_print`, `no_printer_target`, `printer_offline`, `source_not_configured`, `target_below_follow_min`, `target_above_follow_max`, `klipper_helper_owns_heat`, `fault_latched`, `inhibited`, `run_ended`.
  - Define `holding`: a target is set and the chamber is within the control band of the target. Write the band in the code with its reason.
  - Take the AUTO conditions from [pb_policy.c:1437-1467][db-auto-tick]: the helper, the source link, the source target and the bed preheat.
  - Add the metrics `dragonbreath_action{action}` and `dragonbreath_heat_reason{reason}` (1 for the current value, 0 for the others), as `dragonbreath_mode` does ([pb_metrics_fmt.c:398-403][db-metrics-mode]). Add a state timeline panel to the Grafana dashboard.
- **Acceptance:** A host test covers each action and each reason. The schema (C2) has both enums. The dashboard shows the action.
- **Test first:** A host test: mode OFF, printer printing with a target. It expects `off` and `mode_off`. It fails because the function does not exist.
- **Depends on:** C2, C4 (the reasons `no_print` and `printer_offline` need the printer state). Q1. **Size:** M.

### C4. Printer state and the source kind in all modes

- **Problem:** The state has no print state. When AUTO is not armed, the state does not tell that the printer sends a chamber target. Thus the UI cannot warn "the printer prints and the heater is off". It also shows the wrong AUTO text on this printer (ui-review, "Follow the bed").
- **Change:** Add `environment.printer` to the state:
  - `state`: `printing`, `paused`, `idle`, `offline`, `not_configured` or `unknown`. Map it for each control source of `dc_source.h`: PrusaLink, Klipper (Moonraker), Klipper MQTT, Bambu, Home Assistant and none. A source with no print state gives `unknown`. No source gives `not_configured`.
  - `chamber_target_available`: a boolean in all modes. If the source sends a chamber target, it is `true`.
  - `chamber_target_c`, `bed_target_c` and `material`. Send them in all modes, not only in AUTO.
  - Keep the old fields (`material`, `bed_target_c`, `bambu_printing`) for the Klipper helper (Q1).
- **Acceptance:** A host test for each source maps each source state to one value. The C2 check passes with the new schema.
- **Test first:** A host test: PrusaLink `PRINTING` with mode OFF. It expects `printing` and `chamber_target_available: true`.
- **Depends on:** C2. **Size:** M.

### C5. Codes, not English sentences

- **Problem:** The state sends English text: `safety.reason` ([pb_httpd.c:440-446][db-safety]), `first_heat.advice` ([pb_httpd.c:431-437][db-advice]) and the lease watchdog reasons ([pb_policy.c:1418-1424][db-watchdog-reason]). A client cannot translate or test them. The fault codes exist in the firmware ([pb_heater.h:24-36][db-fault-codes]) and as metric labels ([pb_metrics_fmt.c:16-29][db-metrics-causes]).
- **Change:**
  - Add `safety.code` with the metric label names (`ptc_overtemp`, `chamber_overtemp`, `link_lost` and the others). Use one table for the state and the metrics.
  - If the firmware has the numbers of the trip (for example the PTC temperature), add them as `safety.values`.
  - Add `first_heat.advice_code` (`check_plugs_then_swap`).
  - List every `error` code of the error responses as an enum in the document ([pb_httpd.c:648-670][db-policy-error] and the others).
  - Keep `safety.reason`, `first_heat.advice` and `message` for the Klipper helper and for logs. Mark them deprecated in the document.
- **Acceptance:** Each fault code has a value in the enum. A host test compares the state table and the metric table.
- **Test first:** The host test of the fault fixture expects `safety.code: "ptc_overtemp"`.
- **Depends on:** C2. Q1. **Size:** S.

### C6. `/api/v2/settings` with JSON

- **Problem:** `GET /settings` gives a flat object with the bounds as more keys ([pb_httpd.c:963-1017][db-settings]). `POST /settings` takes a query string and answers an error as plain text with no field code ([pb_httpd.c:1026-1060][db-settings-post]). A form cannot show an error next to its field.
- **Change:**
  - Add `GET /api/v2/settings`: each setting with its value, its bounds and its default.
  - Add `PATCH /api/v2/settings` with a JSON body. Keep the rule "one bad field changes nothing".
  - Answer an error as JSON: `{"error":"invalid_setting","field":"max","constraint":"maximum","limit":70}`.
  - Include the follow range, the boot mode and the new settings of C8 and C9.
  - Keep `/settings`. The capture tools read it (`docs/CAPTURES.md`). R2 moves them to the new route.
  - Add the JSON body to the httpd fuzz target and its corpus (`tests/fuzz`).
- **Acceptance:** Host tests of the parser cover each field and each error. The schema has each field. The C1 route check passes.
- **Test first:** A host test: `{"max": 99}`. It expects `invalid_setting` with `field: "max"`.
- **Depends on:** C2. Q5. **Size:** M.

### C7. JSON 404 for an unknown API route

- **Problem:** An unknown `GET /api/...` gives the HTML of the old page with status 200 ([dc_portal.c:715][dc-catchall]). An API client gets HTML.
- **Change:** At the end of `register_product_routes()`, register `/api/*` for GET and POST. It answers 404 with `{"error":"not_found"}`. Put the decision in a pure function. No dragon-core change is necessary.
- **Acceptance:** A host test of the pure function covers `/api/`, `/api/v2/x`, `/apix` and `/`.
- **Test first:** The host test for `/api/v2/x`.
- **Depends on:** C1. **Size:** S.

### C8. Sessions, a bearer token and a read-token setting

- **Problem:** The token protects only writes ([pb_httpd.c:112-209][db-auth]). Reads are open, with no setting. The old page keeps the token in local storage and asks with `prompt()`.
- **Change:**
  - Add the setting `read_auth` (default off). If it is on, each read needs a valid session or token, also `/metrics` and `/api/v2/events`. Change the contract check that keeps `/metrics` open ([check_api_v2_contract.sh:52-59][db-contract-metrics]).
  - Add `POST /api/v2/session` with `{"token": "..."}`. It sets the cookie `db_session` (`HttpOnly`, `SameSite=Strict`, `Path=/`). Add `DELETE /api/v2/session`.
  - Keep the sessions in RAM: at most 4, each with a random 128-bit ID. A reboot ends all sessions. A token change ends all sessions.
  - Accept `Authorization: Bearer TOKEN`. Keep `X-DragonBreath-Auth` for the Klipper helper.
  - A write with a session cookie also needs the custom header. The header stays the CSRF gate. The UI cannot read the token (the cookie is `HttpOnly`), so it sends `X-DragonBreath-Auth: web`.
  - A valid session with any non-empty header is OK. This case never counts as a wrong token for the lockout.
  - The portal routes and the firmware pages (`/console` reads `db_tok` from local storage, [dc_portal.c:469-471][dc-console-tok]) use `authorize()` → `pb_httpd_auth_ok()`. They must accept the session too.
  - Put the decision in `pb_auth_decide()` with new inputs. Keep the lockout rules.
  - If `read_auth` is on, the Prometheus job needs the bearer token. The Klipper helper must also send its token on GET and SSE requests. Check the helper source. If it does not, write it in the help text and in `docs/api-v2.md`.
  - Add the cookie and the bearer parser to the httpd fuzz target.
- **Acceptance:** Host tests cover each route class (read, write, setup AP) with the setting on and off. Each class has a test with a cookie, a bearer token, the header and no credential. The help text tells that the token and the cookie are clear text on the LAN.
- **Test first:** The host test "read with `read_auth` on and no credential gives 403". It must fail.
- **Depends on:** C1, C6. **Size:** L.

### C9. UI settings and the release identity

- **Problem:** The release check has no setting, and it never runs on fork builds (Q4). The temperature unit has no setting.
- **Change:**
  - Add the settings `ui.update_check` (default on) and `ui.temperature_unit` (`c` or `f`, default `c`) to C6.
  - Set `info.update.repo` from a CMake cache value. The fork default is `anyasabo/DragonBreath`.
  - Add `info.build`. If the version is a tag, it is `release`. Else it is `development`. The version logic is in [CMakeLists.txt:9-30][db-version].
- **Acceptance:** Host tests of the settings. The schema has the fields. A build that is not tagged reports `development`.
- **Test first:** A host test: a version `f304f50` gives `development`.
- **Depends on:** C6. Q3, Q4. **Size:** S.

### C10. Boot information in the state

- **Problem:** After a restart, the UI must tell why the heater is in Off ("The heater restarted at 21:30 after a power loss. It started in Off."). The state has `reset_reason`. It does not have the uptime or the result of the boot mode.
- **Change:** Add `boot` to the state: `reset_reason`, `uptime_s` and `boot_mode_result` (`off`, `auto_armed`, `auto_blocked_fault`, `auto_blocked_inhibited` or `auto_skipped_unclean_reset`). `pb_policy_apply_boot_mode()` returns `void` ([pb_policy.c:566-580][db-bootmode]). Store the result in the policy state.
- **Acceptance:** A host test for each result. The schema has the fields.
- **Test first:** A host test: boot mode `auto` with a latched fault. It expects `auto_blocked_fault`.
- **Depends on:** C2. **Size:** S.

## Phase 2: the UI skeleton, the build, the tests and CI

### B1. The Node project and the tools

- **Problem:** The repository has no Node project. The old page has no type check, no linter and no browser test.
- **Change:**
  - Add `web/` with `package.json`, `package-lock.json`, `.npmrc` and `web/.node-version` (Node 26.14.0). `.node-version` is the only Node pin. CI and the devspace read it.
  - Add the tools of the version table. Use the Prettier options of calibrarytracker: tabs, single quotes, no trailing commas, width 100, `prettier-plugin-svelte`.
  - `eslint.config.js` (flat format): `@eslint/js` recommended, `typescript-eslint` `strictTypeChecked`, `eslint-plugin-svelte` recommended. Add these rules: `no-explicit-any`, `no-floating-promises`, `no-empty-function`, and `no-restricted-globals` for `prompt`, `confirm` and `alert`.
  - `tsconfig.json` extends `@tsconfig/svelte` with `strict`, `noUncheckedIndexedAccess`, `exactOptionalPropertyTypes` and `noFallthroughCasesInSwitch`.
  - Run `svelte-check --fail-on-warnings`. The Svelte compiler then fails on its accessibility warnings.
  - npm scripts: `dev`, `build`, `check`, `lint`, `format`, `test:unit`, `test:e2e`, `all`. CI calls `npm run all` and copies no command.
  - Add a CI job `ui` to `.github/workflows/firmware-build.yml`: `actions/setup-node` with `node-version-file: web/.node-version`, `npm ci`, `npm run all`.
  - The empty shell has one `<h1>` and one Playwright test with an axe scan. The gate is zero violations from the start. No baseline is necessary.
  - Run the Playwright tests with Chrome for Testing from `$DEVSPACE_DEPS` in the devspace, and with the Playwright Chromium in CI.
- **Acceptance:** `npm run all` passes locally and in CI. If `package-lock.json` does not agree with `package.json`, `npm ci` fails. The size of the empty shell after gzip is in the commit message.
- **Test first:** The Playwright test expects the heading "DragonBreath". It fails before the shell exists.
- **Depends on:** nothing. **Size:** M.

### B2. Types from the OpenAPI document and a typed client

- **Problem:** The old page reads fields that the firmware does not always send. A missing field gives `undefined` with no error.
- **Change:**
  - `npm run gen` runs `openapi-typescript ../api/openapi.yaml -o src/api/schema.d.ts`. The output is not in git. `build`, `check` and `test` run `gen` first.
  - Add `src/api/client.ts`: a small `fetch` wrapper typed with the `paths` type. It has no runtime dependency.
  - Generate the request ID with `crypto.getRandomValues()`. `crypto.randomUUID()` needs a secure context, and the heater serves plain HTTP (old M4).
  - A unit test checks each fixture against the schemas with `ajv`.
- **Acceptance:** `npm run check` passes with no `any` and no `@ts-expect-error`. A fixture with a wrong type fails the unit test.
- **Test first:** A fixture with `"mode": 3`. The unit test must fail.
- **Depends on:** B1, C1. **Size:** S.

### B3. Fixtures, mocks and the dev server

- **Problem:** An agent must never use the real heater. Today the only way to see the page is a flash.
- **Change:**
  - Add `web/scripts/capture-fixtures.mjs HOST`. It sends GET requests only. It replaces `device_id`, `boot_id` and the SSIDs with placeholders, because the schema requires them. Only Anya runs it.
  - Until the heater runs the phase 1 firmware, take the state fixtures from the C2 host program. Then the new fields (`status`, `environment.printer`, `boot`) are in the fixtures. After the flash, Anya captures again.
  - Add `web/fixtures/` with one state for each scenario: OFF after a boot while the printer prints, AUTO armed, AUTO heating, Manual timed, Dry, fault, inhibited, setup AP mode. Start from Appendix A of the [old roadmap][dc-old-roadmap].
  - Add MSW handlers in `web/src/mocks/`, typed from the generated types. The event stream sends the fixture as a `state` event, then a `telemetry` event each 2 s, as the firmware does ([pb_httpd.c:881-920][db-sse]).
  - Add a fixture that stops the stream and a fixture that fails each request.
  - `npm run dev` starts Vite on `127.0.0.1` only. A query parameter selects the fixture, for example `?fixture=off-printing`.
  - Playwright uses the same handlers through `@msw/playwright`. A request to any other host fails the test.
  - Exclude the mocks from the production build. A test checks that the built file does not have the text `msw`.
- **Acceptance:** The Chrome DevTools MCP of the project opens each fixture from `npm run dev`. The Playwright tests use the handlers.
- **Test first:** A Playwright test that loads `?fixture=fault` and expects the text "Fault".
- **Depends on:** B2. **Size:** M.

### B4. The message catalog and the format functions

- **Problem:** A translation later is cheap only with each text in one place from the start (D12).
- **Change:**
  - Add `src/lib/i18n/en.ts`: a typed object of keys and English texts with named values. Add `t(key, values)` with `Intl.PluralRules`.
  - Add `src/lib/format.ts`. Temperatures use `Intl.NumberFormat` (`style: "unit"`, `celsius` or `fahrenheit`). Clock times use `Intl.DateTimeFormat`.
  - If the browser has `Intl.DurationFormat`, durations use it. Else they use hours and minutes from `Intl.NumberFormat`.
  - Add a unit test that parses each `.svelte` file with `svelte/compiler` and fails on a text node with a letter. ESLint and `eslint-plugin-svelte` have no rule for raw text.
- **Acceptance:** The raw-text test passes. A key that the code uses and the catalog does not have fails `svelte-check`. A key in the catalog that no code uses fails a unit test.
- **Test first:** A component with the text "Heating" in its markup. The raw-text test must fail.
- **Depends on:** B1. **Size:** S.

### B5. Security headers and the CSP

- **Problem:** The device sends no `Content-Security-Policy`, no `X-Content-Type-Options` and no `frame-ancestors` ([dc_portal.c:144-174][dc-spa-get]). The old page writes data from GitHub into `innerHTML`.
- **Change:**
  - A small Vite plugin calculates the SHA-256 hashes of the inline script and the inline style. It writes `dist/headers.json`.
  - The firmware sends, for the UI:
    - `Content-Security-Policy: default-src 'none'; script-src 'sha256-…'; style-src 'sha256-…'; img-src 'self' data:; connect-src 'self' https://api.github.com; base-uri 'none'; form-action 'self'; frame-ancestors 'none'`
    - `X-Content-Type-Options: nosniff`, `Referrer-Policy: no-referrer`, `Permissions-Policy: camera=(), microphone=(), geolocation=()`
  - The JSON routes also send `X-Content-Type-Options: nosniff`.
  - The ESLint rule `svelte/no-at-html-tags` keeps `{@html}` out of the source. The Svelte runtime can still use `innerHTML` for its templates. If the Playwright CSP test shows no violation with `require-trusted-types-for 'script'`, add it.
  - A `style-src` hash does not allow `style=` attributes. If the built file has them, the CSP test fails. Then remove them, or use `'unsafe-hashes'`, and write the reason.
  - The Playwright tests serve the built file with the same headers.
- **Acceptance:** The Playwright tests find zero `securitypolicyviolation` events. A change of the script without a new hash fails a test.
- **Test first:** A Playwright test with a wrong hash. It expects a violation and fails while the server sends no CSP.
- **Depends on:** B3. **Size:** M.

### B6. Node in the firmware CI jobs

- **Problem:** The firmware jobs use the action `espressif/esp-idf-ci-action`, whose container has no Node ([firmware-build.yml][db-ci-build]). After B7, each firmware build needs Node.
- **Change:** Move each firmware build job of `firmware-build.yml` and `release.yml` into the container `espressif/idf`, pinned by digest. Add `actions/setup-node` with `node-version-file: web/.node-version`. Keep the ccache settings. Install the devspace Node from the same file (`~/dotfiles/devspaces/prusa.sh`).
- **Acceptance:** All firmware jobs pass. `node --version` in the job log agrees with `web/.node-version`.
- **Test first:** A CI step that runs `node --version` before the build. It fails in the old container.
- **Depends on:** B1. **Size:** M.

### B7. Embed the UI in the firmware at `/next`

- **Problem:** The firmware embeds only the old page ([dc_ui/CMakeLists.txt][dc-ui-cmake]). The UI must be in the image to test it on a dev board.
- **Change:**
  - Add the component `components/db_ui`. Its CMake runs `npm ci` (after a lock change) and `npm run build` in `web/`, then `gzip -9 -n`, then `target_add_binary_data()`. It depends on the files of `web/src`, the lock and the files `web/*.config.ts`.
  - If `node` is missing or has a different major version than `web/.node-version`, CMake fails. The message tells how to fix it.
  - Generate a C header from `dist/headers.json` (B5) at build time.
  - Register `GET /next` in `register_product_routes()` (Q2), with the ETag and `Cache-Control` of the old page.
  - If the gzip file is more than 64 KiB, fail the build. Print the size in the build log.
  - If the image is more than 90 % of the app partition, fail the build.
  - Keep the image reproducible ([FORK.md:43-46][db-fork-checks]): a test builds the UI two times and compares the bytes.
  - Add the build commands to `CLAUDE.md` (the brief asks for this).
- **Acceptance:** `idf.py build` in the devspace and in CI makes an image with the UI at `/next`. On a dev board (not the heater), `curl /next` gives the gzip file with the headers of B5. Two builds give the same bytes.
- **Test first:** `tests/check_ui_budget.sh` with a fixture file of 70 KiB. It must fail.
- **Depends on:** B5, B6. Q2. **Repos:** DragonBreath. **Size:** L.

### B8. The list of packages in the bundle

- **Problem:** The SBOM must list the npm packages that are in the bundle (D16). `npm sbom --omit dev` does not give this list: in a Vite project `svelte` is a dev dependency, and many of its dependencies are only for the compiler.
- **Change:** A small Rollup plugin in `web/` reads the module IDs of the output chunk. It maps each ID under `node_modules` to its package name and version from `package-lock.json`. It writes `dist/bundle-packages.json` with the name, the version, the license, the purl and the resolved URL of each package.
- **Acceptance:** The list of the shell has `svelte` and no compiler package (for example `acorn` or `magic-string`).
- **Test first:** A unit test with a fixture module graph. It expects `svelte` and not `acorn`.
- **Depends on:** B1. **Size:** S.

### B9. The UI packages in the image SBOM

- **Problem:** `tools/sbom/sbom.sh` makes the SBOMs from the linked ESP-IDF components ([sbom.sh][db-sbom]). The bundle is in the image, but its packages are not in the SBOM, the license check or the Grype scan.
- **Change:**
  - At build time, write one esp-idf-sbom manifest for each package of B8 into the build tree of `db_ui`, for example `sbom_svelte.yml`. Each has `name`, `version`, `purl`, `license`, `url` and `supplier`. The files are not in git.
  - Reference them from the `sbom.yml` of `db_ui` with `virtpackages` or `manifests` (esp-idf-sbom 1.5.0 has both). Then the SPDX and the CycloneDX output, `esp-idf-sbom license` and `license_check.py` include them with no new merge step.
  - Check that Grype matches the `pkg:npm` purl. If esp-idf-sbom does not read a manifest from the build tree, write them into the component directory and ignore them in `.gitignore`.
  - Add the license text of each package (`node_modules/PKG/LICENSE`) to `licenses.txt` of the release.
  - The release already publishes the SPDX and the CycloneDX files ([release.yml:61-90][db-release-sbom]). No change is necessary there.
- **Acceptance:** The image SBOM of CI lists `svelte` with its purl. `license-check.txt` counts it. `licenses.txt` has the Svelte license text.
- **Test first:** `tests/test_ui_sbom.py`, next to [test_license_check.py][db-license-test]: a fixture package list with a `GPL-3.0-only` package. The license check must fail. A unit test checks that the CycloneDX output has `pkg:npm/svelte@VERSION`. The Grype match is not a unit test, because Grype needs its downloaded database. Check it once in the CI scan with a `svelte` 4.2.0 fixture: CVE-2024-45047 must be in the report, and the job passes.
- **Depends on:** B7, B8. **Size:** M.

### B10. The toolchain SBOM and the audit as warnings

- **Problem:** The build tools (Vite, the compiler, ESLint) do not go into the image, but a bad package in them can change the build.
- **Change:**
  - In the `ui` job, run `npm sbom --sbom-format cyclonedx` for the complete lock. That job installs Grype with `tools/ci/install-scanners.sh` and scans it, as the `build` job does for the image ([firmware-build.yml:271-301][db-ci-sbom]).
  - Run `npm audit`. Write its findings to the job summary. Neither step fails CI.
  - Publish the toolchain SBOM with each release as `dragonbreath-VERSION-ui-toolchain.cdx.json`. It is not part of the image SBOM.
- **Acceptance:** The job summary has a "UI toolchain" section. A known advisory in a dev dependency gives a warning and a green job.
- **Test first:** A fixture lock with a package version that has an advisory. The scan step must report it and exit with 0.
- **Depends on:** B1. **Size:** S.

### B11. Renovate for the npm dependencies

- **Problem:** [renovate.json][db-renovate] updates the actions, the containers, ESP-IDF and the Python tools. It has no rules for `web/`.
- **Change:**
  - `config:best-practices` already turns on the npm manager, pins dev dependencies, waits a minimum release age for npm and maintains lock files each week ([preset][renovate-preset]). Do not repeat these presets.
  - Add rules: group the non-major updates of the `web/` dev dependencies. Group `@playwright/test` with `@axe-core/playwright`. Group `svelte` with `svelte-check`, `prettier-plugin-svelte` and `eslint-plugin-svelte`.
  - Add `allowedVersions: "<6.1"` for `typescript`, with the peer reason in `description`. After `typescript-eslint` and `svelte-check` accept TypeScript 7, remove it.
  - If Renovate does not see the `espressif/idf` container digest of B6, add a regex manager for it.
  - The `nodenv` manager reads `web/.node-version`.
- **Acceptance:** `npx renovate-config-validator --strict` passes. A local dry run (`renovate --platform=local`) lists the dependencies of `web/package.json` and `web/.node-version`.
- **Test first:** The dry run before the change lists no TypeScript rule. After the change it shows the `allowedVersions` limit.
- **Depends on:** B1. **Size:** S.

## Phase 3: the main screen and a correct state

### S1. The shell, the navigation and the theme

- **Problem:** The old rail has icons with no text ([app.html:704-708][dc-app-rail]). Its connection dot has no text ([app.html:703][dc-app-conn-dot]). Its muted text has a contrast of 3.17:1 (old M2).
- **Change:**
  - Two places with text labels: Dashboard and Settings. A top bar on a wide screen, a bottom bar on a phone. Use `aria-current="page"`.
  - One `<h1>` with the device name, then `<h2>` for each section, and the landmarks `header`, `nav` and `main`.
  - The connection state as visible text: "Online", "No data for 25 s", "Offline".
  - Design tokens for the light and the dark theme in one CSS file. Use the system font, no web font, no image.
  - A unit test calculates the contrast of each text token on each background token: at least 4.5:1 for text and 3:1 for borders and focus rings.
- **Acceptance:** Zero axe violations at 320, 390 and 1280 px in both themes. The token test passes.
- **Test first:** The token test with a muted color of 3.17:1. It must fail.
- **Depends on:** B3, B4. **Size:** M.

### S2. The state store and stale data

- **Problem:** The old page shows old data with no mark (old M4: "Online" and "Heating" for 20 s with a stream that sends nothing).
- **Change:**
  - One store, in plain TypeScript with Svelte runes. It takes `state` and `telemetry` events. It drops a document with a lower `state_revision`. A new `boot_id` resets the store.
  - If no event comes for 10 s (5 telemetry periods), mark the data stale. Close the stream and poll `GET /api/v2/state` with a back-off.
  - When the data is stale, the UI shows the values with the label "Last known" and keeps only "Turn off" active.
- **Acceptance:** Unit tests with fake timers cover the order, a new boot, stale and back-off. A Playwright test with the stopped-stream fixture shows "Last known" within 12 s.
- **Test first:** The Playwright test with `page.clock`. It expects "Last known" after 10 s.
- **Depends on:** S1. **Size:** M.

### S3. The status card

- **Problem:** The old dashboard does not show the mode. OFF shows "Idle".
- **Change:**
  - Show the chamber temperature large, then four rows with labels: Mode, Action, Target (with its source), Reason. Use the C3 and C4 fields only. The UI does not derive a value that the firmware does not send.
  - Put the action line in a `role="status"` element.
  - Show the end time of a timed run as a clock time and as the time left.
- **Acceptance:** For each fixture, a Playwright test reads the four rows by their labels. The fixture "OFF while the printer prints" shows "Mode: Off" and "Reason: The mode is Off".
- **Test first:** That fixture test. It must fail.
- **Depends on:** S2, C3, C4. **Size:** M.

### S4. Commands: progress, result and sign-in

- **Problem:** The old page swallows errors (empty `catch` handlers) and asks for the token with `prompt()`.
- **Change:**
  - One function `runCommand()`. It disables the control and shows "Sending…". On success, it applies the `state` of the response and shows the result. A command that changes nothing (`off` in Off) does not change the revision, so do not wait for a new revision.
  - On an error, it shows the text for the `error` code next to the control, with how to fix it.
  - Use `role="status"` for a result and `role="alert"` for an error.
  - On a 403 `auth_failed`, show a sign-in form in the page: a password field with a visible label, `autocomplete="current-password"` and paste allowed (WCAG 3.3.8).
  - After the sign-in, send the command again, once, with its first `expected_revision`. If the state changed, the device answers 409, and the UI shows the new state.
  - A 403 `token_required` and a 429 `auth_locked` get their own texts. A sign-in cannot fix them.
  - On a 409 `revision_conflict`, load the state again and show it. Do not send the command again.
- **Acceptance:** For each command, a Playwright test with HTTP 500 finds the error next to the control. A test with HTTP 200 finds "Sending…", then the result. A 403 shows the form, and the command goes once after the sign-in.
- **Test first:** A failed "Clear fault" with HTTP 500. The test expects an error text.
- **Depends on:** S2, C5, C8. **Size:** M.

### S5. The mode control

- **Problem:** The old page has one page for each mode. A mode is a state, not a place.
- **Change:**
  - A segmented control "Off | Auto | Manual | Dry": radio buttons in a `fieldset` with a `legend`.
  - Off sends `off` at once, because it is safe.
  - Auto, Manual and Dry show their panel with one start button. A choice sends nothing. Two actions are necessary for heat.
  - If the start replaces a different active mode, a `<dialog>` asks first.
  - Keep "Turn off" visible in all modes.
- **Acceptance:** A selection of Manual sends no request. "Turn off" sends only `off`. Escape and Cancel in a dialog send nothing.
- **Test first:** A Playwright test that selects Manual and expects zero POST requests.
- **Depends on:** S4. **Size:** M.

### S6. Manual

- **Change:** Target (30 °C to `target.maximum_c`) and hours (1 to 24). "Start Manual heat" sends `power_on` with `hours`. The UI never starts a run without `hours`, so it never holds a lease. If AUTO is armed, the dialog says "AUTO starts again when the Manual run ends" ([pb_policy.c:1426-1431][db-restore]).
- **Acceptance:** The body has `target_c` and `hours`. The dialog text is correct with and without AUTO.
- **Test first:** A test with the fixture "AUTO armed". It expects the dialog with the AUTO text.
- **Depends on:** S5. **Size:** S.

### S7. AUTO

- **Change:**
  - Select the text from `environment.printer.chamber_target_available` (C4). With a chamber target: "AUTO heats to the chamber target of the printer during a print." Else, the filament zone text.
  - The buttons are "Arm AUTO" and "Turn AUTO off". Use the same names in the banners, the dialogs and the results.
  - Show the follow status (`below_min`, `above_max_clamped`, `above_max_ignored`) and the reason of C3.
  - If the Klipper helper is present, show why AUTO cannot heat, and disable "Arm AUTO".
  - Send `auto` with `target_c`, `bed_threshold_c` and `follow_bed`, as the old page does. If `environment.source_has_filament` is false, show the target and the bed threshold. If the printer sends no chamber target, show "Follow the bed for preheat". Pre-fill the values from `params`.
- **Acceptance:** The fixture with a chamber target shows the chamber text and "Arm AUTO". No text says "Preheat from bed" on that fixture. The body of `auto` has the three values.
- **Test first:** That fixture test.
- **Depends on:** S5, C4. **Size:** S.

### S8. Dry

- **Change:** Target and hours (1 to 12). The presets PLA, PETG, ABS and Nylon only fill in the values. "Start drying" sends `drying_start`. "Stop drying" sends `drying_stop`.
- **Acceptance:** A tap on a preset sends no request.
- **Test first:** A test that taps "PETG" and expects zero POST requests.
- **Depends on:** S5. **Size:** S.

### S9. The filter toggle

- **Change:** A button with `aria-pressed`. "Turn filter on" sends `filter` 100, "Turn filter off" sends `filter` 0. On a 409 `heater_busy`, show "The filter can run only while the heater is idle." next to it.
- **Acceptance:** A second tap sends `percent: 0`. "Turn off" does not change the filter.
- **Test first:** The second-tap test.
- **Depends on:** S4. **Size:** S.

### S10. Attention banners

- **Problem:** Nothing told Anya that the heater was OFF after a power loss while the printer printed ASA.
- **Change:** One banner area at the top of the main area. Each banner has a text and one fix button. Use `role="alert"` for a fault and `role="status"` for the others.
  - Fault latched: "The heater stopped: TEXT OF CODE." Button: "Clear fault".
  - The printer prints and the mode is not Auto: "The printer prints ASA, but the heater is Off." Button: "Set up AUTO". It opens the AUTO panel and sends nothing, because AUTO can heat at once during a print.
  - A restart in the last 30 min: "The heater restarted at 21:30 after a power loss. It started in Off." (C10)
  - Stale or offline data (S2).
  - A first-heat result that needs action (C5): a link to the sensors group.
- **Acceptance:** For each banner, a Playwright test with a fixture finds the text and the button. A state with no attention shows no banner.
- **Test first:** The fixture "OFF while the printer prints" expects the print banner.
- **Depends on:** S3, S4, C10. **Size:** M.

### S11. The live chart

- **Change:**
  - A plain SVG chart, no chart library. The chamber line and the target as a step line on one axis. The PTC as a number next to it, or on a second axis behind a toggle.
  - Clock times on the time axis. Keep the samples since the page opened (D9).
  - A text summary next to the chart, for example "Since 21:30: 27.1 to 48.9 °C, rising".
- **Acceptance:** A unit test of the scale: a PTC of 95 °C does not change the chamber axis. The summary changes with the data.
- **Test first:** The scale test with a chamber of 27 to 49 °C and a PTC of 95 °C.
- **Depends on:** S3. **Size:** M.

## Phase 4: the other features to parity

### F1. Settings groups with one Save

- **Change:** Each group is a `<form>` with one Save button, active only after a change. A Save sends one `PATCH /api/v2/settings` (C6) through `runCommand()`. A field error shows next to its field. The form shows the values that the device sends back.
- **Acceptance:** No setting saves without Save. A test changes a value, saves, and finds the echo of the device.
- **Test first:** A test that changes "Maximum target" and expects zero requests before Save.
- **Depends on:** S4, C6. **Size:** M.

### F2. Group "Safety"

- **Change:** Maximum target, communication watchdog, cooldown release, foldback cut (with its danger text), filtration band, heater method. The fixed cutoffs (105 °C PTC, 85 °C chamber) show as text, not as fields.
- **Acceptance:** Each field has a label, its bounds from the device and its unit. A foldback change opens a dialog.
- **Test first:** A test that reads the label "Maximum target" and its bounds.
- **Depends on:** F1. **Size:** M.

### F3. Group "AUTO and power loss"

- **Change:**
  - The follow range (minimum, maximum, above the maximum: clamp or ignore).
  - The boot mode as three radio buttons: "Stay off" (`off`), "Arm AUTO" (`auto`) and "Arm AUTO again after a restart in AUTO" (`last`).
  - The text under the boot mode: "Manual and Dry never start again after a restart. A latched fault keeps the heater off."
  - The filament zones, each input with a `<label>`. If the printer sends a chamber target, hide the zones.
- **Acceptance:** The fixture with `boot_mode: "off"` shows "Stay off" as selected. A Save sends `boot_mode`.
- **Test first:** The boot mode test.
- **Depends on:** F1, C4. **Size:** M.

### F4. Group "Sensors"

- **Change:** The calibration offsets with the live raw and corrected values. The thermistor swap. If the saved value is not the active value, it shows "Restart required". The first-heat result, its advice (C5), "Run the check again" and "Apply the swap", each with a dialog.
- **Acceptance:** A swap without a stored `wrong_roles` result shows the error text of the 409.
- **Test first:** The 409 test.
- **Depends on:** F1, C5. **Size:** M.

### F5. Group "Device"

- **Change:** LEDs, temperature unit (C9), theme (Auto, Light, Dark, in local storage), firmware version, device ID, inactive slot. "Restart", "Boot the other slot" and "Factory reset" each use a `<dialog>`. A factory reset needs the typed word "reset". The device refuses these while it heats: show that error.
- **Acceptance:** A factory reset sends nothing until the typed word is correct.
- **Test first:** The factory reset test.
- **Depends on:** F1, C9. **Size:** M.

### F6. Firmware update and the release check

- **Change:**
  - Upload a `.bin` with progress (`XMLHttpRequest` upload events). Then poll `GET /api/v2/info` until the new version answers, and load the page again.
  - The release check: if `ui.update_check` is on and `info.build` is `release`, ask GitHub at most once a day (the time is in local storage). Compare the versions as semver. Show the release name and the notes as text, not HTML.
  - For a development build, show "Development build. No update check."
- **Acceptance:** With the setting off, a test finds no request to a host that is not the device. A release name with `<img src=x onerror=…>` shows as text. A second load within a day sends no GitHub request.
- **Test first:** The once-a-day test.
- **Depends on:** F5, C9. Q4. **Size:** M.

### F7. Network, security and setup

- **Change:**
  - Wi-Fi scan and join (also a hidden SSID), AP settings.
  - Control token set and clear, the read-token setting (C8), sign in and sign out.
  - In AP mode (`network_mode: "ap"`), show the setup steps first.
  - The product sections come from the schema of `GET /api/v1/provisioning`: the control source, PrusaLink, Klipper, Bambu with discovery, syslog and NTP. Load this route only in two cases: AP mode, or the user opens the group.
- **Acceptance:** A page load in station mode sends no request to `/api/v1/provisioning`. The AP fixture shows the setup steps. Each product field has a label.
- **Test first:** The station-mode load test.
- **Depends on:** F1, C8. **Size:** L.

### F8. Event log and the firmware pages

- **Change:** The event log of `/api/v2/logs` with clock times from `uptime_ms` and the time of the response. Links to `/console`, `/diag`, `/km-config` and `/metrics`.
- **Acceptance:** A log entry shows a clock time, not ms.
- **Test first:** The clock time test.
- **Depends on:** S1, C10. **Size:** S.

### F9. Parity check

- **Change:** Add a table in `web/PARITY.md` from the feature parity section. Each row with "Stays" or "Changes" names its Playwright test.
- **Acceptance:** A unit test reads the table and finds each named test in `web/e2e/`.
- **Test first:** The unit test with one row that names a missing test.
- **Depends on:** F1 to F8. **Size:** S.

## Phase 5: accessibility verification

### A1. The full automatic matrix

- **Change:** Scan each screen, each open dialog, each banner and the sign-in form with axe. Use the tags `wcag2a`, `wcag2aa`, `wcag21a`, `wcag21aa` and `wcag22aa`. Use both themes and the widths 320, 390 and 1280 px. Add keyboard-only Playwright flows for each command, and tests for target size (2.5.8) and focus not obscured (2.4.11).
- **Acceptance:** Zero violations. Each command works with the keyboard only.
- **Test first:** A keyboard flow for "Arm AUTO".
- **Depends on:** phase 4. **Size:** M.

### A2. Lighthouse

- **Change:** Run Lighthouse 13 (mobile) on the built file with the mocks, through the Chrome DevTools MCP or the CLI. Fix each failed audit. Write the scores in `web/ACCESSIBILITY.md`.
- **Acceptance:** Accessibility 100 and Best practices 100. The old page had 78 and 96 (old M3).
- **Test first:** Not applicable. This is a measurement. A1 stays the gate.
- **Depends on:** A1. **Size:** S.

### A3. The manual audit

- **Change:** Do the manual checks of the web-quality accessibility skill on the dashboard, a command, a dialog and settings: keyboard only, VoiceOver on iOS or TalkBack on Android, text zoom to 200 %, reduced motion, forced colors. Write the steps, the date, the device and the result in `web/ACCESSIBILITY.md`.
- **Acceptance:** Each failure has a fix or a new item.
- **Test first:** Not applicable. Automatic tools find only a part of the barriers.
- **Depends on:** A1. **Size:** S.

## Phase 6: translation

### T1. Pseudo-localization

- **Change:** Generate a pseudo catalog `en-XA` from `en.ts` at test time: accented letters, text 40 % longer, and brackets. Run the main Playwright tests with it.
- **Acceptance:** Each visible text has the brackets. No text is clipped at 320 px.
- **Test first:** A component with a text that is not in the catalog. The test finds text without brackets.
- **Depends on:** B4, phase 4. **Size:** S.

### T2. Locales and the °F setting

- **Change:** Use `navigator.languages` for the locale, with English as the fallback. Convert to °F only for the display. Commands send °C.
- **Acceptance:** With `locale: "de-DE"`, a test finds "48,9 °C". With °F, the target 60 °C shows "140 °F", and the command still sends `target_c: 60`.
- **Test first:** The `de-DE` test.
- **Depends on:** C9, F5. **Size:** S.

### T3. A message for each code

- **Change:** A unit test reads each enum of `api/openapi.yaml`: action, reason, fault code, error code and printer state. It checks that `en.ts` has a message for each value.
- **Acceptance:** A new code in the document without a message fails the test.
- **Test first:** Add a code to a fixture copy of the document. The test must fail.
- **Depends on:** B4, C3, C5. **Size:** S.

## Phase 7: integrations

### I1. The versioning rule and a breaking-change check

- **Change:**
  - Write the rule in `docs/api-v2.md`: in a version, add only. A rename or a removal needs a new version.
  - In CI, compare `api/openapi.yaml` with the version of the last release tag with `oasdiff breaking`. A breaking change fails CI.
  - Read the source of the upstream `dragonbreath-klipper` helper and list the state fields that it reads. Add a test that the state keeps them. The list in [KLIPPER_DISTRIBUTION_INTEGRATION.md:235-239][db-klipper] is the Klipper status object of the helper, not its input.
- **Acceptance:** A removed field fails CI.
- **Test first:** Remove `state_revision` from a copy of the document. The check must fail.
- **Depends on:** C1. Q1. **Size:** S.

### I2. Home Assistant climate vocabulary

- **Problem:** `pb_ha` publishes only the modes `off` and `heat` ([pb_ha.c:202][db-ha-modes], [pb_ha.c:259][db-ha-mode]) and no action.
- **Change:**
  - Publish the modes `off`, `auto`, `heat` and `dry` as state, and an `action_topic` from `status.action` with the C3 mapping.
  - Accept the mode commands `off`, `heat` and `auto`. Do not accept `dry` as a command: a drying run needs a target and hours.
  - Today AUTO and Dry publish `heat`. The new values break a Home Assistant automation that expects `heat`. Write this in `CHANGELOG.md`.
  - Check the MQTT climate documentation of the current Home Assistant release first.
- **Acceptance:** A host test of the discovery payload and of the mapping.
- **Test first:** The host test expects `"modes":["off","auto","heat","dry"]`.
- **Depends on:** C3. **Size:** M.

### I3. mDNS

- **Problem:** `dc_wifi` advertises `_http._tcp` with no TXT records ([dc_wifi.c:94-100][dc-mdns]). A client cannot find a DragonBreath on the LAN.
- **Change:** Add the TXT records `product=dragonbreath`, `api=/api/v2`, `device_id` and `fw`. Do it in DragonBreath after the start of mDNS, so dragon-core does not change.
- **Acceptance:** On a dev board, `avahi-browse -rt _http._tcp` shows the records.
- **Test first:** A host test of the record builder.
- **Depends on:** nothing. **Size:** S.

### I4. A Prusa Connect Local module

- **Change:** A spike in a separate repository: a Connect Local extension (`module.yaml`) that reads `/api/v2/state` and shows the chamber, the mode and the action next to the printer. It finds the heater through I3 and uses a bearer token (C8). Its types come from `api/openapi.yaml`.
- **Acceptance:** A written result: it works, or a list of the gaps in Connect Local.
- **Test first:** A test of the state parser with the B3 fixtures.
- **Depends on:** C8, I1, I3. **Repos:** a new repository. **Size:** L.

## Phase 8: removal of the old page

### R1. The new UI at `/`

- **Change:**
  - Add an optional asset callback to `dc_portal_config_t` ([dc_portal.h:40-56][dc-portal-cfg]) in the dragon-core fork. DragonBreath gives the new UI for `/`, `/setup` and the catch-all. Keep the old page at `/legacy` for one release.
  - Delete the greps of the old page from `check_api_v2_contract.sh` ([lines 65-104][db-contract-spa]). F9 shows a Playwright test for each one.
- **Acceptance:** On a dev board, `/` gives the new UI with the B5 headers. The captive portal opens the setup steps on a phone.
- **Test first:** A host test of the route table: `/` maps to the `db_ui` asset.
- **Depends on:** phase 5. **Repos:** dragon-core, DragonBreath. **Size:** M.

### R2. The old page and its routes leave the image

- **Change:**
  - Make `dc_ui` an optional dependency of `dc_portal` in the dragon-core fork. DragonBreath drops `dc_ui` from [main/idf_component.yml][db-idf-comp].
  - Remove `/legacy` and `/api/v2/presets`. Move `tools/capture.py` and `docs/CAPTURES.md` to `/api/v2/settings`, then remove `/settings`.
  - If I1 allows it, remove `ui` and `capabilities` from `/api/v2/info`. Else keep them.
- **Acceptance:** The ELF has no symbol `_binary_dc_ui_app_html_gz_start`. The image is about 58 KB smaller. The C1 route check passes.
- **Test first:** A check in `tools/elf_check.py` for that symbol. It fails before the change.
- **Depends on:** R1. **Repos:** dragon-core, DragonBreath. **Size:** M.

### R3. Documents

- **Change:** Update `README.md`, `docs/USING_THE_HEATER.md`, `docs/FEATURES.md` and `CLAUDE.md` for the new UI. Remove the text about the old page.
- **Acceptance:** `rg -uuu -g '!.git' 'dc_ui|app.html' .` finds only the history in `CHANGELOG.md`.
- **Test first:** Not applicable (documents).
- **Depends on:** R2. **Size:** S.

## Phase 9: later items

| ID | Item | Reason to wait |
|----|------|----------------|
| L1 | A setting with a list of hosts for `frame-ancestors`, for Klipper users who embed the UI in Fluidd or Mainsail. | D10. |
| L2 | A second real language. Keep each catalog as a separate file that the device serves. Connect the catalogs to Weblate. | D12. Only when a translator volunteers. |
| L3 | Move `/diag` and `/console` into the UI. | Not necessary for parity. |
| L4 | A History place in the navigation (events and a longer chart). | D9: no history on the device now. |
| L5 | The firmware rewrite in Rust (decisions, "A rewrite is open"). `api/openapi.yaml`, the fixtures and the Playwright tests are its reference contract. | Decide after the new UI works. |

## Items from the skills that do not apply

| Skill item | Reason |
|------------|--------|
| SEO (robots, sitemap, meta description, structured data) | A home LAN device. No search engine can get to it. |
| HTTPS, HSTS, mixed content | The ESP32 serves plain HTTP on the LAN. C8 tells the user that the token is clear text. |
| Subresource integrity, CDN, preconnect, HTTP/2, code splitting | The UI is one file from flash with no third-party resource. |
| Image formats, lazy loading, font loading | The UI has no image and uses the system font. |
| Source maps in production | No source map goes into the flash. |
| Real-user monitoring and field data | One user, and no server for the data. |
| WebMCP and `llms.txt` | An agent must not control a heater. |
| The distinctive aesthetic of the frontend-design skill (typefaces, palette, hero, motion) | The brief asks for a plain, familiar UI. Only its writing rules apply: a button says what it does, an action keeps one name, an error tells what went wrong and how to fix it. |

[db-root]: https://github.com/anyasabo/DragonBreath/tree/f304f500d2365f768e5cb4c76624611154b611c2
[db-idf-comp]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/main/idf_component.yml#L28-L39
[db-state]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L257-L448
[db-auth]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L112-L209
[db-advice]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L431-L437
[db-safety]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L440-L446
[db-info-update]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L590-L594
[db-policy-error]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L648-L670
[db-sse]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L881-L920
[db-settings]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L963-L1017
[db-settings-post]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L1026-L1060
[db-routes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L1562-L1582
[db-portal-routes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/db_portal/db_portal.c#L957-L981
[db-auto-tick]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L1437-L1467
[db-watchdog-reason]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L1418-L1424
[db-restore]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L1426-L1431
[db-bootmode]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L566-L580
[db-fault-codes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_heater/include/pb_heater.h#L24-L36
[db-metrics-causes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_metrics/pb_metrics_fmt.c#L16-L29
[db-metrics-mode]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_metrics/pb_metrics_fmt.c#L398-L403
[db-ha-modes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_ha/pb_ha.c#L202
[db-ha-mode]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_ha/pb_ha.c#L259
[db-version]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/CMakeLists.txt#L9-L30
[db-partitions]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/partitions.csv#L11-L12
[db-contract]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tests/check_api_v2_contract.sh
[db-contract-metrics]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tests/check_api_v2_contract.sh#L52-L59
[db-contract-spa]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tests/check_api_v2_contract.sh#L65-L104
[db-sbom]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tools/sbom/sbom.sh#L32-L77
[db-license-test]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tests/test_license_check.py
[db-ci-sbom]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/.github/workflows/firmware-build.yml#L271-L301
[db-release-sbom]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/.github/workflows/release.yml#L61-L90
[db-renovate]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/renovate.json
[db-apidoc-other]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/docs/api-v2.md#L623-L766
[db-klipper]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/docs/KLIPPER_DISTRIBUTION_INTEGRATION.md#L235-L239
[db-fork-checks]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/docs/FORK.md#L43-L46
[dc-root]: https://github.com/anyasabo/dragon-core/tree/1a6a07727e1f097e30e48c87d28f324688ad8fbc
[dc-old-roadmap]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/docs/ui-roadmap.md
[dc-ui-cmake]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/CMakeLists.txt#L1-L18
[dc-spa-get]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L144-L174
[dc-builtins]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L687-L701
[dc-catchall]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L715
[dc-portal-cfg]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/include/dc_portal.h#L40-L56
[dc-mdns]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_wifi/dc_wifi.c#L94-L100
[dc-app]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html
[dc-app-conn]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2735-L2751
[dc-app-conn-dot]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L703
[dc-app-rail]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L704-L708
[dc-app-display]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1928-L1971
[dc-app-progress]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2599-L2603
[dc-app-chart]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1885-L1925
[dc-app-quick]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2771-L2773
[dc-app-setoff]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2655-L2661
[dc-app-filter]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2532-L2545
[dc-app-clear]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2827
[dc-app-lease]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2663-L2733
[dc-app-manual]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2884-L2910
[dc-app-auto]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2911-L3027
[dc-app-dry]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3028-L3033
[dc-app-drypresets]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3076-L3078
[dc-app-safety]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L952-L1057
[dc-app-method]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3271-L3281
[dc-app-cal]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3283-L3322
[dc-app-swap]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3339-L3368
[dc-app-zones]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2004-L2066
[dc-app-leds]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3324-L3337
[dc-app-theme]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1851-L1869
[dc-app-log]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3390-L3411
[dc-app-maint]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3413-L3439
[dc-app-setup]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1536-L1713
[dc-app-wifi]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1716-L1721
[dc-app-token]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3370-L3388
[dc-app-ota]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1724-L1744
[dc-app-release]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1745-L1767
[dc-app-console]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1722
[dc-app-identity]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1772-L1849
[renovate-preset]: https://github.com/renovatebot/renovate/blob/05fd27b8dbbf2df447169d6532010f4531fdefb4/lib/config/presets/internal/config.preset.ts#L4-L16
[db-uri-max]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/db_portal/db_portal.c#L993
[db-ci-build]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/.github/workflows/firmware-build.yml#L255-L270
[dc-console-tok]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L469-L471
[dc-app-autoarm]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3092-L3095
[dc-app-reset1]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1768
