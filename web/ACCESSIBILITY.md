# Accessibility of the web UI

The target is WCAG 2.2 AA in the light and the dark theme (`CLAUDE.md`, priority 2). This file has the results of the measurements of phase A of `docs/ui-roadmap.md`. The automatic gate is the Playwright suite (A1): `web/e2e/a11y-matrix.spec.ts` and `web/e2e/a11y-keyboard.spec.ts`. A score of 100 is not WCAG conformance. Automatic tools find only a part of the barriers.

## Lighthouse (A2)

Date: 2026-12-06. Lighthouse 13.7.0, mobile (the default form factor), Chrome for Testing 158, headless. The page is the built file (`web/dist/index.html`) with the headers of `dist/headers.json`, and the API is the mocks of `src/mocks/`.

| Fixture        | URL                                                                        | Accessibility | Best practices |
| -------------- | -------------------------------------------------------------------------- | ------------- | -------------- |
| `off`          | `/`                                                                        | 100           | 100            |
| `off`          | `/#/settings`                                                              | 100           | 100            |
| `off`          | each section: `heating`, `sensors`, `network`, `security`, `device`, `log` | 100           | 100            |
| `fault`        | `/`                                                                        | 100           | 100            |
| `off_printing` | `/`                                                                        | 100           | 100            |
| `setup_ap`     | `/`                                                                        | 100           | 100            |
| `offline`      | `/`                                                                        | 100           | 96             |

- `offline`: the mocks answer each request with HTTP 500, and Chrome writes each failed request in the console (audit `errors-in-console`). This is the state that the fixture tests, not a defect.
- The first run had best practices 96 on each URL: the preview had no `/favicon.ico`, but the firmware serves one (`components/db_portal/www/favicon.png`). The mock preview now serves that file.

To measure again (only on this machine, never on the heater):

1. In `web/`: `npm run build`.
2. `DB_PREVIEW_FIXTURE=off npm run preview:mocks -- --port 4174`. The variable selects the fixture, as `?fixture=NAME` of the dev server.
3. `CHROME_PATH=$DEVSPACE_DEPS/chrome-for-testing/chrome/linux-158.0.8127.107/chrome-linux64/chrome npx lighthouse@13.7.0 "http://127.0.0.1:4174/#/settings/heating" --only-categories=accessibility,best-practices --chrome-flags="--headless=new --no-sandbox" --blocked-url-patterns='*api.github.com*'`.

The release check of the group Firmware asks GitHub. `--blocked-url-patterns` stops that request.
