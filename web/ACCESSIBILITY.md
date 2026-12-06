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

## The manual audit (A3)

Date: 2026-12-06. Playwright with Chromium (headless), against the mock preview of the built file. The method is the manual checks of the accessibility audit of the web-quality skills. An agent did these checks with a script. A real screen reader is not in this audit: the owner checklist is in A3 of `docs/ui-roadmap.md`.

| Check                           | Method                                                                                                                                | Result                                                                                                                                                                                                                                                                                                                                                                                                                      |
| ------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Keyboard only                   | The flows of A1 (`e2e/a11y-keyboard.spec.ts`), and the Tab order of the dashboard, the list of Settings and each section at 1280 px   | Pass. The Tab order is the visual order. Each control has a visible focus.                                                                                                                                                                                                                                                                                                                                                  |
| Accessibility tree              | The ARIA snapshot of each page                                                                                                        | Pass. Each page has one `banner`, one `main` and a named navigation. A section has an `h2`, and each group is a `region` with an `h3`. A group of radios has a name.                                                                                                                                                                                                                                                        |
| Reflow (WCAG 1.4.10)            | A browser zoom of 200 % and 400 % (640 and 320 CSS px wide)                                                                           | Pass: no horizontal scroll, no clipped text. The A1 matrix checks 320 px for each state.                                                                                                                                                                                                                                                                                                                                    |
| Text at 200 % (WCAG 1.4.4)      | The root font size at 200 % at 390 px and 1280 px, as the font size setting of a browser or of Android does. The test runs at 390 px. | Fixed. At 390 px, the page was up to 130 px wider than the screen. Now the page has no horizontal scroll. A long word breaks inside the word if it is wider than its column. The text in a field scrolls in the field. Test: `e2e/a11y-matrix.spec.ts`, "text at 200 %".                                                                                                                                                    |
| Reduced motion                  | A search of the CSS and the code for a transition, an animation and a smooth scroll                                                   | Pass: the page has no motion.                                                                                                                                                                                                                                                                                                                                                                                               |
| Forced colors                   | `forced-colors: active`, and a read of the CSS for a state that only a color or a background shows                                    | Fixed. A transparent border shows in forced colors. Each link of the side menu of Settings had the bar of the current section. Now only the current section has a border. Test: `e2e/settings-layout.spec.ts`, "forced colors". The other states have a border, a bold text or a word, and not only a color. Headless Chromium does not draw the system colors, so a real Windows contrast theme is in the owner checklist. |
| Target size (WCAG 2.5.8)        | The A1 matrix measures each target                                                                                                    | Pass: each target is 24 by 24 CSS px or more, or it is a link in a sentence.                                                                                                                                                                                                                                                                                                                                                |
| Text contrast                   | axe in the A1 matrix, both themes                                                                                                     | Pass.                                                                                                                                                                                                                                                                                                                                                                                                                       |
| Non-text contrast (WCAG 1.4.11) | The pixels of a native radio and checkbox (checked and unchecked), and the theme colors                                               | Pass. Each value is 3:1 or more.                                                                                                                                                                                                                                                                                                                                                                                            |

The non-text contrast, as a ratio to the card (`--surface`):

| Part                                                             | Light | Dark |
| ---------------------------------------------------------------- | ----- | ---- |
| The border of an unchecked radio or checkbox (Chromium draws it) | 4.54  | 4.42 |
| The border of an unchecked radio or checkbox, to its inside      | 4.54  | 3.04 |
| A checked radio or checkbox (`accent-color`)                     | 7.06  | 8.76 |
| The border of a field (`--border`)                               | 4.63  | 4.10 |
| The focus outline (`--focus`)                                    | 7.06  | 8.76 |
| The target line of the chart (`--chart-target`)                  | 6.54  | 7.72 |
