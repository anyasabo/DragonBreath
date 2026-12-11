# Web UI roadmap: a new UI for DragonBreath

## Goal

A new web UI for the DragonBreath chamber heater replaces the old page of dragon-core (`components/dc_ui/www/app.html`). The source is in `web/`. The firmware embeds the built UI as one gzip file. The UI and the integrations use a new API, `/api/v3`.

The priorities of the brief ([`CLAUDE.md`](../CLAUDE.md)) rule each item:

1. Safety and a correct state. A heating action is never one accidental tap.
2. Accessibility: WCAG 2.2 AA in the light and the dark theme.
3. Maintainability: simple, typed, tested code.
4. A plain, familiar appearance.

## How to use this roadmap

- Commit each item on `fork`. If two agents work at the same time, each uses a branch `anya/ui-ITEM` and merges it into `fork`.
- Do the items of a phase in the order of their IDs, unless the dependencies allow a different order. Phases C and B can run in parallel.
- Write the test of the item first. Make sure that it fails. Then make the change.
- If an item changes an API field or a metric, change all of its users in the same item: `api/openapi.yaml`, the UI and the Grafana dashboard (`~/dotfiles/homeserver/files/monitoring/dashboards/dragonbreath.json`).
- Never send a request to the real heater or to a different LAN device. Never point a browser at it. Use the fixtures and the mocks. Only Anya captures fixtures from the heater.
- Do not build firmware on the laptop. Run one CPU-heavy job at a time on `nasty`.
- Sizes: S is less than 1 day, M is 1 to 3 days, L is more than 3 days.
- Line references are to DragonBreath [f304f50][db-root] and dragon-core [1a6a077][dc-root]. The firmware pins dragon-core 72261e2. It has the same `dc_ui`, and `dc_portal` adds the page callback of R1.

## Decisions

All by Anya, 2026-12-05.

- D1. A new UI from scratch, for DragonBreath only, in `web/` of the DragonBreath fork.
- D2. Svelte 5 with Vite (not SvelteKit), one HTML file through `vite-plugin-singlefile`. TypeScript `strict`, `svelte-check`, ESLint (`eslint.config.js`), Prettier, Vitest, Playwright with `@axe-core/playwright`. Follow the conventions of `anyasabo/calibrarytracker`.
- D3. The task runner builds the UI, then the firmware. CMake embeds `web/dist` with `target_add_binary_data()`, as `db_portal` embeds the favicon. The firmware build does not run npm. The build output is not in git. Releases and CI artifacts have it. A committed lock file. (Changed 2026-12-05.)
- D4. The UI and the integrations use `/api/v3`. `api/openapi.yaml` is its contract. CI checks it against the firmware. The UI generates its types from it.
- D5. Versioning: a breaking change goes into a new version. In a version, changes only add.
- D6. v3 uses machine codes, not sentences, and the Home Assistant climate vocabulary for mode and action.
- D7. v2 does not change. It leaves the image with the old page (phase R).
- D8. We own the firmware, the API, the metrics and the dashboard. Change a metric and the dashboard together.
- D9. A read token is a setting, off by default. The browser uses an `HttpOnly`, `SameSite=Strict` session cookie. API clients send a bearer token. No `prompt()`.
- D10. The release check: a device setting, on by default, at most once a day. Fork releases are tags `vX.Y.Z` in `anyasabo/DragonBreath`. A build that is not tagged shows "Development build. No update check."
- D11. No history on the device and no link to Grafana. The chart shows the data since the page opened.
- D12. `frame-ancestors 'none'`. A host list for embedding comes later (L1).
- D13. A preset only fills the Manual target. Start begins the run. One tap never starts heat. (Changed 2026-12-05.)
- D14. One message catalog, `Intl` for numbers, units and times, pseudo-localization as the proof. No second language now.
- D15. The temperature unit (°C or °F) is a device setting.
- D16. The UI needs a control for the boot mode (`off`, `auto`, `last`).
- D17. MSW in the browser for the UI tests and the dev server: stateful, typed from the OpenAPI types, with the fixtures. This is the convention of Vite and Playwright. No fake device server now. A mock server from the spec (Prism) is a later item for integration work (L7). (Changed 2026-12-05.)
- D18. The new UI is at `/next` until it has parity, then at `/`.
- D19. The image SBOM includes the npm packages of the bundle, with the same license check and Grype scan. Renovate updates the npm dependencies. Audit findings are warnings.
- D20. The v1 routes of dragon-core (provisioning, firmware update, logs, reset) stay in v1. The OpenAPI document lists them.
- D21. v3 has no lease and no heartbeat now. A lease later is an addition: a heat command with an optional lease in place of `hours`, and optional state fields. The policy has the lease code (`pb_policy_lease_t`), so R3 keeps it. (Changed 2026-12-05.)
- D22. The `dragonbreath_mode` labels change to the v3 names (`heat`, `dry`), with the dashboard (C4).
- D23. The Bambu discovery routes stay in v2 until R3 moves them to v3.
- D24. Until R3, the v2 and v3 event streams share one client limit.
- D25. `api/openapi.yaml` is the one source of v3. The firmware build generates the v3 route table and the code tables from it (`tools/gen_api_v3.py`). The UI generates its types from it. Handler bodies are hand-written, and host tests check their output against the schemas.
- D26. Logs use the field names of the Elastic Common Schema (ECS) by default: `@timestamp`, `log.level`, `message`, `event.code`, `event.action`.
- D27. The v3 AUTO settings have names that tell what they do. AUTO follows the chamber target of the printer. If the printer sends no chamber target, the bed preheat is a fallback. The state tells which source gives the target (`target.source`).
- D28. mise is the task runner and the tool pin. One `mise.toml` pins Node, uv and the CLI tools (oasdiff, Redocly) and defines the tasks. CI calls the same tasks (B0).
- D29. Device TLS is a later item (L6). Over 7 days the heater had about 77 KB free heap (`dragonbreath_heap_*`). The largest free block was 20 KB, and the minimum was 18 KB. An mbedTLS server connection needs about 40 KB with contiguous record buffers, so TLS needs a heap project first. `esp_https_server` uses the same handler API, so the handlers do not change. Rules now: the UI uses only relative URLs. If the request came over HTTPS, the session cookie gets `Secure`. A build option sets it for a TLS proxy. The CSP and the headers work on HTTP and HTTPS. New v3 code does not increase the heap use. Post-quantum key exchange on the device waits for [mbedTLS ML-KEM][mbedtls-mlkem]. A TLS proxy (Caddy on the home server, with X25519MLKEM768) is outside this repo.
- D30. A radio of the mode control never sends a command. The arrow keys move the selection of a radio group, so a keyboard person can go past Off by accident (WCAG 3.2.2, On Input). "Turn off" is the one control that stops a mode, with one name. The panels have no stop button: "Turn AUTO off" and "Stop drying" are not used. (Agent decision 2026-12-05, phase S. Changed S5, S7 and S8.)
- D31. The Manual presets are the temperatures of the classic page: 50, 55, 60 and 65 °C. Names of filaments do not fit Manual: the zone table gives PLA and PETG no chamber heat, and the Manual target starts at 30 °C. A preset above the maximum target is not shown. v3 has no route for the custom presets of `/api/v2/presets`. (Agent decision 2026-12-05, phase S.)
- D32. If a mode or a run is active, each start asks first in a `<dialog>`, also a start of the same mode. Example: a Manual run has 10 hours left, and one tap on "Start Manual heat" starts a new 2-hour run. "Turn off" is never disabled, also while it sends, because `off` is idempotent. A command stops after 10 s with "The heater did not answer". After a later state, the result or the error goes away. Only the newest send of a control shows its outcome. (Agent decision 2026-12-05, from the review after S5.)
- D33. If the printer source is not connected, the page does not read `printer.chamber_target_available`: it is false because the source sends no values. The AUTO text then tells both cases (a chamber target, else the filament zone), and the bed preheat stays visible. v3 already has `source_connected` and `printer.state`, so the API needs only a clearer description of the field, not a new field. A remembered availability from an earlier connection is also a guess: the printer or its firmware can change while it is offline. (Agent decision 2026-12-06, from the owner review of phase S.)
- D34. The group "Sensors" shows the reading of each sensor with its offset, not a raw value. The firmware adds the offset before the filter, so the reading minus the offset is not the raw value. A new raw field in v3 needs a second filter for each sensor. The reading with the offset is enough for a calibration against a reference thermometer. (Agent decision 2026-12-06, F4.)
- D35. With °F, the page converts only the values that it shows: the status, the chart, the banners and the texts. A settings group with fields in °C shows all its temperatures in °C, also in its texts: the cutoffs and the sensor readings. Each number field, its limits and its presets stay in °C, and the hint of each field names the unit. A field in °F needs a conversion back to °C with rounding, and the device then gets a value that the person did not type. T2 can change this with a test for each field. (Agent decision 2026-12-06, F5.)
- D36. Each design token is `light-dark(LIGHT, DARK)`, and `color-scheme` selects the theme. The theme setting of this browser sets `data-theme` on `<html>`. Thus the tokens are in one place, and a page with no script follows the system with no flash. (Agent decision 2026-12-06, F5.)
- D37. The product setup sections (`product_setup` of `GET /api/v1/provisioning`) show the labels and the descriptions of the device, in English. The page does not copy them into the message catalog, because the device adds and changes fields. The text around them is in the catalog. A v1 error shows its English message after a catalog sentence (D20). A v3 product setup with codes is future work. (Agent decision 2026-12-06, F7.)
- D38. `GET /api/v3/session` (an addition to v3) tells `token_set`, `token_required` and `signed_in`. It is open, as the login. The answer of a login already tells this. The page shows the sign-in, the sign-out and the token form from it, and never guesses the state from a 403. (Agent decision 2026-12-06, F7.)

- D39. The UI file has a hard limit of 96 KiB after gzip, and no target. The 40 KiB target and the 64 KiB limit had no real constraint. The release image uses about 1.37 MB of the 1.97 MB app partition. The device sends the page with an ETag, so a browser loads it again only after a firmware change. The limit stops an accidental large increase. `mise run size:ui` prints the gzip size of the page and of its main parts. CI has no size report now. (Anya, 2026-12-06.)
- D40. Settings has one page for each section, as in Home Assistant and Fluidd: Heating, Sensors, Network, Security, Device and firmware, Log. `#/settings` shows the list of the sections. `#/settings/SECTION` shows one section, and `#/settings/SECTION/GROUP` puts the focus on one group of it. On a phone, a section has a link back to the list. On a desktop, a side menu with the sections is next to the section. Each group keeps its own Save. Only the current section is on the page, so a hidden section never keeps an open dialog. A person can leave a section with an edit that is not saved. Then the page asks "Discard the changes in GROUP?", with the buttons "Discard" and "Stay". The ways to leave are the side menu, the list, the back button of the browser and the links of the places. "Stay" keeps the section and the edits, and the focus goes back to the control that started the navigation. "Discard" leaves and drops the edits. With no edit, the page does not ask. If the tab closes with an edit, `beforeunload` asks. (Anya, 2026-12-06. The details are agent decisions, changed after the review of F10. The dialog is a change of Anya after phase T: before it, an edit went away with no question.)
- D41. Two kinds of page text are not in the catalog. The first kind is the filament names of the Dry presets (`src/lib/presets.ts`), because they are the same in each language. The second kind is the English text of the device: the labels of the product setup (D37) and the lines of the firmware log. Each element with a text of the device has `lang="en"`. If the page has another language, a screen reader then reads this text with an English voice (WCAG 3.1.2). The test of the pseudo build skips these elements. (Agent decision 2026-12-06, T1.) Limit: the check removes each bracketed text with its values. A raw text in a value of a message (for example the English message of a v1 error in `network.refused`) is not found.
- D42. The locale of `Intl` is English with the region of the first language of the browser, for example `en-DE` for `de-DE`. The region sets the decimal mark and the clock: "48,9°C" and "15:05". The language stays English, because `Intl` also writes words ("hr", "sec", "Dec") into the English sentences of the catalog (D14). With `de-DE`, a duration was "3 Std., 0 Min." in an English sentence. (Agent decision 2026-12-06, after the review of T3. It changes the T2 acceptance from "48,9 °C" to "48,9°C". Accepted by Anya, 2026-12-06.)

- D43. Phase R has two steps. R1 and R2 come now. R3 comes only after Anya uses the new page on the heater. Until R3, the old page stays at `/classic` with its own routes and API v2, so Anya can go back to it. R4 comes after R3. (Anya, 2026-12-06.)

## Feature parity

The old page ([app.html][dc-app]) does these things for DragonBreath. The last column names the item of the new UI.

| Feature of the old page | Old route | New UI |
|-------------------------|-----------|--------|
| Live state, SSE with a poll fallback ([2735-2751][dc-app-conn]) | v2 `state`, `events` | Adds stale detection (S2) |
| Status text from a guess ([1928-1971][dc-app-display]) | v2 `state` | Mode, action, target, reason from the firmware (C4, S3) |
| Chamber, PTC and target | v2 `state` | S3 |
| Progress bar from 0 °C ([2599-2603][dc-app-progress]) | v2 `state` | Removed |
| Chart of 4 min, one axis for chamber and PTC ([1885-1925][dc-app-chart]) | v2 `state` | S11 |
| One-tap temperature presets ([2771-2773][dc-app-quick]) | v2 `presets` | Presets fill the Manual target only (D13, S6) |
| Edit the four quick-control presets ([920-931][dc-app-presets]) | v2 `presets` | Removed: fixed presets (D31) |
| Stop, which also turns the filter off ([2655-2661][dc-app-setoff]) | `off`, `filter` | "Turn off" sends only `off` (S5) |
| Filter, on only ([2532-2545][dc-app-filter]) | `filter` | A toggle (S9) |
| Clear fault ([2827][dc-app-clear]) | `clear_fault` | Fault banner (S10) |
| Lease heartbeat and warning ([2663-2733][dc-app-lease]) | v2 `heartbeat` | Removed: Manual is always timed (S6) |
| Manual: target, hours, Start, Stop ([2884-2910][dc-app-manual]) | `power_on` | S6 |
| AUTO: target, bed threshold, bed follow, arm, disengage, helper block ([2911-3027][dc-app-auto], [3092-3095][dc-app-autoarm]) | `auto` | S7 |
| Follow range ([2995-3027][dc-app-auto]) | `/settings` | F3 |
| Dry: presets, target, hours, Start, Stop ([3028-3033][dc-app-dry], [3076-3078][dc-app-drypresets]) | `drying_start`, `drying_stop` | Presets fill in values only (S8) |
| Safety, watchdog, cooldown, foldback, filtration band ([952-1057][dc-app-safety]) | `/settings` | F2 |
| Heater method ([3271-3281][dc-app-method]) | v2 `heater_method` | F2 |
| Calibration offsets ([3283-3322][dc-app-cal]) | v2 `calibration` | F4 |
| Thermistor swap ([3339-3368][dc-app-swap]) | `/settings` | F4, plus the first-heat result |
| Filament zones ([2004-2066][dc-app-zones]) | v2 `zones` | F3 |
| LEDs ([3324-3337][dc-app-leds]) | `/settings` | F5 |
| Theme Auto, Light, Dark ([1851-1869][dc-app-theme]) | local storage | F5 |
| Event log in ms since boot ([3390-3411][dc-app-log]) | v2 `logs` | Clock times (F8) |
| Firmware, IDs, inactive slot, Restart, Factory reset, Boot inactive slot ([3413-3439][dc-app-maint], [1768][dc-app-reset1]) | v2 `info`, `restart`, `factory-reset`, `boot-inactive`, v1 `system/reset` | F5 |
| Setup: provisioning and the product sections from a schema (source, PrusaLink, Klipper, Bambu discovery, syslog, NTP) ([1536-1713][dc-app-setup]) | v1 `provisioning*`, v2 `bambu/scan`, `bambu/discovered` | F7 |
| Wi-Fi scan and join, AP settings ([1716-1721][dc-app-wifi]) | v1 `provisioning/{scan,wifi,ap}` | F7 |
| Control token ([3370-3388][dc-app-token]) | v2 `token` | F7 |
| Firmware upload with progress ([1724-1744][dc-app-ota]) | v1 `system/update` | F6 |
| Release check ([1745-1767][dc-app-release]) | `api.github.com` | F6 |
| Console log ([1722][dc-app-console]) | v1 `system/logs` | A link to `/console` (F8) |
| Capability gating ([1772-1849][dc-app-identity]) | v2 `info` | Removed: one product |
| Boot mode, temperature unit | none | F3, F5 |
| Firmware pages `/diag`, `/console`, `/km-config`, `/metrics` ([db_portal.c:957-981][db-portal-routes]) | firmware | Links (F8) |

