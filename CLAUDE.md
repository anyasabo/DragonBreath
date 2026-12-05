# DragonBreath fork: notes for agents

This fork runs on the chamber heater of Anya's Prusa CORE One L. Commit to `fork`. If two agents work at the same time, each uses a branch `anya/NAME` and merges it into `fork`. Upstream PRs are not a priority. `README.md` describes the components.

## How to work

- Simple and maintainable wins. If more work now gives less maintenance later, do the work now.
- Observability is first class. Each new feature comes with its metrics and its structured logs.
- Logs use the field names of the Elastic Common Schema (ECS) by default: `@timestamp`, `log.level`, `message`, `event.code`.
- Use static analysis and tests where possible. If a check can find a problem earlier, add the check.
- Define each fact in one place: a version, a command, a schema, a code. Generate the other uses from it. CI calls the same scripts as a local run.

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
- When the UI has its build and its tests, write their commands here.
