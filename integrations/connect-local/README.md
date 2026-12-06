# DragonBreath module for Prusa Connect Local

This module of [Prusa Connect Local][pcl] reads the state of a DragonBreath chamber heater. It serves the chamber temperature, the mode and the action of the heater for the card of its printer. It is the spike of roadmap item I3 (`docs/ui-roadmap.md` of the DragonBreath firmware).

Status: the process half works and has tests. The card in the browser is not built yet. "Gaps" tells the reasons.

The folder is ready to move to its own repository, `github.com/anyasabo/dragonbreath-connect`. The host makes the namespace of the module from that address: `com.github.aux.anyasabo.dragonbreath-connect`.

## What it does

- The route `GET /printers/{device}/heater` gives the part of `GET /api/v3/state` of the heater that a card shows: `mode`, `action`, `reason`, `chamber_c`, `chamber_status`, `target_c`, `device_id` and `firmware`. `openapi.json` is the contract of the route.
- Only the printer of the setting `printer` gets the state. Each other printer gets the code `NOT_THIS_PRINTER`, so its card shows nothing.
- The module sends no command to the heater. It only reads the state.
- The module sends one request to the heater at a time, and keeps an answer for 2 seconds. The HTTP server of the heater serves one request at a time.

## Settings

| Setting | Type | What it does |
|---|---|---|
| `printer` | string | The ID of the printer in Prusa Connect. The ID is in the address of the page of the printer: `/printers/ID`. |
| `heater_url` | url | The address of the heater, for example `http://192.168.1.50`. Use only `http` and port 80. If it is empty, the module finds the heater with mDNS. |
| `token` | secret | The control token of the heater. The heater needs it only if `read_auth` is on. |

## Security

- The module sends the token only to `heater_url`. Any device on the LAN can answer an mDNS query. Thus, with mDNS, the module sends no token, and a heater with `read_auth` on refuses the request (`HEATER_REFUSED_TOKEN`). For a heater with `read_auth` on, write `heater_url`.
- The token of API v3 is the control token. The heater serves plain HTTP, so the token is clear text on the LAN.
- If the address of an mDNS answer is not private (RFC 1918), or its port is not 80, the module does not use it. Thus an answer cannot point the module at the loopback interface, at a metadata address or at the internet. An answer can point the module at port 80 of another LAN host, for example the server. Then the module sends a request with no token, and refuses a body that is not a v3 state. The egress list of `module.yaml` cannot name these hosts.
- The module never follows a redirect, because a redirect can send the token to another host.
- The codes of the heater do not send the detail to the browser, because the detail has the address of the heater. The log of the module keeps the detail.

## How to check and build

The [mise][mise] tasks of the firmware repository pin Go and golangci-lint.

```sh
mise run test:connect-local          # check.sh: go mod tidy -diff, go vet, go test -race, golangci-lint
sh integrations/connect-local/release.sh   # release/: module.yaml, README.md and the Linux binaries
```

The Prusa Connect SDK is not published as a Go module. As in the template [prusa-connect-extension-example][template], `check.sh` clones Prusa Connect at the tag `CORE_REF` into `.core/`, and `go.mod` replaces the SDK with `.core/sdk`. To use a local clone, set `CORE_REPO`, for example `CORE_REPO=file:///workspaces/prusa/prusa-connect`.

## How to try it

Try the module on a local core first, not on the server.

1. Run `mise run test:connect-local`, then `sh integrations/connect-local/release.sh`.
2. Write a configuration file for a local core, as `make install` of the template does. The file `config.yaml` sets `core.overlay`, `core.modules`, `core.authz.database` and `core.api.addr: 127.0.0.1:18480`.
3. Install the release: `go -C integrations/connect-local/.core run ./cmd/prusa-connect module add github.com/anyasabo/dragonbreath-connect@0.1.0 -config FILE -from "$PWD/integrations/connect-local/release" -approve`. The command shows the settings and the egress list.
4. Write the settings in the `config` block of the instance `sink: dragonbreath`, or on the page of the module under Settings, Extensions.
5. Start the core. Read the state with `GET /api/v1/modules/com.github.aux.anyasabo.dragonbreath-connect/printers/ID/heater`.

On the server, use the same `module add` command with the configuration file of the server. The core must be v0.1.0-beta.3 or newer.

## Gaps

1. The card in the browser is not built. The bundle needs `@prusa/connect` and `@prusa/connect-ui`, which are not on npm yet, and a client that `generate-client-sdk` writes from `openapi.json`. The template builds them from the checkout in `.core/`. The next step: copy `ui/` and `client/` of the template, declare `ui.contributes.device_card`, and register a card that reads `read-heater` with the `deviceId` of the card.
2. No test has run the module in a running core against a real heater. The tests use the wire protocol of the SDK, `httptest` and a fake mDNS responder on the loopback interface.
3. mDNS sends one IPv4 query on the default interface of the server. If the core runs in a container with a bridge network, the query does not get to the LAN. Then write `heater_url`.
4. One instance shows one heater on one printer.

[pcl]: https://github.com/prusa3d/prusa-connect
[template]: https://github.com/prusa3d/prusa-connect-extension-example
[mise]: https://mise.jdx.dev