## Size budget

- The app partition is 1,966,080 bytes ([partitions.csv:11-12][db-partitions]). The release image is about 1.37 MB.
- The UI file has a hard limit of 96 KiB after `gzip -9 -n` (D39). The old page is 58,402 bytes. `tests/check_ui_budget.sh` has the limit and its reason.
- `mise run size:ui` builds the page. It prints the gzip size of the page, of the message catalog, of the 15 largest modules and of each npm package. A module size is the gzip size of the module alone, before minification: use it to compare modules.
- On 2026-12-06, after F9, the page is 60,409 bytes. The catalog is 8,351 bytes alone. The Svelte runtime is about 37 KB alone, the largest settings group (Wi-Fi and access point) 4,151 bytes.
- A later item: if the page comes near the limit, make it smaller with cheap changes. Candidates: remove repeated text of the catalog, for example a sentence in a dialog and again in a hint. Use shorter keys of the catalog. Use one component for the forms of the v1 routes.
- If the image is more than 90 % of the app partition, the build fails.

## Versions

Checked on 2026-12-05. When an item starts, check each version again with `npm view PKG version`. Write the reason next to each pin that is not the latest.

| Tool | Version | Note |
|------|---------|------|
| mise | v2026.12.3 | The task runner and the tool pins (`mise.toml`, B0) |
| jdx/mise-action | v5.5.0 | Pinned by SHA in the workflows |
| Node | 26.14.0 LTS | `mise.toml` |
| uv | 0.13.13 | `mise.toml` |
| Python | 3.15.2 | `mise.toml`. The pipx backend of mise installs a tool (gcovr) only with a Python of mise. `test:python` also uses it. |
| svelte, vite, @sveltejs/vite-plugin-svelte | 5.60.2, 8.4.1, 7.3.3 | |
| vite-plugin-singlefile | 2.3.4 | |
| typescript | 6.0.3 | Not 7.0.2. Track [svelte language-tools #3063][ts7-svelte] (TS 7 crashes `svelte2tsx` and `svelte-check`) and [typescript-eslint #10940][ts7-tseslint] (the parser needs `<6.1.0`). When both close, move to TS 7. |
| svelte-check | 4.7.9 | |
| eslint, @eslint/js, typescript-eslint | 10.16.0, 10.0.1, 8.74.0 | |
| eslint-plugin-svelte, svelte-eslint-parser, globals | 3.24.1, 1.13.0, 17.15.0 | |
| prettier, prettier-plugin-svelte | 3.10.2, 4.2.0 | |
| @tsconfig/svelte | 5.0.9 | |
| vitest | 5.1.2 | |
| @playwright/test, @axe-core/playwright | 1.65.2, 4.14.1 | |
| msw, @msw/playwright | 3.0.9, 0.7.0 | |
| openapi-typescript | 7.13.0 | Peer `typescript ^5.x`: add an npm `overrides` entry for 6.0.3, with this reason. |
| ajv, ajv-formats, yaml | 8.20.0, 3.0.1, 2.9.1 | The fixture test (B2): `date-time` needs ajv-formats, and yaml parses `api/openapi.yaml`. |
| @redocly/cli | 2.87.0 | |
| oasdiff | v1.42.0 | Go binary from GitHub releases, through `mise.toml` |
| lighthouse | 13.7.0 | |
| esp-idf-sbom | 1.5.0 | In `tools/sbom/sbom.sh` |

## Phase C: API v3 and the firmware

Repos: DragonBreath.

Design of the code: put the v3 handlers in `components/pb_httpd/pb_api_v3.c` and their JSON builders in `pb_api_v3_json.c`. The build generates the v3 route table and the code tables from `api/openapi.yaml` (D25). Both versions call the same `pb_policy`, `pb_auth` and body-reader functions. Do not rewrite v2 as a layer over v3: v2 leaves the image in R3, so a rewrite adds risk for no result. Do not change the v2 handlers.

### C1. The OpenAPI document, the route check and the version check

- **Change:**
  - Add `api/openapi.yaml` (OpenAPI 3.1) with `info.version: 3.0.0`. It describes `/api/v3`. List the v1 portal routes of dragon-core ([dc_portal.c:687-701][dc-builtins]) that the UI uses: provisioning, firmware update and logs.
  - Add `tests/check_openapi_routes.py`. It reads each `/api/v1` registration in the C source and compares the set with `paths`, in both directions. From C2, the build generates the `/api/v3` routes (D25), so the check fails for a `/api/v3` route that the source registers by hand. Only the wildcard 404 routes are in the source.
  - The same check counts the URI handlers against `max_uri_handlers` ([db_portal.c:993][db-uri-max], 48, with 42 in use: 14 of dc_portal, 21 of pb_httpd, 7 of db_portal). If fewer than 4 are free, it fails. It also counts the product routes against `ROUTES_MAX` of `pb_httpd.c` (48, 28 in use). Raise the limit to 80 in C2 and change the grep in `check_api_v2_contract.sh`.
  - Lint with `@redocly/cli lint`.
  - In CI, compare the document with the one of the last release tag that has it, with `oasdiff breaking`. A breaking change fails CI unless `info.version` has a new major number. `api/oasdiff-levels.txt` makes a removed optional response field an error: oasdiff rates it `info`.
  - Done: `mise run check:openapi` (`tests/check_openapi.sh`) runs the three checks, in CI (job `checks`) and locally. `mise.toml` has the oasdiff and Redocly versions (B0). `redocly.yaml` extends `recommended-strict`, so a lint warning fails. The tests are in `tests/test_openapi_routes.py`.
- **Acceptance:** A v1 route in the source and not in the document fails the check, and the reverse also. A v3 route in the source fails. A removed field fails `oasdiff`.
- **Test first:** A document without `/api/v3/state` and a source with it. The route check must fail.
- **Depends on:** nothing. **Size:** M.

### C2. The v3 module, `info`, `state` and the schema check

- **Change:**
  - Add the v3 module and register `GET /api/v3/info` and `GET /api/v3/state`.
  - `tools/gen_api_v3.py` reads `api/openapi.yaml` and writes two headers into the build directory (D25). The CMake file of `pb_httpd` runs it with the Python of ESP-IDF, which has PyYAML. The host tests and the fuzzers run it through `tests/gen_api_v3.sh`.
    - `pb_api_v3_routes.h`: one route for each `/api/v3` operation. The handler is `pb_v3_` and the `operationId` in snake case (`getState` gives `pb_v3_get_state`). A missing handler stops the link.
    - `pb_api_v3_codes.h`: a C enum and a string table for each named string enum of `components.schemas` (`Mode`, `FanReason`, `ErrorCode`, ...). The firmware sends only these strings. An inline enum in a v3 schema stops the generator.
  - `state` has `api_version: 3`, `device_id`, `boot_id`, `firmware` and `revision`. It also has `mode`, `target`, `run`, `heater`, `sensors`, `fan` and `params`.
  - `mode` is `off`, `auto`, `heat` or `dry`. Take the values from the policy snapshot, as `state_json()` does ([pb_httpd.c:257-448][db-state]). C3 to C6 add the other objects.
  - `target.source` tells what gives the target now: `none`, `manual`, `drying`, `filament_zone`, `printer_chamber` or `bed_preheat` (D27). `run.remaining_s` is the time to the device deadline of a Manual or Dry run, else `null`.
  - `params` has the values that each mode remembers: `heat.target_c`, `auto.bed_preheat.enabled`, `auto.bed_preheat.target_c`, `dry.target_c` and `dry.hours` (D27). The policy also keeps `auto_bed_threshold_c`, but the AUTO tick does not use it ([pb_policy.c:1437-1467][db-auto-tick]), so v3 does not show it. AUTO has no setting that turns off the printer chamber target: AUTO always follows it.
  - `info` has `api_version`, `device_id`, `firmware`, `build`, `network_mode`, `update.repo` and `inactive_slot`.
  - `build` is `release` or `development`, from the version logic of [CMakeLists.txt:9-30][db-version]. `update.repo` is a CMake cache value, default `anyasabo/DragonBreath`. `network_mode` is `ap` while the setup access point serves the page, else `station` (F7 needs it).
  - Register `/api/v3/*` for GET and POST last. It answers 404 `{"error":"not_found"}`. Changed: the route is now `/api/?*` for GET, POST, PUT, PATCH and DELETE. Thus each unknown `/api` path gets 404, also a path of API v2. A builder with no memory gives 500 `{"error":"internal"}`, never a part of a document.
  - Raise `max_uri_handlers` to 80 and `ROUTES_MAX` to 64.
  - A host program prints the documents for snapshot fixtures: OFF, AUTO armed, AUTO heating, Manual, Dry, fault, inhibited, setup AP. The builders are pure: they take all inputs in a struct, so the host build needs no getter stubs. Check each document against the schema with `additionalProperties: false`.
  - The program writes the documents to `api/fixtures/`, in git. If they are not current, the test fails. The UI reads them (B3).
  - Done: `sh tests/run_api_v3_host_test.sh` (`--update` writes the fixtures). The generator tests are in `tests/test_gen_api_v3.py`.
- **Acceptance:** The host test runs in the host-test job. A field that is not in the schema fails it.
- **Test first:** Add `"x": 1` to the state builder. The check must fail.
- **Depends on:** C1. **Size:** L.

### C3. The printer and the source

- **Change:** Add `printer` to the v3 state:
  - `state`: `printing`, `paused`, `idle`, `offline`, `not_configured` or `unknown`. Map it for each source of `dc_source.h`: PrusaLink, Klipper, Klipper MQTT, Bambu, Home Assistant and none. A source with no print state gives `unknown`.
  - `printing` and `paused` use the rules of the AUTO inputs of the source ([app_main.c][db-app-env], `db_prusa_auto.c`). Thus the page and AUTO see the same print state. PrusaLink `BUSY` and `ATTENTION` can come during a print, so they give `unknown`.
  - `chamber_target_available` (a boolean), `chamber_target_c`, `bed_target_c`, `material`, `source` and `source_connected`, in all modes. A source that is not connected gives `null` for each value.
  - `klipper_helper_present`.
  - Done: the pure functions are in `pb_api_v3_printer.c`. The host stubs of `dc_moonraker.h` and `dc_bambu.h` have the status types of the pinned dragon-core.
- **Acceptance:** A host test for each source maps each source state to one value.
- **Test first:** PrusaLink `PRINTING` with mode Off. It expects `printing` and `chamber_target_available: true`.
- **Depends on:** C2. **Size:** M.

### C4. The thermostat status

- **Change:**
  - Add a pure function `pb_policy_status()` (`pb_policy_status.c`) that returns an action and a reason from the snapshot and the printer state.
  - The codes are enums of `api/openapi.yaml`. The new component `pb_api` generates them for `pb_policy`, `pb_metrics` and `pb_httpd` (D25), so the API, the metrics and the logs use one vocabulary. `pb_api` also generates the route table of C2.
  - Add `status.action`: `off`, `idle`, `waiting`, `heating`, `holding`, `drying`, `cooling_down`, `filtering` or `fault`. The Home Assistant `hvac_action` mapping: `waiting` and `holding` to `idle`, `cooling_down` and `filtering` to `fan`, `fault` to `off`. The others have the same name.
  - Add `status.reason`. While the heater heats or holds, it is `null`. Else it is one code of this list:
    - `mode_off`, `no_print`, `no_printer_target`, `printer_offline`, `source_not_configured`
    - `target_below_follow_min`, `target_above_follow_max`, `klipper_helper_owns_heat`
    - `no_target`: the source gives no print state. HA and Klipper MQTT do not send one.
    - `fault_latched`, `inhibited`, `run_ended`
  - `holding`: a target is set, and the controller keeps the element off because the regulation temperature is at the target (`pb_heater_telemetry_t.holding`). Changed (2026-12-11): the old rule used a 2 °C band of the chamber sensor of the heater. In AUTO with the printer value, that rule showed `heating` while the relay was off.
  - The AUTO conditions are in [pb_policy.c:1437-1467][db-auto-tick].
  - Add `status.follow` from the follow status. C2 has the target source (`target.source`).
  - Add the metrics `dragonbreath_action{action}` and `dragonbreath_heat_reason{reason}`, in the form of `dragonbreath_mode` ([pb_metrics_fmt.c:398-403][db-metrics-mode]). Add a state timeline panel to the dashboard.
  - Change the `dragonbreath_mode` labels `power_on` and `drying` to `heat` and `dry` ([pb_metrics_fmt.c:10-12][db-metrics-modes]). Change each query of `~/dotfiles/homeserver/files/monitoring/dashboards/dragonbreath.json` that uses them, in the same item.
  - Done: `tests/run_policy_status_host_test.sh`. No query of the dashboard used the old labels. Only the description of the Mode panel changed.
- **Acceptance:** A host test covers each action and each reason. The dashboard shows the action. `rg -n 'power_on|drying' dragonbreath.json` finds no mode label.
- **Test first:** Mode Off, printer printing with a target. The test expects `off` and `mode_off`.
- **Depends on:** C3. **Size:** M.

### C5. Safety and first-heat as codes

- **Change:**
  - Add `safety`: `fault_latched`, `inhibited`, `code` and `values`. The codes are the labels of the metric `dragonbreath_fault` ([pb_metrics_fmt.c:16-29][db-metrics-causes], [pb_heater.h:24-36][db-fault-codes]). Use one table for the state and the metric.
  - The table is the enum `FaultCode` of `api/openapi.yaml` (D25). `pb_metrics_fmt.c` takes its labels from it. Static asserts check that it has the order of `pb_fault_reason_t` and `PB_METRICS_CAUSE_*`.
  - `values` has the limits of the code for the message of the page: `limit_c` (the cutoff of `ptc_overtemp` and `chamber_overtemp`, the smallest PTC rise of `heater_no_rise`) and `timeout_s` (`link_lost`). Else each is `null`.
  - Add `first_heat` with `state`, `stored`, `stock_hint` and `advice_code` (`check_plugs_then_swap`). v3 has no English text ([pb_httpd.c:431-446][db-safety]).
- **Acceptance:** A host test compares the code table of the state and of the metric.
- **Test first:** The fault fixture expects `safety.code: "ptc_overtemp"`.
- **Depends on:** C2. **Size:** S.

### C6. Boot information

- **Change:**
  - Add `boot` to the state: `reset_reason`, `uptime_s` and `boot_mode_result` (`off`, `auto_armed`, `auto_blocked_fault`, `auto_blocked_inhibited`, `auto_skipped_unclean_reset`).
  - `pb_policy_apply_boot_mode()` returns `void` ([pb_policy.c:566-580][db-bootmode]). The policy keeps the result in its state, and the snapshot copies it.
  - `reset_reason` uses the enum `ResetReason` of `api/openapi.yaml`. The metric `dragonbreath_reset_reason_info` and `/api/v2/info` take their labels from it: one table, with the same codes as before.
  - The generator fails on an enum value that is not a string. YAML 1.1 reads a bare `off` as `false`.
- **Acceptance:** A host test for each result.
- **Test first:** Boot mode `auto` with a latched fault. It expects `auto_blocked_fault`.
- **Depends on:** C2. **Size:** S.

### C7. Commands and events

- **Change:**
  - `POST /api/v3/command` with `request_id`, `expected_revision`, `actor` and `command`. The commands:
    - `off`. It also ends a drying run.
    - `auto` with an optional `bed_preheat` object: `enabled` and `target_c` (D27). Without it, AUTO keeps its remembered values. v2 keeps `follow_bed` and `bed_threshold_c`. v3 sends the remembered bed threshold to the policy.
    - `heat` with `target_c` and `hours`. Both are required.
    - `dry` with `target_c` and `hours`.
    - `filter` with `on`, and `clear_fault`.
  - `auto`, `heat`, `dry` and `clear_fault` need `expected_revision`, as in v2. `off` and `filter` do not: a stale client can always stop the heat. The schema has the same rule (`if` and `else`).
  - v3 has no lease and no heartbeat. Every heat run has a device deadline.
  - The response is `{"request_id", "state"}` with the v3 state. An error is `{"error": CODE, "request_id", "state"}`, with no `message`. The enum `ErrorCode` lists each code, also the auth codes.
  - Keep the replay cache rule of v2 ([pb_httpd.c:672-805][db-command]). v3 has its own cache, because the response documents differ.
  - `GET /api/v3/events`: SSE with `state` events on a revision change and `telemetry` events each 2 s ([pb_httpd.c:881-920][db-sse]). Share the client limit with v2. The v2 handlers do not change: `pb_httpd.c` adds functions for the auth check, the body read and the stream slots.
  - The parser is pure (`pb_api_v3_command.c`) and has a host test. The valid bodies are fixtures of the kind `command`. The rejected bodies are fixtures of the kind `command_invalid`, and the schema check expects each one to fail `CommandRequest`. Thus the parser and the schema agree.
- **Acceptance:** Host tests of the parser for each command and each error. The fuzz target of httpd (`tests/fuzz`) gets the v3 command body.
- **Test first:** `heat` without `hours`. It expects 400 `invalid_command`.
- **Depends on:** C2. **Size:** M.

### C8. Settings and zones

- **Change:**
  - `GET /api/v3/settings`: each setting with `value`, `min`, `max` and `default`. The settings:
    - the safety values of `/settings` ([pb_httpd.c:963-1017][db-settings]), the follow range, `boot_mode`, `leds_enabled`
    - the thermistor swap, the calibration offsets, the heater method
    - `ui.update_check` (default on) and `ui.temperature_unit` (`c` or `f`)
  - The names tell the unit: `max_target_c`, `comms_timeout_s`, `cool_release_c`, `foldback_cut_c` (`null` is auto, the value of the board), `filter_temp_c`, `follow_min_c`, `follow_max_c`. v2 keeps its names (`max`, `comms_ms`, `fb_cut`).
  - The limits and defaults come from the constants of `pb_heater`, `pb_policy` and `pb_ntc`. The schema has only the types: the device reports the limits.
  - `PATCH /api/v3/settings` with a JSON body. One bad field changes nothing. An error is `{"error":"invalid_setting","field":"max_target_c","constraint":"maximum","limit":70}`. v2 clamps a value out of range. v3 rejects it.
  - The apply step calls the setters of v2 in the order of v2. A lower `max_target_c` also lowers the follow range.
  - The device stores the `ui` settings in NVS. It does not use them.
  - `POST /api/v3/first-heat` with `{"action": "rerun"}` or `{"action": "apply_swap"}`. `apply_swap` without a stored `wrong_roles` result gives 409 `no_wrong_roles_result`.
  - `GET` and `PUT /api/v3/zones`. A PUT has `zones` (set or add) and `remove` (custom zones only). It is all or nothing, as the PATCH.
  - The parsers are pure (`pb_api_v3_settings.c`) and have host tests. Add the JSON bodies to the httpd fuzz target, with the methods PUT and PATCH.
- **Acceptance:** Host tests of the parser for each field and each error.
- **Test first:** `{"max_target_c": 99}`. It expects `invalid_setting` with `field: "max_target_c"`.
- **Depends on:** C2. **Size:** M.

### C9. Sessions, the bearer token and the read token

- **Change:**
  - Add the setting `read_auth` (default off). If it is on and a token is set, each read needs a session or the token, also `/metrics`. With no token, reads stay open. The gate is in the route wrapper of `pb_httpd.c` (`read_reject()`), so it covers each product route and the v2 handlers do not change. The check of `/metrics` ([check_api_v2_contract.sh:52-59][db-contract-metrics]) now asserts that the wrapper has the gate and that `/metrics` has no check of its own.
  - `POST /api/v3/session` with `{"token": ...}` sets the cookie `db_session` (`HttpOnly`, `SameSite=Strict`, `Path=/`). `DELETE` ends it. With no token set, `POST` gives 409 `token_required`. The login also needs the header `X-DragonBreath-Auth` with any value. Thus a cross-site page cannot send wrong tokens and lock out the integrations.
  - The contract lists the read gate: each v3 GET can give 403 `auth_failed` or 429 `auth_locked`. `/api/v3/info` is also gated. A 403 tells the UI to show the sign-in.
  - Keep at most 4 sessions in RAM, each with a random 128-bit ID (`esp_random()`). A fifth session ends the oldest. A reboot or a token change ends all sessions. The table is 84 bytes of static memory. The header buffers are on the stack of the httpd task. Thus the heap use does not increase (D29).
  - If a TLS proxy sends `X-Forwarded-Proto: https`, the cookie gets `Secure` (D29). The build option `DB_SESSION_COOKIE_SECURE` always sets it. With `esp_https_server` later, a request on the TLS server also gets it.
  - Accept `Authorization: Bearer TOKEN` and `X-DragonBreath-Auth`.
  - A write with a session also needs the header `X-DragonBreath-Auth` with any value: the CSRF gate. The UI sends `web`. A valid session never counts as a wrong token for the lockout, and it skips the lockout.
  - The portal routes and the pages `/console` and `/diag` ask `pb_httpd_auth_ok()` through `authorize()`, so they accept a session with the header. `/console` reads its token from local storage ([dc_portal.c:469-471][dc-console-tok]). The dragon-core portal routes are not product routes, so `read_auth` does not cover their reads. A change of dragon-core is a later item.
  - `POST /api/v3/token` sets or clears the token, with the rules of v2.
  - Put the decision in `pb_auth_decide()` with the new inputs ([pb_httpd.c:112-209][db-auth]). The cookie and bearer parsers and the session table are pure, in `pb_auth.c`. Add the headers `Cookie` and `Authorization` and the method DELETE to the fuzz target.
  - The help text tells that the token and the cookie are clear text on the LAN, and that Prometheus then needs the bearer token.
- **Acceptance:** Host tests cover reads, writes and setup-AP requests, with the setting on and off, with a cookie, a bearer token, the header and nothing.
- **Test first:** A read with `read_auth` on and no credential. It expects 403.
- **Depends on:** C8. **Size:** L.

### C10. Logs and device actions

- **Change:** `GET /api/v3/logs`. Each entry uses the ECS field names (D26): `@timestamp` (if the clock is set), `log.level`, `message`, `event.code` and `event.action`, and `uptime_ms`. The syslog output does not change in phase C. A later item changes it to ECS. `POST /api/v3/device/restart`, `/api/v3/device/boot-inactive` and `/api/v3/device/factory-reset` (body `{"confirm":"factory-reset"}`). Keep the v2 rule: the device refuses them while it heats.
  - Done: the event ring has no level and no code, so each entry has `log.level` `info` and `event.code` null. `event.action` is the prefix of the text before the first colon (`btn`, `printer`), or null. A later item adds codes to the producers of `dc_evlog`.
  - Done: `@timestamp` is the wall time now minus the age of the entry, or null before SNTP sets the clock. The page never guesses a time.
  - Done: an accepted action gives 202 `{"action": ...}`, then the device restarts after 1.2 s, as v2. "Heats" means armed, as v2: a mode other than Off, or the relay on. `boot-inactive` also keeps the v2 refusals `fault_latched` and `empty_slot`.
- **Acceptance:** Host tests of the refusal while the heater heats.
- **Test first:** A restart while the heater heats. It expects 409 `heater_active`.
- **Depends on:** C7. **Size:** S.

## Phase B: the skeleton, the build, the tests and CI

### B0. mise: the task runner and the tool pins

- **Change:**
  - Add `mise.toml` at the root. It pins Node, uv and the CLI tools (oasdiff, `@redocly/cli`). It defines the tasks `build`, `test` and `check`. Sub-tasks: `build:ui`, `build:firmware`, `test:host`, `test:fuzz`, `check:openapi` and `check:api-v2`.
  - Move each inline CI step of `firmware-build.yml` and `release.yml` into a task. CI installs the tools with `jdx/mise-action` (pinned by SHA) and calls the same tasks.
  - The ESP-IDF container step calls the same script as `mise run build:firmware`.
  - Inside `web/`, the npm scripts stay, and mise calls them. The Node version is only in `mise.toml`: `web/` has no `.node-version`.
  - The devspace script (`~/dotfiles/devspaces/prusa.sh`) installs the tools with `mise install`. It replaces the separate oasdiff install.
  - Write the commands in `CLAUDE.md`.
  - Done: `mise.lock` has the URL and the SHA-256 of each tool for each platform. The npm and pipx tools also lock their dependencies in `.mise/locks/`. `mise tasks` lists the tasks, also `test:python`, `test:coverage`, `check:workflows`, `check:cppcheck` and `check:firmware`. B1 adds `build:ui` and `test:ui`.
  - Done: `tools/build-firmware.sh PROFILE ...` builds each profile of CI, and `tools/check-firmware.sh` has the ELF checks. The ESP-IDF container steps call these scripts. The release profile builds in `build-release/`, in CI and in `release.yml`.
  - Done: `tests/check_workflows.py` (`check:workflows`) also fails on an action that is not pinned by SHA. A CI-only script (a tool install, the job summary, the release) is in `tools/ci/`.
  - Done: the container jobs install only the mise tools that they use (`install_args`), and set `MISE_TASK_RUN_AUTO_INSTALL=false`.
  - Done: `mise.toml` also pins Python, for the pipx tools and the Python tests.
  - Done: esptool 5.7.0 has only a source package, and the pipx backend of mise installs only wheels. Thus `tools/ci/esptool-requirements.txt` locks esptool and its dependencies with hashes, and `tools/ci/release-package.sh` installs them with `uv pip install --require-hashes`.
  - Done: each job sets up mise with `.github/actions/setup-mise`. It reads the mise version from `min_version` of `mise.toml`. With `install_args`, `jdx/mise-action` adds `--locked`, so a tool version that `mise.lock` does not have fails CI. `mise.toml` does not set `locked = true`, because that setting also applies to the global tools of a developer.
  - Decision: `min_version` is 2026.12.2, the version of the devspace image (apt), not 2026.12.3. Thus CI and the devspace use the same mise. When the image gets a new mise, change `min_version`.
  - Done: `check:workflows` also rejects a command substitution, a redirection and `..` in a script path. It rejects a step `shell:` other than `bash` or `sh`, and a reusable workflow with no SHA pin. It also checks the local actions in `.github/actions/`.
- **Acceptance:** `mise run check` and `mise run test` pass locally and in CI. No CI step has a test or build command that is not a task.
- **Test first:** A check script reads the `run:` lines of the workflows. It fails on a line that is not `mise run` or a task script. It fails before the change.
- **Depends on:** nothing. **Size:** M.

### B1. The Node project and the tools

- **Change:**
  - Add `web/` with `package.json`, `package-lock.json` and `.npmrc`. Add the tools of the version table. The Node version is in `mise.toml` (B0).
  - Prettier as in calibrarytracker: tabs, single quotes, no trailing commas, width 100, `prettier-plugin-svelte`.
  - `eslint.config.js`: `@eslint/js` recommended, `typescript-eslint` `strictTypeChecked`, `eslint-plugin-svelte` recommended. Add `no-explicit-any`, `no-floating-promises`, `no-empty-function`, and `no-restricted-globals` for `prompt`, `confirm` and `alert`.
  - `tsconfig.json` extends `@tsconfig/svelte` with `strict`, `noUncheckedIndexedAccess`, `exactOptionalPropertyTypes` and `noFallthroughCasesInSwitch`.
  - `svelte-check --fail-on-warnings`, so the accessibility warnings of the compiler fail.
  - npm scripts: `dev`, `build`, `check`, `lint`, `format`, `test:unit`, `test:e2e`, `all`.
  - A CI job `ui` in `firmware-build.yml`: `jdx/mise-action`, then `mise run build:ui` and `mise run test:ui`. These tasks run `npm ci` and `npm run all`.
  - The shell has one `<h1>` and one Playwright test with an axe scan. The gate is zero violations.
  - Playwright uses its own Chromium headless shell, in the devspace and in CI. In the devspace, `PLAYWRIGHT_BROWSERS_PATH` is `$DEVSPACE_DEPS/ms-playwright`, so a reset keeps it. (Changed 2026-12-05: one browser for CI and local runs. The Chrome for Testing of `$DEVSPACE_DEPS` stays for the Chrome DevTools MCP.)
  - Write the commands in `CLAUDE.md`.
  - Done: `tools/ui.sh build|test` is the script of `build:ui` and `test:ui`. `mise run build` runs `build:ui`, then `build:firmware`. `mise run test` includes `test:ui`.
  - Done: `.npmrc` sets `ignore-scripts=true`: no package of the lock needs an install script. The dev dependencies have exact versions, as `config:best-practices` of Renovate pins them.
  - Done: ESLint also has `no-restricted-properties` for `window.prompt`, `window.confirm` and `window.alert`, and `svelte/no-at-html-tags` (B5).
- **Acceptance:** `npm run all` passes locally and in CI. Write the gzip size of the shell in the commit message.
- **Test first:** The Playwright test expects the heading "DragonBreath".
- **Depends on:** B0. **Size:** M.

### B2. Types and a typed client

- **Change:**
  - `npm run gen` runs `openapi-typescript ../api/openapi.yaml -o src/api/schema.d.ts`. The output is not in git. `build`, `check` and `test` run `gen` first.
  - `src/api/client.ts`: a small `fetch` wrapper typed with `paths`. No runtime dependency. It uses only relative URLs, so the UI works on HTTP and HTTPS (D29).
  - Make request IDs with `crypto.getRandomValues()`. `crypto.randomUUID()` needs a secure context, and the heater serves plain HTTP.
  - A unit test checks each fixture against the schemas with `ajv`. The C2 host test also checks them, with `jsonschema`.
  - Done: `client.ts` has `get(path)`, `send(method, path, body)`, `del(path)` and `newRequestId()`. A result is `{ok: true, data}` or `{ok: false, error}`, with the types of the 2xx and the error responses of the operation. A network failure gives status 0. A write sends the header `X-DragonBreath-Auth: web` (C9).
  - Done: `api/fixture-schemas.json` maps each fixture kind to its schema. `tests/check_api_v3_schema.py` and `src/api/fixtures.test.ts` read it. The host test writes `api/fixtures/` again with `--update`, so the map is not in that directory.
  - Done: `package.json` has an npm `overrides` entry for the TypeScript peer of openapi-typescript, with the reason in the `//` field.
- **Acceptance:** `npm run check` passes with no `any` and no `@ts-expect-error`.
- **Test first:** A fixture with `"mode": 3`. The unit test must fail.
- **Depends on:** B1, C1. **Size:** S.

### B3. Fixtures, mocks and the dev server

- **Change:**
  - `api/fixtures/` has the documents of the C2 host program. The UI reads them from there: one copy.
  - `web/scripts/capture-fixtures.mjs HOST` sends GET requests to `/api/v3` only. It replaces `device_id`, `boot_id` and the SSIDs with placeholders. Only Anya runs it, after the heater has the phase C firmware.
  - MSW handlers in `web/src/mocks/`, typed from the generated types. The event stream sends a `state` event, then a `telemetry` event each 2 s.
  - A fixture that stops the stream and a fixture that fails each request.
  - `npm run dev` starts Vite on `127.0.0.1`. `?fixture=NAME` selects the fixture.
  - Playwright uses the same handlers through `@msw/playwright`. A request to a different host fails the test.
  - A test checks that the built file does not have the text `msw`.
  - Done: the fixture names are the state documents of `api/fixtures/state/`, `stream_stopped` and `offline`. `stream_stopped` sends one `state` event, then the next connection stays open with no event. `offline` answers 500 `internal` to each request.
  - Done: `@msw/playwright` uses `page.route()`. A routed response goes to the page only with a complete body. Thus Playwright uses the stream mode `batch`: each connection gets a `state` and a `telemetry` event, then `retry: 2000`, and the `EventSource` connects again. The dev server uses `live`: one open stream with a `telemetry` event each 2 s.
  - Done: the handlers write the event stream with a `ReadableStream`. The `sse()` handler of MSW needs a global `EventSource`, which Node does not have.
  - Done: for `vite dev` only, a Vite plugin starts `src/mocks/dev.ts` in place of `src/main.ts`. Thus a build never sees the mocks, and an e2e test checks that `dist/index.html` has no text `msw`.
  - Done: the page shows the action of one `GET /api/v3/state`, with its catalog text. S2 replaces it with the event stream.
  - Done: `capture-fixtures.mjs` reads `info`, `state`, `settings` and `zones`, not `logs`: the log text can name a network. It writes to `captures/` (ignored by git). `scripts/redact.mjs` has the placeholders and a unit test.
- **Acceptance:** The Chrome DevTools MCP of the project opens each fixture from `npm run dev`.
- **Test first:** A Playwright test that loads `?fixture=fault` and expects "Fault".
- **Depends on:** B2, C2. **Size:** M.

### B4. The message catalog and the format functions

- **Change:**
  - `src/lib/i18n/en.ts`: a typed object of keys and English texts with named values. `t(key, values)` uses `Intl.PluralRules`.
  - `src/lib/format.ts`. Temperatures use `Intl.NumberFormat` with `style: "unit"`. Clock times use `Intl.DateTimeFormat`. If the browser has `Intl.DurationFormat`, durations use it. Else they use hours and minutes.
  - A unit test parses each `.svelte` file with `svelte/compiler` and fails on a text node with a letter. ESLint has no rule for this.
  - Done: the order is B4 before B3: the B3 test needs the catalog text "Fault".
  - Done: the types of `t()` take the `{names}` of the message, so a missing value also fails `svelte-check`. A plural message has the forms of `Intl.PluralRules` and selects one with `{count}`.
  - Done: the raw-text test also fails on a static `aria-label`, `title`, `alt`, `placeholder` or `label` with a letter.
  - Done: the unused-key test looks for each key as a literal in the code. Thus a map from an API code to a key has each key as a literal, typed against the generated enum.
- **Acceptance:** An unknown key fails `svelte-check`. A key that no code uses fails a unit test.
- **Test first:** A component with the text "Heating" in its markup. The raw-text test must fail.
- **Depends on:** B1. **Size:** S.

### B5. Security headers and the CSP

- **Change:**
  - A Vite plugin writes `dist/headers.json` with the SHA-256 hashes of the inline script and style.
  - The firmware sends for the UI: `Content-Security-Policy: default-src 'none'; script-src 'sha256-…'; style-src 'sha256-…'; img-src 'self' data:; connect-src 'self' https://api.github.com; base-uri 'none'; form-action 'self'; frame-ancestors 'none'`, `X-Content-Type-Options: nosniff`, `Referrer-Policy: no-referrer` and `Permissions-Policy: camera=(), microphone=(), geolocation=()`.
  - The v3 JSON routes send `X-Content-Type-Options: nosniff`.
  - `svelte/no-at-html-tags` keeps `{@html}` out of the source. The Svelte runtime can use `innerHTML` for templates. If the CSP test shows no violation with `require-trusted-types-for 'script'`, add it.
  - A style hash does not allow `style=` attributes. If the built file has them, the CSP test fails. Then remove them, or use `'unsafe-hashes'` with the reason.
  - The Playwright tests serve the built file with the same headers.
  - Done: `web/scripts/csp.ts` writes `dist/headers.json` after the inline step of `vite-plugin-singlefile`. If the page has a `style=` attribute or an external script, the build fails. `vite preview` sends the file with the page.
  - Done: the CSP also has `require-trusted-types-for 'script'; trusted-types svelte-trusted-html`. Svelte 5 sets its templates through this policy. The e2e tests show no violation, and a test shows that `innerHTML` with a string fails.
  - Done: an auto fixture of `e2e/fixtures.ts` fails each Playwright test with a `securitypolicyviolation` event.
  - Done: the v3 JSON routes send `nosniff` since phase C (`v3_headers()` in `pb_api_v3.c`). If a v3 response has no `nosniff`, the fuzz target `fuzz_httpd` fails.
  - Done: the firmware sends the UI headers of `dist/headers.json` with the page at `/next` in B7, because B7 adds the page to the firmware.
  - Done: the page sends no `Referer` header. Thus the mock handlers have absolute URLs in Playwright, because `@msw/playwright` resolves a relative path against the `Referer`.
- **Acceptance:** Zero `securitypolicyviolation` events. A changed script with an old hash fails a test.
- **Test first:** A Playwright test with a wrong hash expects a violation.
- **Depends on:** B3. **Size:** M.

### B6. The UI build in the firmware CI jobs

- **Change:** In each firmware job of `firmware-build.yml` and `release.yml`, run `mise run build:ui` on the runner before the ESP-IDF step. The ESP-IDF step reads `web/dist` from the workspace. The ESP-IDF container needs no Node, so the jobs keep `espressif/esp-idf-ci-action` ([firmware-build.yml:255-270][db-ci-build]) and the ccache settings. Upload `web/dist` with the firmware artifacts and attach it to each release.
  - Done: the jobs `build` and `build-idf5` and the release job run `mise run build:ui` before the ESP-IDF steps. The artifact `dragonbreath-firmware` has `web/dist/`. A release attaches `dragonbreath-VERSION-ui.html` and `dragonbreath-VERSION-ui-headers.json`.
  - Done: the test of B6 comes with B7, because B7 adds the CMake check for `web/dist`.
- **Acceptance:** All firmware jobs pass. The firmware artifact has the UI of the same commit.
- **Test first:** A firmware build with no `web/dist`. It must fail with a message that tells to run `mise run build:ui` (B7).
- **Depends on:** B0, B1. **Size:** S.

### B7. Embed the UI at `/next`

- **Change:**
  - Add `components/db_ui`. Its CMake embeds the gzip file of `web/dist` with `target_add_binary_data()`, as `db_portal` embeds the favicon. It does not run npm (D3). `mise run build:ui` writes `web/dist`, with a reproducible gzip file.
  - If `web/dist` is missing, CMake fails with the fix in the message: `mise run build:ui`. `mise run build` runs the UI build, then the firmware build.
  - Generate a C header from `dist/headers.json`.
  - Register `GET /next` in `register_product_routes()`, with the ETag and `Cache-Control` of the old page ([dc_portal.c:144-174][dc-spa-get]).
  - If the gzip file is more than 64 KiB, fail the build. Print the size. (Changed by D39: the limit is 96 KiB.)
  - If the image is more than 90 % of the app partition, fail the build.
  - A test builds the UI two times and compares the bytes. The image must stay reproducible.
- **Prior art:** [ESP32-sveltekit][esp32-sveltekit] gzips each output file and generates `WWWData.h` with one route for each file. Use it only as an idea: its back end is LGPL-3.0, so copy no code. Keep one single-file bundle:
  - One route uses one handler of the 48. One route for each file uses one handler for each asset.
  - The httpd task serves one request at a time. One file is one request on a slow device.
  - One gzip of the script and the CSS together is smaller than separate files.
  - One ETag covers the UI. A changed firmware gives a new ETag, and an unchanged one gives a 304.
  - The CSP hashes the inline script and style, so the device serves no script file that an attacker can replace.
  - Done: a Vite plugin (`web/scripts/gzip.ts`) writes `dist/index.html.gz` with zlib at level 9, in place of `gzip -9 -n`. zlib writes no file name and a zero time. Thus `npm run build` and `mise run build:ui` give the same file, and a firmware build never embeds an old gzip file.
  - Done: `components/db_ui/ui_dist.cmake` has the `web/dist` check and generates `db_ui_headers.h` from `dist/headers.json` with `string(JSON)`. It needs no Python. `tests/test_ui_cmake.py` runs it in CMake script mode: a missing `web/dist` fails with the fix (the test of B6).
  - Done: `/next` uses `httpd_register_uri_handler()`, not `pb_httpd_register_route()`. Thus `read_auth` does not gate the page: the page has no data, and it must load to show the sign-in. The route count is 64 of 80 handlers.
  - Done: the build runs `tests/check_ui_budget.sh` at each change of the gzip file. `tools/build-firmware.sh` runs `tools/check_app_size.py` after each profile: the release image is 69.7 % of `app0`.
  - Done: `tests/check_ui_reproducible.sh` builds the UI two times. `mise run test:ui` runs it.
  - Open: the `curl /next` check on a dev board. Anya does it, because agents do not flash.
  - Open: no host test serves `/next`. The fuzz target `fuzz_httpd` does not register the routes of `db_portal`. The dev board check covers it.
  - Open: a local firmware build checks only that `web/dist` exists. If `web/src` is newer, the build embeds an old page. `mise run build` and CI always run `build:ui` first.
- **Acceptance:** `idf.py build` gives an image with the UI at `/next`. On a dev board, `curl /next` gives the file with the B5 headers.
- **Test first:** `tests/check_ui_budget.sh` with a fixture file of 70 KiB. It must fail.
- **Depends on:** B5, B6. **Size:** M.

### B8. The list of packages in the bundle

- **Change:** A Rollup plugin reads the module IDs of the output chunk and maps each `node_modules` ID to its package in `package-lock.json`. It writes `dist/bundle-packages.json` with the name, the version, the license, the purl and the URL. `npm sbom --omit dev` cannot give this list, because `svelte` is a dev dependency.
  - Done: `web/scripts/bundle-packages.ts` reads the modules with output code (`renderedLength > 0`) before `vite-plugin-singlefile` removes the chunks. A module with output code that is not in `src/` and not in a package of the lock fails the build. Thus `vite.config.ts` turns off the module preload polyfill of Vite: a single file preloads nothing. The URL is the `homepage`, else the repository of the `package.json` of the package. A package with no license in the lock fails the build. Today the list has only `svelte`.
  - Done after F10: a `class={EXPRESSION}` attribute in a component adds the package `clsx` to the page: Svelte 5 calls it for each such attribute. Use `class:NAME={CONDITION}`. The package of `clsx` has the repository shorthand `lukeed/clsx`, and esp-idf-sbom refused the manifest with that URL. Now the plugin maps each npm shorthand to the URL of its host. A URL that does not start with `https://` stops the UI build.
- **Acceptance:** The list has `svelte` and no compiler package such as `acorn`.
- **Test first:** A unit test with a fixture module graph expects `svelte` and not `acorn`.
- **Depends on:** B1. **Size:** S.

### B9. The UI packages in the image SBOM

- **Change:**
  - At build time, write one esp-idf-sbom manifest for each package of B8, for example `sbom_svelte.yml`. Each has `name`, `version`, `purl`, `license`, `url` and `supplier`. Reference them from the `sbom.yml` of `db_ui` with `virtpackages` or `manifests`. They are not in git. If esp-idf-sbom does not read them from the build tree, write them into the component directory and add them to `.gitignore`.
  - Then [`sbom.sh create`][db-sbom], the license check and Grype include them with no merge step.
  - Add the license text of each package to `licenses.txt`.
  - Done: esp-idf-sbom reads `virtpackages` only from the component directory. Thus the CMake of `db_ui` runs `tools/sbom/ui_manifests.py` at configure time. It writes `sbom.yml` and `sbom_npm_NAME.yml` into `components/db_ui/`, which `.gitignore` has.
  - Done: `ui_manifests.py` checks each license against `tools/sbom/license-policy.json`. Thus a copyleft or unknown license stops the firmware build, before the SBOM step.
  - Done: the B8 plugin also writes `dist/bundle-licenses.txt` with the license file of each package, and the `supplier` of each package. `sbom.sh create` adds the texts to `licenses.txt`, because a virtual package has no files.
  - Done: a local release build and `sbom.sh create` give `pkg:npm/svelte@5.60.2` with the license MIT in `dragonbreath.cdx.json`, the Svelte license in `licenses.txt`, and 0 license failures.
- **Acceptance:** The CI image SBOM lists `pkg:npm/svelte@VERSION`. `licenses.txt` has the Svelte license.
- **Test first:** `tests/test_ui_sbom.py`, next to [test_license_check.py][db-license-test]: a package list with a `GPL-3.0-only` package. The license check must fail.
- **Depends on:** B7, B8. **Size:** M.

### B10. The toolchain SBOM and the audit

- **Change:** In the `ui` job, run `npm sbom --sbom-format cyclonedx` for the complete lock. Scan it with Grype, as the firmware SBOM scan of [firmware-build.yml:271-301][db-ci-sbom] does. Run `npm audit`. Write both to the job summary. Neither fails CI. Publish the SBOM with each release as `dragonbreath-VERSION-ui-toolchain.cdx.json`.
  - Done: `tools/ui-toolchain-scan.sh` is the script of `mise run check:ui-toolchain`. The `ui` job and the release job run it. It writes `ui-toolchain/ui-toolchain.cdx.json` and the summary. A failed scan, for example with no network, is also a warning. Only a failed SBOM fails the task.
  - Decision: `mise.toml` pins Grype (`aqua:anchore/grype`), and `mise.lock` has its checksum. `tools/ci/install-scanners.sh` is gone, so the Grype version is in one place.
  - Done: today the lock has 280 packages, with 0 Grype findings and 0 npm audit advisories.
- **Acceptance:** The job summary has a "UI toolchain" section. An advisory in a dev dependency gives a warning and a green job.
- **Test first:** A fixture lock with an advisory. The scan step reports it and exits with 0.
- **Depends on:** B1. **Size:** S.

### B11. Renovate for npm

- **Change:**
  - `config:best-practices` ([preset][renovate-preset]) already turns on npm, pins dev dependencies, waits a minimum release age and maintains lock files. Do not repeat these.
  - Group the non-major updates of `web/` dev dependencies. Group `@playwright/test` with `@axe-core/playwright`. Group `svelte` with `svelte-check`, `prettier-plugin-svelte` and `eslint-plugin-svelte`.
  - `allowedVersions: "<6.1.0"` for `typescript`, with the two issues of the version table in `description`. The `typescript-eslint` parser needs `<6.1.0`, so `<7` is not enough.
  - Renovate reads `mise.toml` with its `mise` manager. Check that the dry run lists each tool of `mise.toml`.
  - Done: before the change, a dry run of Renovate 45.15.5 proposed `typescript` 7.0.2. After the change, it proposes no update. The dry run lists `web/package.json` (26 dependencies), the 7 tools of `mise.toml` and `tools/ci/esptool-requirements.txt` (`pip_requirements`).
  - Done: the regex manager for `gcovr==` and `esp-idf-sbom==` in the workflows is gone: no workflow has these pins now. The `mise` manager updates gcovr.
  - Done: the preset `:ignoreModulesAndTests` of `config:best-practices` skips `tests/`, so the fixture lock with an advisory (B10) gets no update.
  - Open: Renovate does not update `min_version` of `mise.toml`, because it follows the devspace image (B0).
  - Command: `GITHUB_COM_TOKEN=$(gh auth token) LOG_LEVEL=debug LOG_FORMAT=json RENOVATE_CONFIG_FILE=renovate.json npx renovate@VERSION --platform=local --dry-run=lookup`.
- **Acceptance:** `npx renovate-config-validator --strict` passes. A dry run (`renovate --platform=local`) lists `web/package.json` and `mise.toml`.
- **Test first:** The dry run before the change shows no TypeScript limit.
- **Depends on:** B1. **Size:** S.

## Phase S: the main screen and a correct state

### S1. The shell, the navigation and the theme

- **Change:**
  - Two places with text labels: Dashboard and Settings. A top bar on a wide screen, a bottom bar on a phone. `aria-current="page"`.
  - One `<h1>`, `<h2>` for each section, the landmarks `header`, `nav` and `main`.
  - The connection state as text: "Online", "No data for 25 s", "Offline".
  - Design tokens for both themes in one CSS file. The system font, no image.
  - A unit test calculates the contrast of the tokens: 4.5:1 for text, 3:1 for borders and focus rings.
  - Done: `src/styles/tokens.css` has the tokens, and `src/styles/tokens.test.ts` checks each pair of tokens that the page uses. The theme follows the system (`prefers-color-scheme`). F5 adds the theme setting.
  - Done: the place is in the hash of the URL (`#/`, `#/settings`), because the firmware serves one file at `/next`. After a change of the place, the focus goes to the heading of the place.
  - Done: until phase F, the Settings place has a link to the classic page (`/`). The connection text is "Connection: Online". (Removed after phase T: the card "Other settings" and its link are gone, because parity is complete. See F9.)
  - Done: `expectAccessible()` of `e2e/fixtures.ts` scans a page with axe in the light and the dark theme. Each Playwright test of a screen state uses it.
- **Acceptance:** Zero axe violations at 320, 390 and 1280 px in both themes.
- **Test first:** The token test with a muted color of 3.17:1 (the old page). It must fail.
- **Depends on:** B3, B4. **Size:** M.

### S2. The state store and stale data

- **Change:**
  - One store fed by the `state` and `telemetry` events. It drops a document with a lower `revision`. A new `boot_id` resets it.
  - After 10 s with no event, mark the data stale, close the stream and poll `GET /api/v3/state` with a back-off.
  - Stale values show the label "Last known". Only "Turn off" stays active.
  - Done: `src/lib/live.ts` is the store, with no framework code. `src/lib/live-browser.ts` has the `EventSource` and the poll. A command response goes through the same revision check (S4).
  - Done: after 10 s with no document, the connection is `stale` ("No data for 25 sec"). If the poll fails, it is `offline`. The poll delays after a failure are 2, 4, 8, 16, then 30 s. A poll has a timeout of 5 s. A poll that works opens the stream again.
  - Done: a stream that fails with an HTTP error (403, 503) polls at once, so a 403 `auth_failed` comes to the page (S4).
  - Done: the mock `stream_stopped` now also fails each poll with a network error: the device does not answer.
  - Done: the status card shows "Last known values" for stale data. The controls of S4 to S9 use the same check: only "Turn off" stays active.
- **Acceptance:** Unit tests with fake timers for the order, a new boot, stale and back-off.
- **Test first:** A Playwright test with the stopped stream and `page.clock`. It expects "Last known" after 10 s.
- **Depends on:** S1. **Size:** M.

### S3. The status card

- **Change:** The chamber temperature large, then four rows with labels: Mode, Action, Target (with its source), Reason. Use the C4 fields only. The action line is in a `role="status"` element. A timed run shows its end as a clock time and the time left.
  - Done: the C2 host program writes the fixture `off_printing`: mode Off, and PrusaLink prints ASA with a chamber target of 60 °C.
  - Done: the target row shows `effective_c` with its source, for example "60 °C, from the chamber target of the printer". `effective_c` is the target that the heater uses now. A target of 0 or `none` shows "No target". While the heater heats, the reason is "Nothing stops the heat." (changed after phase S: the word "None" was not clear).
  - Done: the row "Run ends" shows the end time and the time left (`src/lib/run.ts`). The start of the calculation is the receive time of the document. The mock sends a fixed `remaining_s`, so a unit test checks the countdown.
  - Done: a sensor with no reading shows the cause, for example "No reading: the sensor is not connected."
- **Acceptance:** For each fixture, a Playwright test reads the four rows by label.
- **Test first:** The fixture "Off while the printer prints" expects "Mode: Off" and "Reason: The mode is Off".
- **Depends on:** S2, C4. **Size:** M.

### S4. Commands and sign-in

- **Change:**
  - `runCommand()` disables the control and shows "Sending…". On success, it applies the `state` of the response and shows the result. Do not wait for a new revision: `off` in Off does not change it.
  - An error shows the text of its code next to the control, with how to fix it. `role="status"` for a result, `role="alert"` for an error.
  - On 403 `auth_failed`, show a sign-in form: a password field with a label, `autocomplete="current-password"`, paste allowed.
  - After the sign-in, send the command once more with its first `expected_revision`. If the state changed, the device answers 409 and the UI shows the new state.
  - 403 `token_required` and 429 `auth_locked` have their own texts.
  - Done: `CommandRunner` (`src/lib/command.svelte.ts`) is the runner of one control. After the sign-in, it sends the same body again: the same `request_id` and the same `expected_revision`. An error response with a `state` also updates the page.
  - Done: "Turn off" is in the status card, in all modes. It works also with stale data. S4 adds the fault banner with "Clear fault", and S10 adds the other banners.
  - Done: a cleared fault removes its banner. Thus the outcome of a banner command is after the banner, and the focus goes to it.
  - Done: a read with 403 `auth_failed` (`read_auth` of C9) shows the sign-in in place of the state. The connection text is then "Sign-in needed".
  - Done: the mocks have the options `token` and `readAuth`. The dev server reads them from `?token=TOKEN&read_auth=1`.
- **Acceptance:** For each command, a test with HTTP 500 finds the error next to the control. A 403 shows the form, and the command goes once after the sign-in.
- **Test first:** "Clear fault" with HTTP 500. The test expects an error text.
- **Depends on:** S2, C5, C7, C9. **Size:** M.

### S5. The mode control

- **Change:** Radio buttons "Off | AUTO | Manual | Dry" in a `fieldset`. A radio shows the panel of its mode and sends nothing (D30). The Off panel tells to select "Turn off". AUTO, Manual and Dry each have one start button. If a mode or a run is active, a start asks first in a `<dialog>` (D32). "Turn off" is visible in all modes.
  - Done: the radio of the device mode is selected at the start, and its label has "(active)". A change of the device mode selects its radio again. `modeView` (`src/lib/ui.svelte.ts`) keeps the selection, so that the print banner (S10) can select AUTO.
  - Done: `StartButton.svelte` has the dialog and the runner of a panel. The command has the revision of the state at the tap. If the state changes while the dialog is open, the device answers 409. The focus starts on Cancel, so that Enter does not start the command.
  - Done: the Manual and Dry panels have their fields: target and hours, with the range as text and an error next to the field. Manual has no remembered hours, so it starts with 2 hours. S6 and S8 add the presets.
- **Acceptance:** Escape and Cancel in a dialog send nothing.
- **Test first:** A test selects Manual and expects zero POST requests.
- **Depends on:** S4. **Size:** M.

### S6. Manual

- **Change:** Target (30 °C to the maximum) and hours (1 to 24). The presets 50, 55, 60 and 65 °C fill the target only and send nothing (D13, D31). "Start Manual heat" sends `heat`. If AUTO is armed, the dialog says "AUTO starts again when the Manual run ends" ([pb_policy.c:1426-1431][db-restore]).
  - Done: v3 has the new field `run.next_mode` (an addition). After a Manual run that replaced AUTO, it is `auto`. After a different run, it is `off`. With no run, it is null. The status card shows it in the row "After the run". Thus the page does not guess what comes after a run. The builder reads `params.auto_armed` of the snapshot. The C2 host program writes the fixture `manual_over_auto`.
  - Done: a field with an error gets `aria-invalid`, its error text under it, and the focus.
  - Done: the dialog tells what happens to AUTO. From AUTO: "AUTO waits until the Manual run ends. Then AUTO starts again." A new Manual run keeps the AUTO resume of the run that it replaces. A Dry start ends the resume: "AUTO does not start again after drying." The policy host test checks `params.auto_armed` in each case, because `run.next_mode` reads it.
- **Acceptance:** The body has `target_c` and `hours`. A preset sends no request.
- **Test first:** The fixture "AUTO armed" expects the dialog with the AUTO text.
- **Depends on:** S5. **Size:** S.

### S7. AUTO

- **Change:**
  - If `printer.chamber_target_available` is true, the text is "AUTO heats to the chamber target of the printer during a print." Else, the filament zone text.
  - If the printer sends no chamber target, show the bed preheat: "Use the bed preheat" and "Bed preheat target" (`bed_preheat` of C7). Pre-fill from `params`. v3 has no bed threshold (C2).
  - "Arm AUTO" sends `auto`. If the printer sends no chamber target, the command also has `bed_preheat`. "Turn off" stops AUTO (D30).
  - Show the follow status. The status card shows the reason. If the Klipper helper is present, disable "Arm AUTO" and tell why.
  - Done: while AUTO is armed, the panel shows "AUTO is armed." and the bed preheat values, with no second "Arm AUTO". At each arm, the policy sets the heater target to 0, so a second arm can stop heat for one tick.
  - Done: the C2 host program writes the fixtures `off_klipper` (no chamber target) and `off_klipper_helper`.
  - Done: a panel can hide its start button, and the outcome of the start stays. Thus "AUTO armed." stays after the arm.
  - Done after phase S: if the bed preheat is off, its target field is disabled and does not block "Arm AUTO". The command sends the remembered target. A printer source that is not connected or not set up has its own text (D33).
- **Acceptance:** The chamber-target fixture shows "Arm AUTO" and no text "bed preheat".
- **Test first:** That fixture test.
- **Depends on:** S5, C3. **Size:** S.

### S8. Dry

- **Change:** Target and hours (1 to 12). The presets fill in the values only: PLA 45 °C 6 h, PETG 65 °C 4 h, ABS 70 °C 4 h, Nylon 55 °C 8 h ([OEM_PARITY.md][db-oem-parity]). A preset target above the maximum target becomes the maximum. "Start drying" sends `dry`. "Turn off" stops drying (D30): the panel has no "Stop drying".
- **Acceptance:** A preset sends no request.
- **Test first:** A test taps "PETG" and expects zero POST requests.
- **Depends on:** S5. **Size:** S.

### S9. The filter toggle

- **Change:** A button with `aria-pressed` sends `filter` on or off. On 409 `busy`, show "The filter can run only while the heater is idle."
  - Done: the card "Filter" has the toggle "Run the filter" and the text "Filter: on" or "Filter: off". Thus the state is not only in the border. The filter is apart from the mode ([pb_policy.c:920-950][db-set-fan]). With stale data, the toggle is disabled. v3 has the code `busy`, not `heater_busy` (the v2 name).
- **Acceptance:** "Turn off" does not change the filter.
- **Test first:** A second tap sends `on: false`.
- Changed (2026-12-11): fan only is a mode, as `fan_only` of a Home Assistant climate entity. The command `filter` is removed. The mode card has the tab "Fan only" with "Start fan only". "Turn off" sends only `off`, and `off` stops fan only. The cool-down after heat continues after each command.
- **Depends on:** S4. **Size:** S.

### S10. Attention banners

- **Change:** One banner area at the top. Each banner has a text and one button. `role="alert"` for a fault, `role="status"` for the others.
  - Fault: "The heater stopped: TEXT OF CODE." Button: "Clear fault".
  - The printer prints and the mode is not Auto: "The printer prints ASA, but the heater is Off." Button: "Set up AUTO". It opens the AUTO panel and sends nothing, because AUTO can heat at once.
  - A restart in the last 30 min (C6): "The heater restarted at 21:30 after a power loss. It started in Off."
  - Stale or offline data (S2).
  - A first-heat result that needs action (C5): a link to the sensors group.
  - Done: the restart banner has the button "Hide" for this boot. After 30 min of uptime, it goes away.
  - Done: the first-heat banner links to the classic page. The settings place of the new page has no sensors group yet (phase F).
  - Done: the stale banner has "Try again", and it polls at once. With the sign-in form, it is not shown.
  - Done after phase S: with stale data, a banner tells the last known state in the past tense. Example: "At 9:30 PM, the printer printed ASA, and the heater was Off." The fault banner can go away with the focus in it. Then the focus goes to the outcome of "Clear fault", or to the heading of the place.
  - Done: `lib/attention.ts` gives the banners of a state. A unit test checks each fixture. The C2 host program writes the fixtures `restarted` and `first_heat_wrong_roles`.
- **Acceptance:** A state with no attention shows no banner.
- **Test first:** The fixture "Off while the printer prints" expects the print banner.
- **Depends on:** S3, S4, C6. **Size:** M.

### S11. The live chart

- **Change:** A plain SVG chart. The chamber and the target (a step line) on one axis. The PTC as a number, or on a second axis behind a toggle. Clock times on the time axis. A text summary, for example "Since 21:30: 27.1 to 48.9 °C, rising".
  - Done: the card "Temperature" shows the last 30 min of this page. The page keeps the samples in memory, and a new `boot_id` clears them. The PTC is a number ("Heater element: 90.2 °C"), with no toggle. The chamber line is solid and the target line is dashed, with a text key, so the color is not the only sign. The SVG is hidden from a screen reader: the summary has the same data.
  - Done after phase S: the target line holds its last value until now, and a target line shorter than 12 px is a short mark. A part of the chamber line with one sample is a dot. Before, the first sample of a page drew no line.
  - Done: on the dev server, the mock moves the chamber and the PTC toward their values, so that the chart shows a line. The Playwright mode `batch` keeps the fixture values.
- **Acceptance:** The summary changes with the data.
- **Test first:** A unit test of the scale: a PTC of 95 °C does not change the chamber axis.
- **Depends on:** S3. **Size:** M.

## Phase F: the other features to parity

### F1. Settings groups with one Save

- **Change:** Each group is a `<form>` with one Save button, active only after a change. Save sends one `PATCH /api/v3/settings` through `runCommand()`. A field error shows next to its field. The form shows the values of the response.
  - Done: `RequestRunner` (`src/lib/command.svelte.ts`) is the runner of each request with a sign-in: a command, a save, a device action. `CommandRunner` adds the body of a command. A result of a save does not go away with a later state.
  - Done: `SettingsGroup.svelte` is the form of a group. `src/lib/settings.ts` has the text of each `invalid_setting` constraint. When the Settings place opens, it loads `GET /api/v3/settings`. A 403 shows the read sign-in, as on the dashboard (`ReadSignIn.svelte`).
  - Done: the mock answers `PATCH /api/v3/settings` with the range check of the device and keeps the result.
- **Acceptance:** A test changes a value, saves, and finds the value of the device.
- **Test first:** A test changes "Maximum target" and expects zero requests before Save.
- **Depends on:** S4, C8. **Size:** M.

### F2. Group "Safety"

- **Change:** Maximum target, communication watchdog, cooldown release, foldback cut (with a danger text and a dialog), heater method. The fixed cutoffs (105 °C PTC, 85 °C chamber) are text.
  - Done: the filtration band (`filter_auto`, `filter_temp_c`) is in the group of F3: it is a setting of AUTO. (Changed in F2.)
  - Done: v3 has the new field `cutoffs` in the settings (an addition): `ptc_c` and `chamber_c`, from the constants of `pb_heater`. Thus the text of the page does not repeat the values of the firmware.
  - Done: the foldback cut has a checkbox "Use the value of the board" (`null`) and a number field. A save that changes it asks first in a dialog.
- **Acceptance:** Each field has a label, the bounds of the device and a unit.
- **Test first:** A test reads the label "Maximum target" and its bounds.
- **Depends on:** F1. **Size:** M.

### F3. Group "AUTO and power loss"

- **Change:**
  - The follow range: minimum, maximum, and clamp or ignore above the maximum.
  - The filtration band of AUTO: `filter_auto` and `filter_temp_c` (moved from F2).
  - The boot mode: "Stay off" (`off`), "Arm AUTO" (`auto`), "Arm AUTO if it was armed before the restart" (`last`). (Changed after phase T: the old label "Arm AUTO again after a restart in AUTO" was not clear. If `params.auto_armed` is set, the firmware arms AUTO. A Manual run that replaced AUTO also sets it.) The text under it: "Manual and Dry never start again after a restart. A latched fault keeps the heater off."
  - The filament zones (`/api/v3/zones`), each input with a `<label>`. If the printer sends a chamber target, hide them.
- **Acceptance:** A Save sends `boot_mode`.
- **Test first:** The fixture with `boot_mode: "off"` shows "Stay off" as selected.
- **Depends on:** F1, C3. **Size:** M.
- Done: the zones are a second form with its own Save. It sends one `PUT /api/v3/zones` with the changed targets, a new zone and the zones to remove. The device changes all or nothing.
- Done: "If the printer sends a chamber target" means `source_connected` and `chamber_target_available` (D33). When a printer that is not connected prints again, AUTO can use the zones. Thus the page keeps the zones of a printer that is not connected.
- Done: the settings groups use one generic form (`SettingsGroup.svelte`): the body and the request are parameters. Thus F4 to F7 add no new form code.

### F4. Group "Sensors"

- **Change:** The calibration offsets with the reading of each sensor (D34). The thermistor swap. If the saved value is not the active value, it shows "Restart required". The first-heat result and its advice, "Run the check again" and "Apply the swap", each with a dialog.
- **Acceptance:** "Apply the swap" without a stored `wrong_roles` result shows the text of the 409.
- **Test first:** That 409 test.
- **Depends on:** F1, C5. **Size:** M.
- Done: the link of the banner "Check the sensors" opens `#/settings/sensors` and puts the focus on the heading of the group. (Changed by D40: `#/settings/sensors` is the section Sensors, and `#/settings/SECTION/GROUP` puts the focus on a group.)
- Done: "Run the check again" and "Apply the swap" each ask first in a dialog. Their result shows next to the buttons.

### F5. Group "Device"

- **Change:** LEDs, temperature unit, theme (local storage), firmware, device ID, inactive slot. "Restart", "Boot the other slot" and "Factory reset" each use a `<dialog>`. A factory reset needs the typed word "reset". Show the refusal while the heater heats.
- **Acceptance:** With °F, the target 60 °C shows "140 °F". The command still sends `target_c: 60`.
- **Test first:** A factory reset sends nothing before the typed word is correct.
- **Depends on:** F1, C10. **Size:** M.
- Done: the theme is in local storage (`src/lib/theme.ts`, D36). The temperature unit applies to the display at once (D35). The page loads the unit at the start and after each save.
- Done: if a mode is on or the heater heats, the group tells that the heater refuses the device actions. The 409 `heater_active` shows its text next to the buttons. The firmware rule is `device_armed()` of `pb_httpd.c`.
- Done: `send()` of the API client takes no body for a route with no request body.
- Done after the review of F1 to F5:
  - A save of the thermistor swap asks first in a dialog with a danger text, as "Apply the swap" does.
  - A save in one group keeps the edits of the other groups. Each group takes only the values that changed on the device (`src/lib/draft.ts`).
  - After a restart (a new `boot_id`), the place loads the settings, the zones and the info again.
  - v3 now sends the follow range limit `max` as the whole degrees of the current maximum target, the same limit that the patch checks. Before, it sent the absolute maximum, and the device refused a value that the page accepted. The value is more exact, and the schema does not change.
  - The mock checks the follow range, the zones and the device actions in the order of the firmware.

### F6. Firmware update and the release check

- **Change:**
  - Upload a `.bin` to `/api/v1/system/update` with progress (`XMLHttpRequest` upload events). Then poll `GET /api/v3/info` until the new version answers, and load the page again.
  - If `ui.update_check` is on and `info.build` is `release`, ask GitHub (`info.update.repo`) at most once a day. Keep the time in local storage. Compare as semver. Show the release name and notes as text.
  - For a development build, show "Development build. No update check."
- **Acceptance:** With the setting off, no request goes to a different host. A release name with `<img src=x onerror=…>` shows as text.
- **Test first:** A second load within a day sends no GitHub request.
- **Depends on:** F5, C2. **Size:** M.
- Done: after the upload, the page polls `GET /api/v3/state` until the `boot_id` changes, not the version of `info`. The same version can be flashed again, and a version check alone cannot see the restart. Then `GET /api/v3/info` must report the version of the upload response, else the page tells that the heater went back to the old firmware. (Changed in F6.)
- Done: the stored check keeps the time, the repository and the release, so a second load within a day shows the same answer. The release name and notes are text. If the link does not start with `https://github.com/`, the page does not show it.
- Done: the v1 route answers with an English message (D20). `src/lib/upload.ts` maps 403 to `auth_failed` and 409 to `heater_active`, and the page has its own text for 400.
- Done: the dev server answers the GitHub request with a mock release (`src/mocks/dev.ts`), so a browser at the dev server never asks GitHub.

### F7. Network, security and setup

- **Change:**
  - Wi-Fi scan and join (also a hidden SSID) and AP settings, through the v1 portal routes.
  - Set and clear the control token, the read-token setting, sign in and sign out.
  - In AP mode (`network_mode: "ap"`), show the setup steps first.
  - The product sections come from the schema of `GET /api/v1/provisioning`, with Bambu discovery (`/api/v2/bambu/scan`, `/api/v2/bambu/discovered`). Load this route only in two cases: AP mode, or the user opens the group.
- **Acceptance:** The AP fixture shows the setup steps. Each product field has a label.
- **Test first:** A page load in station mode sends no request to `/api/v1/provisioning`.
- **Depends on:** F1, C9. **Size:** L.
- Done: the group Security uses `GET /api/v3/session` (D38). Set the token and Remove the token each ask first: all sessions end. The setting `read_auth` is off until a token is set.
- Done: the groups "Wi-Fi and access point" and "Printer and services" share one load of `GET /api/v1/provisioning`. The load starts in AP mode, at a link `#/settings/network` or `#/settings/services`, or at the button of a group. The client sends the header `X-DragonBreath-Auth` also on a v1 read, because `dc_portal.c` `require_auth()` checks it on a read. Changed by D40: the load starts in AP mode, or at the start of the section Network.
- Done: a Wi-Fi join and a save of the access point each ask first, tell that the heater restarts, and give the address after the restart. The access point cannot keep its password: a blank password sets the default password of the firmware, and the dialog tells it. If the access point mode is `off`, the join dialog tells that no recovery access point starts.
- Done: OpenAPI had no `fallback` in the `ap_mode` enums, but `dc_wifi_ap_mode_to_str()` sends it and the classic page offers it. The enums now have it. The page offers `temp`, `always` and `fallback`, as the classic page does. When the device has `off`, the page also offers it.
- Done: in AP mode, the Dashboard shows the setup steps first, and Settings shows the network groups first. (Changed by D40: the list of the sections has Network first.) The page knows AP mode from `GET /api/v3/info`.

### F8. Event log and firmware pages

- **Change:** The log of `/api/v3/logs` with clock times from `uptime_ms` and the time of the response. Links to `/console`, `/diag`, `/km-config` and `/metrics`.
- **Acceptance:** Each entry shows a clock time.
- **Test first:** A log entry with `uptime_ms` expects a clock time.
- **Depends on:** S1, C10. **Size:** S.
- Done: API v3 addition: the logs document has `uptime_ms`: the uptime of the device at the time of the document. Before this, no field gave an entry with no `@timestamp` a clock time: `state.boot.uptime_s` has whole seconds and comes from another request. If the device has a clock, the page uses `@timestamp`. Else it uses the time of the response minus the age of the entry (`src/lib/logs.ts`).
- Done: the group "Event log" is in Settings. It loads the log only at a tap, because the log is not live. It shows the newest entry first, and links to the four pages of the firmware.

### F9. Parity check

- **Change:** `web/PARITY.md` has the feature parity table. Each row that stays names its Playwright test.
- **Acceptance:** A unit test finds each named test in `web/e2e/`.
- **Test first:** A row that names a missing test fails the unit test.
- **Depends on:** F1 to F8. **Size:** S.
- Done: `web/PARITY.md` has the table, with a column of tests. `web/scripts/parity.test.ts` reads it and finds each named test in `web/e2e/`. A row that stays and names no test fails the check. The table splits two rows of the roadmap table: "Safety" and "Filtration band", and the device maintenance (restart, factory reset).
- Done after phase T: a check of the settings of the classic page found one setting that the new page does not have: the editor of the four quick-control presets (`/api/v2/presets`). D31 removed it: the presets of the new page are fixed. Thus the card "Other settings" of the Settings list is gone. The lighting, filament and profile cards of the classic page are for other products: DragonBreath has no such routes. The custom profiles are the custom zones of F3. The texts for a printer source that is not set up now name the group "Printer and services". If a text other than the fallback `services.unreadable` names the classic page, a catalog test fails. R1 changes that fallback.
- Done: a review after F9 found these problems. Each fix has a test (`web/e2e/settings-review3.spec.ts`, `web/src/lib/logs.test.ts`).
  - A build with `CONFIG_DB_REQUIRE_CONTROL_TOKEN` accepts the first token only from the setup access point, before the heater joins a network (`pb_auth.c` `pb_auth_decide()`). The setup steps now start with the token. The group Security tells what to do in AP mode and on the LAN. A refused set has its own text. The mocks have the option `tokenRequired`.
  - The product schema of that build has the token field `ctl_token`. The group "Printer and services" leaves it out: the group Security sets the token, with its dialog.
  - If the token is removed while `read_auth` is on, the device keeps `read_auth`. The checkbox stays active, so the person can turn it off.
  - If the first release check failed, the check did not ask again after off and on.
  - The device counts `uptime_ms` in a `uint32_t`, which wraps after 49.7 days. The page computes the age modulo 2^32. OpenAPI tells it.
  - The texts of the network dialogs claimed that the access point stops and that a heating mode stays off after the restart. The dialogs now tell the setting "After a restart". The firmware dialog tells that a stock firmware has its own page.
  - Three text fields and the selects had no style: they were less than 44 px high. Sign out shows a failure, and a scan that fails or does not end shows a message.

### F10. Settings sections (D40)

- **Change:** Settings has the list of the sections and one page for each section: Heating (Safety, AUTO and power loss, Filament zones), Sensors, Network (Wi-Fi and access point, Printer and services), Security, Device and firmware (Device, Firmware), Log.
- **Acceptance:** Each section has its own URL. The back button of the browser works. A link opens a section or a group. Zero axe violations on the list and on each section, at 390 and 1280 px, in both themes.
- **Test first:** `web/e2e/settings-layout.spec.ts`. Before the change, 10 of its 12 tests failed.
- **Depends on:** phase F. **Size:** S.
- Done: `src/lib/route.ts` has the sections. The heading of a section is an `<h2>`, and the heading of a group is an `<h3>`. The groups Sensors and Security are the only group of their section, so their heading is visually hidden: it names the region for a screen reader.
- Done: at its start, the section Network loads `GET /api/v1/provisioning`. The list and the other sections send no request to the v1 routes.
- Done: the link "Settings" of the top bar has `aria-current="page"` on the list, and `aria-current="true"` in a section. The side menu marks the section with `aria-current="page"`.
- Done after the review of F10:
  - First, the groups of all sections stayed in the DOM, and only the current section was visible. With an open dialog, the back button of the browser hid its section, and the hidden modal dialog blocked the page. Also, a save error in a hidden section was not visible. Now only the current section is on the page.
  - An old link `#/settings/GROUP` of the one-page Settings opens the section of the group, with the focus on the group.
  - A link to a group: during the load, the sign-in or a load error, the heading of the section has the focus. When the group is on the page, the focus goes to the group, also to the filament zones after their own load.
  - While the section Network loads, its groups show a status "Loading". After a failed load, the button is "Try again".
- Done: the screenshots of the list and of each section (phone 390x844 and desktop 1280x800, light and dark) are in the session scratchpad, folder `ui-shots/layout`.

- Done after phase T (D40, the dialog before a section closes):
  - `src/lib/unsaved.svelte.ts` keeps the groups with an edit that is not saved. `SettingsGroup.svelte` reports its `dirty` value. The groups "Wi-Fi and access point" and "Printer and services" have their own forms, so each reports its own edit. A typed control token that is not set is also an edit of the group Security.
  - `App.svelte` stops a link click before the URL changes. The back button changes the URL first. Then the page puts the URL of the section back with `history.pushState()`, and "Discard" calls `history.back()` again. Thus the history has no extra entry after "Discard".
  - The focus starts on "Stay", and Escape is "Stay". The dialog names each group with an edit, for example "Discard the changes in Safety and AUTO and power loss?".
  - Test: `web/e2e/settings-leave.spec.ts`. Before the change, 15 of its 16 tests failed.

## Phase A: accessibility verification

### A1. The automatic matrix

- **Change:** Scan each screen, dialog, banner and the sign-in form with axe, with the tags `wcag2a`, `wcag2aa`, `wcag21a`, `wcag21aa` and `wcag22aa`. Use both themes and 320, 390 and 1280 px. Add keyboard-only flows for each command, and tests for target size (2.5.8) and focus not obscured (2.4.11).
- **Acceptance:** Zero violations. Each command works with the keyboard only.
- **Test first:** A keyboard flow for "Arm AUTO".
- **Depends on:** phase F. **Size:** M.
- Done: `web/e2e/a11y-matrix.spec.ts` checks each state at 320, 390 and 1280 px, in both themes. The states:
  - the dashboard of 16 fixtures, also offline and the read sign-in
  - the panels of the modes, a command error and stale data
  - three dialogs: a start, the factory reset with its word error, the foldback cut
  - the sign-in of a command, the list of Settings and each section
- Done: each state gets axe and a check of the target size: at least 24 x 24 CSS px (WCAG 2.5.8). At 320 px, the page must have no horizontal scroll (WCAG 1.4.10).
- Done: the target check measures the label of a checkbox or a radio. It does not measure a link in a sentence, because WCAG 2.5.8 has an exception for inline links.
- Done: `web/e2e/a11y-keyboard.spec.ts` has a keyboard-only flow for each command. The flows: Arm AUTO, Start Manual heat, Start drying with its dialog, Turn off, the filter and Clear fault. Also Set up AUTO, the two sign-in forms, a settings save and a device action. The flow of "Arm AUTO" passed before a change: it found no defect.
- Done: on a phone, a test moves the focus with Tab through the dashboard and three sections. The bottom bar never covers the focused control (WCAG 2.4.11). Without `scroll-padding-bottom` in `base.css`, the test fails.
- Done: the matrix found one problem. A link alone in its paragraph or list item was 19 px high: the link of the first-heat banner, the link to the classic page and the four links to the firmware pages. They now have the class `alone`, with a height of 44 px.

### A2. Lighthouse

- **Change:** Run Lighthouse 13 (mobile) on the built file with the mocks. Fix each failed audit. Write the scores in `web/ACCESSIBILITY.md`.
- **Acceptance:** Accessibility 100 and Best practices 100.
- **Test first:** Not applicable: a measurement. A1 stays the gate.
- **Depends on:** A1. **Size:** S.
- Done: Accessibility 100 and Best practices 100 on the dashboard of four fixtures, on the list of Settings and on each section (`web/ACCESSIBILITY.md`). The fixture `offline` gets 96 for best practices: its HTTP 500 answers go to the console.
- Done: Lighthouse needs the built file with the mocks. `npm run preview:mocks` (`vite.preview.config.ts`) serves the built file and answers `/api/` with the MSW handlers, through `getResponse()` of MSW. It is a measurement tool, not a fake device for integrations (D17): `vite.config.ts` does not load it, so a build never sees the mocks.

### A3. The manual audit

- **Change:** Do the manual checks of the web-quality accessibility skill on the dashboard, a command, a dialog and settings: keyboard only, VoiceOver or TalkBack, 200 % text zoom, reduced motion, forced colors. Write the steps, the date, the device and the result in `web/ACCESSIBILITY.md`.
- **Acceptance:** Each failure has a fix or a new item.
- **Test first:** Not applicable: automatic tools find only a part of the barriers.
- **Depends on:** A1. **Size:** S.
- Done (an agent, 2026-12-06): the keyboard, the accessibility tree, the reflow, the text at 200 %, reduced motion, forced colors, the target sizes and the contrast. The results are in `web/ACCESSIBILITY.md`. Two failures, each with a fix and a test:
  - Text at 200 % on a phone made the page up to 130 px wider than the screen. The grid columns used `auto` and `1fr`, and their minimum was the widest content. Now the columns can shrink, and a long word breaks.
  - In forced colors, each link of the side menu of Settings had the bar of the current section, because a transparent border shows there.
- Owner checklist: an agent cannot do these checks. Do them with a real device and a real screen reader, then write the date, the device and the result in `web/ACCESSIBILITY.md`.
  - [ ] VoiceOver on an iPhone (Safari) and TalkBack on Android (Chrome): open the dashboard. The screen reader reads the mode, the action, the target and the reason. A change of the action (for example "Heating") is read once, not at each update.
  - [ ] With the screen reader, select Dry, then start a run: the dialog is read with its title and its text, the focus goes into it, and after "Cancel" the focus goes back to the button.
  - [ ] With the screen reader, a failed command (for example the heater refuses): its error is read.
  - [ ] NVDA with Firefox or Chrome on Windows: open Settings, then a section. The heading of the section is read. Edit a field and save: "Saved." is read. A save error is read.
  - [ ] NVDA: a link to a group (the first-heat banner, "Set up AUTO") puts the focus on the heading of the group, and NVDA reads it.
  - [ ] Windows with a contrast theme (forced colors): the current section in the side menu, the selected mode, the focus and the disabled fields are visible.
  - [ ] Android with the largest font size and display size: the page has no horizontal scroll, and the bottom bar does not cover the focused control.

## Phase T: translation

### T1. Pseudo-localization

- **Change:** Generate a catalog `en-XA` from `en.ts` at test time: accented letters, text 40 % longer, brackets. Run a Playwright test of the main screen states with it. (Changed: the main tests find the controls by their English names, so they cannot run with the pseudo catalog.)
- **Acceptance:** Each visible text has the brackets. No text is clipped at 320 px.
- **Test first:** A component with a text that is not in the catalog. The test finds text without brackets.
- **Depends on:** B4, phase F. **Size:** S.
- Done:
  - `src/lib/i18n/pseudo.ts` converts each text: accents, the brackets ⟦ ⟧ and 40 % more length. The names of the values stay.
  - `npm run build:pseudo` builds `dist-pseudo/` with the pseudo catalog. A Vite plugin (`scripts/pseudo.ts`) gives it to `i18n/index.ts` in place of `en`. The firmware embeds only `dist/`.
  - The Playwright project `pseudo` runs `e2e/pseudo.spec.ts` at 320 px. It finds each word outside the brackets, and each text that is clipped.
  - The states: the dashboard of 14 fixtures, the panels of the modes, three dialogs and forms, the list of Settings and each section.
  - The test found two kinds of text that are not in the catalog: the filament names of the presets and the labels of the product setup. Both are intentional (D41).
  - A raw text `{'Raw text'}` in `App.svelte` made the test fail.

### T2. Locales

- **Change:** Use `navigator.languages` with English as the fallback. Convert to °F only for the display.
- **Acceptance:** With `locale: "de-DE"`, a test finds "48,9°C" (changed by D42: the space came from the German locale).
- **Test first:** The `de-DE` test.
- **Depends on:** F5. **Size:** S.
- Done: `src/lib/locale.ts` gives English with the region of the first language of `navigator.languages`, else `en` (D42). Each `Intl` format uses it: the temperatures, the times, the durations, the numbers in a message and the clock of the log. The plural form of a message stays English, because the text is English (D14). `e2e/locale.spec.ts`: `de-DE` shows "48,9°C", a 24-hour clock and "3 hrs, 0 mins left". `en-US` shows "48.9°C" and "AM".

### T3. A message for each code

- **Change:** A unit test reads each enum of `api/openapi.yaml` that the page shows as text: action, mode, reason, target source, sensor status, follow status, reset reason, boot result, fault code and error code. It checks that `en.ts` has a message for each value. (Changed: the page shows no text for the printer state. The reasons tell the effect of the printer state, so the printer state needs no message.)
- **Acceptance:** A new code without a message fails the test.
- **Test first:** A fixture document with an extra code. The test must fail.
- **Depends on:** B4, C4, C5, C7. **Size:** S.
- Done: `src/lib/codes.test.ts`. A copy of the contract with an extra action code fails. A map key that is not in `en.ts` also fails.
  - Most maps already have `satisfies Record<Schemas[…], MessageKey>`, so svelte-check fails for a new code. The map of the error codes is partial, because `auth_failed` opens the sign-in form. Before this test, a new error code showed only the HTTP status.
  - The codes with no text: `TargetSource.none`, `SensorStatus.ok`, `FollowStatus.none` and `ErrorCode.auth_failed`. The test names them.
  - After the review: the test also covers `FirstHeatStored`, `AdviceCode` (a new advice code showed nothing) and `SettingConstraint` (a new constraint got the general text). The constraint `type` gets the general text, because the page sends only values of the correct type.

## Phase I: integrations

### I1. Home Assistant climate vocabulary

- **Change:**
  - `pb_ha` publishes the modes `off`, `auto`, `heat` and `dry` as state ([pb_ha.c:202][db-ha-modes], [pb_ha.c:259][db-ha-mode]), and an `action_topic` from `status.action` with the C4 mapping.
  - It accepts the commands `off`, `heat` and `auto`, not `dry`: a drying run needs a target and hours.
  - Today AUTO and Dry publish `heat`. Write the change in `CHANGELOG.md`, because an automation that expects `heat` breaks.
  - Read the MQTT climate documentation of the current Home Assistant release first.
- **Acceptance:** A host test of the discovery payload and the mapping.
- **Test first:** The host test expects `"modes":["off","auto","heat","dry"]`.
- **Depends on:** C4. **Size:** M.
- Done: the pure functions are in `components/pb_ha/pb_ha_fmt.c`: the mode, the action, the parser of `mode/set`, the discovery document of the climate entity, the sensor "DragonBreath Action" and the state document. `tests/run_ha_host_test.sh` tests them. Home Assistant 2026.12.0 has the actions `off`, `heating`, `cooling`, `drying`, `idle` and `fan`. Its discovery keys are `act_t` and `act_tpl`. The mapping of C4 gives only these values. The switch has no default, so a new `Action` code stops the build.
- Done: the state document has the new field `action` with the value of Home Assistant. The climate entity reads it with `act_t`. Read-only mode has no climate entity, so it gets the new sensor "DragonBreath Action". `docs/control-source.md` and `CHANGELOG.md` have the old and new values.
- Decision (agent): the action of `pb_policy_status()` does not depend on the printer state: only the reason does. Thus `pb_ha` calls it with the printer state `unknown`, and needs no printer input from `pb_httpd`. (`pb_httpd` already requires `pb_ha`, so the reverse dependency is a cycle.) The host test of `pb_policy_status()` checks this rule for each printer state.
- Decision (agent): `dry` from Home Assistant changes nothing and logs a warning. Then `pb_ha` publishes the state at once, so Home Assistant shows the true mode again. Each other payload turns the heater off, as before I1. `auto` arms AUTO with its remembered values, as the v3 command `auto` with no `bed_preheat`. With Home Assistant as the control source, AUTO gets no printer input ([app_main.c:319][db-app-ha]), so it waits, and the v3 reason tells it. The web page also lets a person arm AUTO with this source.

### I2. mDNS

- **Change:** Add the TXT records `product=dragonbreath`, `api=/api/v3`, `device_id` and `fw` to the `_http._tcp` service ([dc_wifi.c:94-100][dc-mdns]). Do it in DragonBreath after mDNS starts.
- **Acceptance:** On a dev board, `avahi-browse -rt _http._tcp` shows the records.
- **Test first:** A host test of the record builder.
- **Depends on:** C2. **Size:** S.
- Done: `components/db_portal/db_mdns.c` builds the records, and `tests/run_db_mdns_host_test.sh` tests them. A value that is not known is left out. A value that makes a record longer than 255 bytes (RFC 6763 6.1) is left out, not cut. `db_portal_start()` sets the records after the portal starts, because the portal start sets the device ID. `dc_wifi_start()` starts mDNS before it. A failure logs a warning and the heater continues. `pb_httpd_device_id()` is now in the public header `pb_httpd.h`. The fuzz target `fuzz_portal` has a stub of `mdns_service_txt_set()` that checks each record.
- Decision (agent): the records are always on, also with `read_auth`. `device_id` comes from the MAC address, which the LAN already sees. The ETag of the page already identifies the firmware build with no sign-in. Thus the records show nothing new.
- Open: the check with `avahi-browse -rt _http._tcp` on a dev board. Anya does it, because agents do not flash and send no mDNS queries on the LAN.

### I3. A Prusa Connect Local module

- **Change:** A spike in a separate repository: a Connect Local extension (`module.yaml`) that reads `/api/v3/state` and shows the chamber, the mode and the action next to the printer. It finds the heater through I2 and uses a bearer token. Its types come from `api/openapi.yaml`.
- **Acceptance:** A written result: it works, or a list of the gaps.
- **Test first:** A test of the state parser with the B3 fixtures.
- **Depends on:** C9, I2. **Repos:** a new repository. **Size:** L.
- Done (the process half): the module is in `integrations/connect-local/` of this repository, because Anya creates the repositories. The folder is ready to move to `github.com/anyasabo/dragonbreath-connect`. Its README tells how to check it, build a release and try it.
  - A Go process speaks the wire protocol of the SDK of Prusa Connect v0.1.0-beta.3. It serves `GET /printers/{device}/heater`: the mode, the action, the reason, the chamber and the target of `GET /api/v3/state`.
  - `internal/heater` reads the state. Its tests read the B3 fixtures, and a contract test compares its codes and fields with `api/openapi.yaml`.
  - `internal/discover` sends one mDNS query from an ephemeral port and reads the I2 TXT records. The tests use a fake responder on the loopback interface.
  - Tests of the manifest (the parser of the SDK), of `openapi.json` and of the wire protocol. Two fuzz targets: the state parser and the mDNS records. `mise run test:connect-local` runs `check.sh`: `go mod tidy -diff`, `go vet`, `go test -race` and golangci-lint with all linters. The CI job `connect-local` runs it.
  - `prusa-connect module add` of v0.1.0-beta.3 installed the release into a local configuration in a temporary folder. It accepted the manifest, the options and the egress list. No core ran, and no request went to the server of Anya or to a heater.
  - mise pins Go 1.27.4 and golangci-lint 2.15.0. The `go` line of `go.mod` is 1.26.11, the minimum of the SDK.
- Decision (agent): the module sends the token only to `heater_url`, never to a heater that mDNS found. The bearer token of v3 is the control token, and any device on the LAN can answer an mDNS query. With mDNS, a heater with `read_auth` on refuses the request, and the code tells the person to write `heater_url`.
- Decision (agent): the module uses an mDNS answer only with a private address (RFC 1918). `heater_url` must be `http` on port 80, the port of the egress entry. The module sends one request to the heater at a time and keeps an answer for 2 seconds. The setting `printer` selects the one printer that shows the heater.
- Gaps (the written result):
  1. The card in the browser (`device_card`) is not built. Its bundle needs `@prusa/connect` and `@prusa/connect-ui`, which are not on npm, and a client that `generate-client-sdk` writes. The template builds them from a checkout of Prusa Connect.
  2. No run in a core with a real heater. Anya does it after the card.
  3. mDNS sends one IPv4 query on the default interface. A core in a container with a bridge network does not reach the LAN. Then the person writes `heater_url`.
  4. One instance shows one heater on one printer.
- Done after the review of phase I (fresh agent, range 2391658..11feb41):
  - The module does not send a refused token again until the settings change. The heater has one limiter of failed tokens for all clients, so each new attempt kept the lockout on.
  - The module keeps a failure for 2 seconds, as an answer. The setting `printer` is read with no lock, so a slow heater does not stop the card of another printer.
  - A cancelled request keeps the discovered address. Each other error of a discovered heater forgets it.
  - A discovered heater must use port 80. `check.sh` compares the checkout of the SDK with the commit of the tag. The process also stops on SIGTERM.
  - `pb_ha` clears the retained configs of the three read-only sensors in full-control mode. `docs/control-source.md` tells that the action is `idle` in the control band of the target. `CHANGELOG.md` tells about the mDNS records.
  - Kept: the command `auto` of Home Assistant arms AUTO, as I1 says. With this source, AUTO gets no printer input and does not heat. The web page lets a person do the same, and the docs tell the reason.
  - Kept: `plugin.shutdown` answers and does not close the channel. The modules of Prusa Connect v0.1.0-beta.3 do the same, and the host stops the process.

## Phase R: the old page and v2 leave the image

### R1. The new UI at `/`

- **Change:** Add an optional page callback to `dc_portal_config_t` ([dc_portal.h:40-56][dc-portal-cfg]) in the dragon-core fork. DragonBreath gives the new UI for `/`, `/setup` and the catch-all ([dc_portal.c:715][dc-catchall]). The old page moves to `/classic` until R3 (D43). (Changed: `/legacy` became `/classic`, the name that the page already uses.)
  - Change the text `services.unreadable` (a product schema that the page cannot read). It tells to use the classic page, and the classic page moves to `/classic`. The catalog test of F9 names it.
- **Acceptance:** On a dev board, `/` gives the new UI with the B5 headers. The captive portal opens the setup steps on a phone.
- **Test first:** A host test of the route table: `/` maps to the `db_ui` asset.
- **Depends on:** phase A. **Repos:** dragon-core, DragonBreath. **Size:** M.
- Done: dragon-core [72261e2][dc-serve-page] adds `serve_page` to `dc_portal_config_t`. If it is set, `spa_get()` calls it for `/`, `/setup` and the catch-all `/*`. The captive portal uses the catch-all, so a phone on the setup access point gets the new page. (Changed: a page handler, not an asset callback. The new page needs its security headers, and an asset has no headers.) The route count does not change: httpd refuses a second handler for `/`, so the product cannot register its own `/`.
- Done: `db_portal.c` sets `serve_page` to `db_ui_page_get()`. `db_ui_register()` adds two routes. `/next` serves the same page, for old links and bookmarks. `/classic` serves the page of `dc_ui` with the headers of `spa_get()`. It has no CSP, because its inline scripts have no hashes. The check of C1 counts 66 of 80 handlers.
- Done: the ETag of each page is the first 8 bytes of the ELF SHA-256, with `Cache-Control: no-cache`. A browser that kept the old page at `/` asks with the ETag of the old firmware. The new firmware has a new ELF, so the browser gets the new page. `tests/db_ui_host_test.c` checks the routes, the headers, the bodies and the 304. If `db_portal.c` does not give `serve_page`, the fuzz target `fuzz_portal` fails.
- Done: the page uses hash routes and API paths from the root, so it works at each path of the captive portal. `web/e2e/routes.spec.ts` opens the AP fixture at `/generate_204`, `/hotspot-detect.html`, `/setup` and `/next`, and follows the setup link.
- Done: the Wi-Fi dialogs give the address `http://NAME.local/`. A product schema that the page cannot read links to `/classic`. The firmware pages link to `/`, which is now the new page. After a firmware update, the old page goes to `/`, the new page.
- Done: the new page sends `frame-ancestors 'none'` (D12). An embed in Fluidd or Mainsail (README) must use `/classic` until L1. `CHANGELOG.md` and `README.md` tell it.
- Open: the device checks. Anya does them, because agents do not flash. `curl -sI http://HEATER/` gives the CSP of `web/dist/headers.json`. `/classic` gives the old page. A phone on the setup access point opens the setup steps of the new page.

### R2. The tools use v3

- **Change:** Move these files from v2 and `/settings` to v3:
  - `tools/capture.py`, `tools/smoke.py`, `tools/diag.py`, `tools/dbcapture_common.py` and their tests
  - `docs/CAPTURES.md` and `docs/SMOKE_TEST.md`
  - (Changed: `tools/hil.py` and `docs/HIL.md` use only the serial protocol DBHIL, not the HTTP API. They have nothing to move. `tools/synth_capture.py` and `tools/analyze_capture.py` read the rows and the header of `capture.py`, so they move too.)
- **Acceptance:** `rg -n 'api/v2|/settings\b' tools tests/*.py` finds only four places. They are the lease of smoke step 3, its mock, the test of the route check (`tests/test_openapi_routes.py`) and a comment of `analyze_capture.py` about old captures. (Changed: v3 has no lease (D21), so the lease watchdog of smoke step 3 needs v2.) The Python tests pass.
- **Test first:** The smoke test with a v3 fixture. It fails on the v2 parser.
- **Depends on:** C10. **Size:** M.
- Done: [8c1bc75][db-r2-api] adds the values that `analyze_capture.py` needs to v3: `heater.duty`, `heater.constraint` (the code `HeaterConstraint`), `fan.percent`, `printer.chamber_c`, `first_heat.ptc_rise_c`, `first_heat.chamber_rise_c` and `Info.rref_kohm`. They are additions (D5). (Changed: the item did not name them. Without them, a v3 capture loses columns that the analysis reads.)
- Done: `smoke.py` uses v3, and `/api/v1/system/console` for the token check. Step 3 sends the v2 `power_on` with a lease and the v2 heartbeat. A test makes sure that no other step sends a v2 request. Step 5 passes on the fault code `panic_off`, because v3 has no control source and no lease. When R3 removes v2, step 3 needs a new design, or a v3 lease (D21).
- Done: `capture.py` sends the v3 `heat` with a device deadline: the maximum duration of the scenario in whole hours (for `first-heat`: `--wait` + `--heat-seconds`). It has no heartbeat thread now. If the tool stops without its OFF, the heat continues until the deadline, as a Manual run of the page. Before R2, the lease stopped the heat after the comms timeout. Anya decides about a v3 lease for captures.
- Done: v3 does not tell who started a run. The tools count a `heat` run at their own target as their own run. Another run is not theirs, and the tools do not send OFF over it.
- Done: `state.csv` keeps its columns. Since R2, `method` comes from the settings, `source` is `target.source` and `reason` is `safety.code`. `analyze_capture.py` also reads the header of a capture before R2. `diag.py` has its first test (`tests/test_diag.py`). The flags of the tools do not change. The output of `smoke.py` says `comms_timeout_s` (seconds) in place of `comms_ms`.
- Done: the fixes of the review. The device sends the target with one decimal, so the tools round `--target` to 0.1 and compare with a tolerance. Before, a target such as 40.25 was not "our run", and an exit path sent no OFF. `replay_capture.py` reads the foldback cut of a v3 header. The `reason` column is empty with no fault, as before R2.
- Open: two limits of v3 for `smoke.py`. Step 3 accepts the code `emergency`, and other trips also use that code. The trip time check stays. v3 has `comms_timeout_s` in whole seconds, so step 3 restores a v2 value such as 30500 ms as 30 s.

### R3. Remove the old page and v2

- **Change:**
  - Make `dc_ui` optional in `dc_portal` (dragon-core fork). Drop `dc_ui` from [main/idf_component.yml][db-idf-comp].
  - Remove `/classic`, the v2 routes ([pb_httpd.c:1562-1582][db-routes]), `/settings`, `/api/v2/presets`, and `tests/check_api_v2_contract.sh`. Move `bambu/scan` and `bambu/discovered` to v3.
  - Keep the lease support of `pb_policy` (`pb_policy_lease_t`) and its host tests. A v3 lease later uses it (D21).
  - Rename `docs/api-v2.md` to `docs/api.md`. Keep the rules and the safety text, and link to `api/openapi.yaml` for the fields.
- **Acceptance:** The ELF has no symbol `_binary_dc_ui_app_html_gz_start`. The C1 route check passes.
- **Test first:** A check in `tools/elf_check.py` for that symbol. It fails before the change.
- **Depends on:** R1, R2, and Anya uses the new page on the heater first (D43). **Repos:** dragon-core, DragonBreath. **Size:** M.
- Done: if the build has `dc_ui`, `dc_portal` links it. Otherwise it does not need it. Without it and without a page callback, `/` gives 404. DragonBreath pins the dragon-core commit of that change.
- Done: `/diag` reads `/api/v3/info` and `/api/v3/events`. The plan did not name it, but it used v2.
- Done: `tests/check_portal_contract.sh` (task `check:portal`) keeps the checks of the old script that are not about v2. `tests/check_openapi_routes.py` now refuses a `/api/v2` route.
- Done: step 3 of `smoke.py` checks the device deadline of a timed v3 heat run. No HTTP route starts a lease now. Only Home Assistant and Klipper MQTT start one.
- Open: no smoke step tests the comms watchdog on the heater now. Step 4 needs a latched fault, so it skips in a full run. A v3 lease (D21) or an MQTT step can close the gap.
- Open: the Klipper helper `dragonbreath-klipper` sends v2 commands and the v2 heartbeat. It needs a v3 release before a Klipper user installs R3.
- Open: the old NVS key of the presets stays until a factory reset. No code reads it.

### R4. Documents

- **Change:** Update `README.md`, `docs/USING_THE_HEATER.md`, `docs/FEATURES.md`, `docs/FORK.md` and `CLAUDE.md` for the new UI and v3.
- **Acceptance:** `rg -uuu -g '!.git' 'dc_ui|app.html|api/v2' .` finds only `CHANGELOG.md`.
- **Test first:** Not applicable: documents.
- **Depends on:** R3. **Size:** S.

## Phase L: later

- L1. A setting with a list of hosts for `frame-ancestors`, for Klipper users who embed the UI in Fluidd or Mainsail.
- L2. If a translator volunteers, a second language: one catalog file each, served by the device, connected to Weblate.
- L3. `/diag` and `/console` in the UI.
- L4. A History place (events and a longer chart).
- L5. The firmware in Rust. `api/openapi.yaml`, the fixtures and the Playwright tests are its contract.
- L6. Device TLS with `esp_https_server` (D29). First a heap project: a TLS server connection needs about 40 KB of contiguous heap. Post-quantum key exchange waits for [mbedTLS ML-KEM][mbedtls-mlkem].
- L7. A mock server from `api/openapi.yaml` (Prism) for integration work (D17).

## Skill items that do not apply

Do not do these items of the web-quality and frontend-design skills:

- SEO, HTTPS and HSTS, subresource integrity, a CDN, code splitting
- image formats, web fonts, source maps in flash, real-user monitoring, WebMCP
- the distinctive aesthetic of frontend-design From frontend-design, apply only the writing rules: a button says what it does, an action keeps one name, an error tells what went wrong and how to fix it.

[db-root]: https://github.com/anyasabo/DragonBreath/tree/f304f500d2365f768e5cb4c76624611154b611c2
[db-idf-comp]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/main/idf_component.yml#L28-L39
[db-state]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L257-L448
[db-auth]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L112-L209
[db-safety]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L431-L446
[db-command]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L672-L805
[db-sse]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L881-L920
[db-settings]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L963-L1017
[db-routes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_httpd/pb_httpd.c#L1562-L1582
[db-portal-routes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/db_portal/db_portal.c#L957-L981
[db-uri-max]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/db_portal/db_portal.c#L993
[db-auto-tick]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L1437-L1467
[db-app-env]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/main/app_main.c#L264-L380
[db-oem-parity]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/docs/OEM_PARITY.md?plain=1#L16
[db-set-fan]: https://github.com/anyasabo/DragonBreath/blob/7aefc3b805fa0ce694398604e3d295b25f05311d/components/pb_policy/pb_policy.c#L920-L950
[db-restore]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L1426-L1431
[db-bootmode]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_policy/pb_policy.c#L566-L580
[db-fault-codes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_heater/include/pb_heater.h#L24-L36
[db-metrics-causes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_metrics/pb_metrics_fmt.c#L16-L29
[db-metrics-mode]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_metrics/pb_metrics_fmt.c#L398-L403
[db-ha-modes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_ha/pb_ha.c#L202
[db-ha-mode]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_ha/pb_ha.c#L259
[db-app-ha]: https://github.com/anyasabo/DragonBreath/blob/23916589953c1476d2bd6b984c951a467be9b8dd/main/app_main.c#L319-L322
[db-version]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/CMakeLists.txt#L9-L30
[db-partitions]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/partitions.csv#L11-L12
[db-contract-metrics]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tests/check_api_v2_contract.sh#L52-L59
[db-sbom]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tools/sbom/sbom.sh#L32-L77
[db-license-test]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/tests/test_license_check.py
[db-ci-build]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/.github/workflows/firmware-build.yml#L255-L270
[db-ci-sbom]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/.github/workflows/firmware-build.yml#L271-L301
[dc-root]: https://github.com/anyasabo/dragon-core/tree/1a6a07727e1f097e30e48c87d28f324688ad8fbc
[dc-spa-get]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L144-L174
[dc-console-tok]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L469-L471
[dc-builtins]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L687-L701
[dc-catchall]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/dc_portal.c#L715
[dc-serve-page]: https://github.com/anyasabo/dragon-core/commit/72261e2b2fb67f35cfa6d35c3a2ba8b522a15ee0
[dc-portal-cfg]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_portal/include/dc_portal.h#L40-L56
[dc-mdns]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_wifi/dc_wifi.c#L94-L100
[dc-app]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html
[dc-app-conn]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2735-L2751
[dc-app-display]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1928-L1971
[dc-app-progress]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2599-L2603
[dc-app-chart]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1885-L1925
[dc-app-presets]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L920-L931
[dc-app-quick]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2771-L2773
[dc-app-setoff]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2655-L2661
[dc-app-filter]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2532-L2545
[dc-app-clear]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2827
[dc-app-lease]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2663-L2733
[dc-app-manual]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2884-L2910
[dc-app-auto]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L2911-L3027
[dc-app-autoarm]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3092-L3095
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
[dc-app-reset1]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1768
[dc-app-setup]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1536-L1713
[dc-app-wifi]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1716-L1721
[dc-app-token]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L3370-L3388
[dc-app-ota]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1724-L1744
[dc-app-release]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1745-L1767
[dc-app-console]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1722
[dc-app-identity]: https://github.com/anyasabo/dragon-core/blob/1a6a07727e1f097e30e48c87d28f324688ad8fbc/components/dc_ui/www/app.html#L1772-L1849
[renovate-preset]: https://github.com/renovatebot/renovate/blob/05fd27b8dbbf2df447169d6532010f4531fdefb4/lib/config/presets/internal/config.preset.ts#L4-L16
[ts7-svelte]: https://github.com/sveltejs/language-tools/issues/3063
[ts7-tseslint]: https://github.com/typescript-eslint/typescript-eslint/issues/10940
[esp32-sveltekit]: https://github.com/theelims/ESP32-sveltekit/blob/81827a2af9410b91741ece1a23cf6ee95877b757/scripts/build_interface.py#L106-L155
[db-metrics-modes]: https://github.com/anyasabo/DragonBreath/blob/f304f500d2365f768e5cb4c76624611154b611c2/components/pb_metrics/pb_metrics_fmt.c#L10-L12
[mbedtls-mlkem]: https://github.com/Mbed-TLS/mbedtls/issues/9803
[db-r2-api]: https://github.com/anyasabo/DragonBreath/commit/8c1bc75530a33289ae191a81cbee20c7285dafb7
