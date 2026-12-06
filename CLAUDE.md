# DragonBreath fork: notes for agents

This fork runs on the chamber heater of Anya's Prusa CORE One L. Commit to `fork`. If two agents work at the same time, each uses a branch `anya/NAME` and merges it into `fork`. Upstream PRs are not a priority. `README.md` describes the components.

## How to work

- Simple and maintainable wins. If more work now gives less maintenance later, do the work now.
- Observability is first class. Each new feature comes with its metrics and its structured logs.
- Logs use the field names of the Elastic Common Schema (ECS) by default: `@timestamp`, `log.level`, `message`, `event.code`.
- Use static analysis and tests where possible. If a check can find a problem earlier, add the check.
- Define each fact in one place: a version, a command, a schema, a code. Generate the other uses from it. CI calls the same scripts as a local run.

## Commands

mise is the task runner and pins the tools (`mise.toml`, `mise.lock`). CI calls the same tasks. `mise tasks` lists them.

- `mise install`: install the tools. The devspace script does it in each new container.
- `mise run check`: the static checks (OpenAPI, API v2 contract, workflows, cppcheck). `check:api-v2` needs `managed_components/` from a firmware build.
- `mise run test`: the C host tests, the Python tests and the UI tests.
- `mise run build:ui`: build the UI into `web/dist/` (`index.html`, `index.html.gz`, `headers.json`). The firmware build embeds it at `/` (`components/db_ui`), with `/next` as a second address. The old page is at `/classic` until R3 (`docs/ui-roadmap.md`, D43). If it is missing, the firmware build fails. `mise run build` builds the UI, then the firmware.
- `mise run size:ui`: build the UI, then print the gzip size of the page, of the message catalog, of the largest modules and of each npm package. If the page is more than 96 KiB after gzip, the firmware build fails (`tests/check_ui_budget.sh`).
- `mise run test:ui`: `npm ci`, the Playwright browser, then `npm run all` in `web/` (svelte-check, Prettier, ESLint, Vitest, the build, Playwright with axe), then the reproducible build check.
- `mise run build:firmware [PROFILE ...]`: build firmware profiles (`dev`, `release`, `hil-devboard`, `hil-devboard-uart`, `debug-devboard-native`, `extra-warnings`). The script `tools/build-firmware.sh` lists the build directories.
- `mise run check:firmware [BUILD_DIR]`: the ELF and stack checks of a release build.
- `mise run test:fuzz [SECONDS]`, `mise run test:coverage`, `mise run sbom create BUILD_DIR OUT_DIR`.
- `mise run check:ui-toolchain`: the SBOM of the UI toolchain, with Grype and npm audit. A finding is a warning.
- In the devspace, run each heavy task with the lock: `flock /workspaces/prusa/.heavy.lock nice -n 10 mise run test`.
- A CI step runs only `mise run TASK`, a task script or a script in `tools/ci/`. `mise run check:workflows` checks it.

## Web UI

The web UI (`web/`) is the control page of the heater. A person opens it on a phone next to the printer or on a desktop, on the home LAN. The plan is `docs/ui-roadmap.md`.

### Priorities, in this order

1. **A correct state and safety.** Always show the true mode, what the heater does now, and why. A stale or wrong state is the worst defect. One accidental tap never starts heat.
2. **Accessibility.** WCAG 2.2 AA in the light and the dark theme. Each control has a visible text label and works with the keyboard and a screen reader. Never show information with color or an icon alone.
3. **Maintainability.** Simple, typed, tested code. Each change comes with a test that fails before the change.
4. **Appearance.** Plain and familiar, like a thermostat or Home Assistant. No decoration, animation or new visual style.

### Rules

- Show four values, each with a label: the mode, the action, the target with its source, and the reason for no heat.
- A button label tells what the button does ("Arm AUTO", "Turn off"). An action has one name everywhere. An error tells what went wrong and how to fix it.
- Each command shows progress, then the result. A failed command shows its error next to its control.
- We own the firmware, the API, the metrics and the Grafana dashboard. If one of them does not fit, change it. The page never guesses a state.
- The API is versioned and also serves integrations (Home Assistant, a Prusa Connect Local module). It sends codes, not English sentences. The OpenAPI document is the contract. A breaking change goes into a new version.
- The page is one small gzip file in flash. It works with no internet: no CDN, web font or image.
- All user text is in the message catalog. Format numbers, units and times with `Intl`.
- Use the latest stable version of each tool and dependency. If a pin is older, write the reason and the upstream issue next to it.

### Browser tools

- Use the Chrome DevTools MCP of this project (`.mcp.json`). It runs headless and opens only `localhost` and `127.0.0.1`.
- Never point a browser tool at the real heater. A click there changes a real device.
- The MCP and Playwright run Chrome with `--no-sandbox`, because the devspace host blocks unprivileged user namespaces.
- Chrome for Testing is in `$DEVSPACE_DEPS/chrome-for-testing`. To change the version, run `npx @puppeteer/browsers install chrome@VERSION --path "$DEVSPACE_DEPS/chrome-for-testing"` and change the path in `.mcp.json`.
- In `web/`: `npm run dev` starts Vite on `127.0.0.1`. The MSW worker answers the API with the fixture of `?fixture=NAME`: a name of `api/fixtures/state/`, `stream_stopped` or `offline` (`src/mocks/handlers.ts`). `npm run test:e2e` runs Playwright against the preview of the built file, with the same handlers through `@msw/playwright` (`e2e/fixtures.ts`). `npm run build:pseudo` builds `dist-pseudo/` with the pseudo catalog (T1). The Playwright project `pseudo` tests it. Playwright starts the preview of both builds, so run `npm run build && npm run build:pseudo` before a single spec. `npm run format` writes the Prettier style. `DB_PREVIEW_FIXTURE=NAME npm run preview:mocks` serves the built file with the mocks, for Lighthouse (`web/ACCESSIBILITY.md`).
- Playwright uses its own Chromium headless shell. In the devspace, `tools/ui.sh` sets `PLAYWRIGHT_BROWSERS_PATH=$DEVSPACE_DEPS/ms-playwright`. To run `npx playwright` by hand, set it too.
