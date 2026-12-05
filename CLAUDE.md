# DragonBreath fork: notes for agents

This is the fork of DragonBreath on the chamber heater of Anya's Prusa CORE One L. `fork` is the published branch. Commit to `fork`. If two agents work at the same time, each uses its own branch `anya/NAME` and merges it into `fork`. Upstream PRs are welcome, but they are not a priority. Read `README.md` for the components.

## Web UI brief

A new web UI replaces the page of dragon-core (`components/dc_ui` in dragon-core). It is for DragonBreath only. The plan is in `docs/ui-roadmap.md`.

The web UI is the control page of a chamber heater inside a 3D printer enclosure. The device is on a home LAN. A person opens the page on a phone next to the printer or on a desktop. The person wants to know the state at a glance, and to change it safely.

### Priorities, in this order

1. **Safety and a correct state.** The page must always show the true mode, what the heater does now, and why. A wrong or stale state is the worst defect. A heating action is never one accidental tap.
2. **Accessibility.** Meet WCAG 2.2 AA in the light and the dark theme. Every control has a visible text label and works with the keyboard and a screen reader. Do not show information with color or an icon alone.
3. **Maintainability.** Prefer simple, typed, tested code that a person can read in one pass. Each change comes with a test that fails before it.
4. **Appearance.** Plain and familiar. Match the conventions of Fluidd, Mainsail, Home Assistant and a thermostat. Do not take aesthetic risks, and do not add decoration, animation or a new visual style. A user must understand the page with no explanation.

### Conventions

- Model the state as a thermostat does. Show each of these four values with a label:
  - the **mode**: Off, Auto, Manual or Dry
  - the **action**: idle, waiting, heating, holding, drying, cooling down, filtering or fault
  - the **target** and its source
  - the **reason** for no heat
- A button label tells exactly what the button does ("Arm AUTO", "Turn off"). An action keeps one name everywhere. An error message tells what went wrong and how to fix it.
- We own the firmware, the page, the metrics and the Grafana dashboards. If the API or a metric does not fit, change it. Do not make the page guess.
- The API is also for integrations: a Prusa Connect Local module, Home Assistant, and other printer managers. Design it for a client that is not this page: machine codes, not English sentences, and a written contract.
- Each command shows that it is in progress, then the result. A failed command shows an error next to its control.
- The device serves the page from flash as one gzip file. Keep it small: do not add a large dependency, a web font or an image. The page must work with no internet. Do not load anything from a CDN.
- Use the latest stable version of each tool and dependency. If you must keep an older version, write the reason next to the pin.
- Use `Intl` for numbers and dates. Keep all user text in one place, so that a translation is possible later.

### Checks

- To look at the page in a browser, use the Chrome DevTools MCP of this project (`.mcp.json`). It runs headless and can open only `localhost` and `127.0.0.1`. Never point a browser tool at a real heater: a click there changes a real device.
- The MCP starts Chrome with `--no-sandbox`, because the devspace host blocks unprivileged user namespaces (`kernel.apparmor_restrict_unprivileged_userns = 1`). Playwright also turns off the sandbox by default. The URL allow-list limits the browser to local pages. Verified on 2026-12-05: a navigation and a `fetch()` to the heater address fail.
- Chrome for Testing is in `$DEVSPACE_DEPS/chrome-for-testing`. Install another version with `npx @puppeteer/browsers install chrome@VERSION --path "$DEVSPACE_DEPS/chrome-for-testing"`, then change the path in `.mcp.json`.
- The plan of the UI work is in `docs/ui-roadmap.md`. When the UI has its build and its tests, write their commands here.
