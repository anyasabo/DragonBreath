# Control source — how DragonBreath decides who drives the heater

DragonBreath follows **exactly one controller at a time**. This is deliberate: the
device drives a **mains-powered heater**, and letting two systems set the target at
once ("Klipper says 60 °C, Home Assistant says 80 °C") is an ownership hazard, not a
feature. So there is always a single owner of the setpoint — never several.

## The sources

| Source | What it does |
|---|---|
| **Klipper (Moonraker)** | Follows the printer over the Moonraker WebSocket. AUTO follows the active print's DragonBreath filament-zone target. The default and shipped path. |
| **Bambu (LAN)** | Follows a Bambu Lab printer over LAN MQTT. AUTO follows the active print's DragonBreath filament-zone target (read-only from the printer; DragonBreath still owns the heater). |
| **Prusa (PrusaLink)** | Follows the printer over PrusaLink. AUTO follows the active print's DragonBreath filament-zone target, like Klipper/Bambu — the loaded filament is read from PrusaLink (`/api/printer` `telemetry.material`). With no material or no matching zone, AUTO stays idle (no bed-follow fallback). |
| **Home Assistant** | HA is the **controller** — a climate entity + sensors auto-appear via MQTT discovery, and HA sets target / on / off. |
| **None (unbound)** | No external controller. The heater is driven only from the DragonBreath web UI (or left idle). |

Only the **selected** source has control. In particular, **Home Assistant is
full-control only while it is the selected source.** It may optionally publish
read-only telemetry alongside a printer source, but it cannot send heater commands
in that monitor role.

### Klipper AUTO vs. the `dragonbreath-klipper` helper

Within the Klipper source the chamber can be driven two ways, and — by the same
one-owner rule — they must not both run:

- **AUTO** — DragonBreath follows the active print itself, over its own Moonraker
  connection.
- **The `dragonbreath-klipper` helper** — a Klipper module (`[dragonbreath]`) that
  commands the heater from `M141` / `M191` / `SET_HEATER_TEMPERATURE`. Installing its
  active configuration is itself choosing a manual controller (it even sends a
  safety OFF on connect, which used to silently disarm AUTO).

You no longer have to remember to turn one off. DragonBreath detects the helper on
Moonraker (its `[dragonbreath]` object) and **AUTO automatically defers to it**: AUTO
stays armed but does not drive the heater while the helper is installed (the dashboard
shows *"AUTO paused — Klipper helper is active"*). Remove the helper's active
`[dragonbreath]` configuration and AUTO resumes on the next tick. In short:

- **Want AUTO?** Don't install (or disable) the `dragonbreath-klipper` helper.
- **Want slicer / start-macro control?** Install the helper — AUTO steps aside on its own.

## Switching sources — and why there's an Unbind

Because only one source owns the heater, moving control from a printer to Home
Assistant (or to nothing) is a deliberate step. The **Unbind** button on the setup
page mirrors stock's "disconnect":

1. **Unbind** the current source — this clears that source's saved connection
   details and drops the control source to **None**.
2. Pick the new source (e.g. **Home Assistant**), enter its details, and save.

Unbinding a printer is how you "make HA the primary": once no printer is bound,
select Home Assistant and it becomes the sole controller with full control.

## Control source is not control mode

Selecting **Klipper / Moonraker** as the source does not mean that slicer commands
and AUTO can drive the target together. In Klipper source mode, choose either:

- DragonBreath AUTO, with no `M141`/`M191` heater commands in the sliced G-code; or
- manual slicer/Klipper control through `M141`, `M191`, or
  `SET_HEATER_TEMPERATURE`, with AUTO off.

An active `[dragonbreath]` Klippy configuration declares slicer/Klipper ownership,
so the UI hides AUTO. Disable that configuration and restart Klipper to make AUTO
available. See
[`USING_THE_HEATER.md`](USING_THE_HEATER.md) for setup recipes and OrcaSlicer's
important command-ordering behavior.

Read-only Home Assistant telemetry does not create a second owner: the device does
not subscribe to HA command topics in monitor mode. One selected control source
still owns heater intent.

## Home Assistant entities and values

DragonBreath publishes one retained state document on `PREFIX/state` (the default prefix is `dragonbreath`). The entities of MQTT discovery read it with templates. The modes and the action use the vocabulary of the Home Assistant climate entity and of API v3 (`api/openapi.yaml`, roadmap I1).

| Field of `PREFIX/state` | Before I1 | From I1 |
|---|---|---|
| `mode` | `off`, or `heat` for each other mode | `off`, `auto` (AUTO is armed), `heat` (Manual), `dry` (a drying run) or `fan_only` |
| `action` | not sent | `off`, `idle`, `heating`, `drying` or `fan` |
| `chamber`, `ptc`, `target`, `fan` | no change | no change |
| `current` | not sent | The temperature that the controller regulates on (`heater.regulation` of API v3): the printer value in AUTO with a printer that sends it, else `chamber`. The current temperature of the climate entity. |

The action comes from `status.action` of API v3, with this mapping:

| v3 `status.action` | Home Assistant action |
|---|---|
| `off`, `fault` | `off` |
| `idle`, `waiting`, `holding` | `idle` |
| `heating` | `heating` |
| `drying` | `drying` |
| `cooling_down`, `filtering` | `fan` |

The entities:

- Full control (Home Assistant is the control source): the climate entity has the modes `off`, `auto`, `heat`, `dry` and `fan_only`, and its action comes from `action`. It accepts the commands `off`, `heat`, `auto` and `fan_only` on `PREFIX/mode/set`. `fan_only` runs the blower with no heat. The cool-down after heat continues. `heat` starts Manual heat at the remembered target. `auto` arms AUTO with its remembered values. With Home Assistant as the control source, AUTO gets no printer input, so it does not heat. The web page tells this reason. The heater refuses `dry`, because a drying run needs a target and hours: start it on the web page. Each other payload turns the heater off, as before.
- Read-only (Home Assistant next to a printer source): the sensors "DragonBreath Mode" and "DragonBreath Target", and the new sensor "DragonBreath Action". The sensor "DragonBreath Mode" now shows `auto` and `dry` too.

If an automation or a template compares the mode with `heat`, change it. Example: an automation for "the heater heats" used `mode == "heat"`. Use `action == "heating"` (or the `hvac_action` attribute of the climate entity) for "the heater heats to its target". While the controller keeps the element off at the target (`holding`), the action is `idle`. Thus, for "a heat mode has a target", use `action` in `heating` and `idle`, or `mode != "off"` for "a mode is on".

## Safety note

Whatever the source, `pb_policy` remains the **sole** authority over mode/target and
enforces every heater cutoff (element/chamber over-temp, comms-loss watchdog, fan-
follows-heater). The control source only *requests* a setpoint; it can never defeat
the safety limits.
