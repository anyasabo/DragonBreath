# Network smoke test

`tools/smoke.py` is an attended release check over API v3. The release image has no serial console. Thus, after each OTA install in Settings > Device of the page, use this tool on the real heater. It uses only the Python 3 standard library.

API v3 has no lease and no heartbeat (`docs/ui-roadmap.md`, D21). Each heat run ends at a device deadline. Step 3 checks that deadline. The comms watchdog still stops a lease of Home Assistant or Klipper MQTT. This tool uses only HTTP, so it cannot test the watchdog. Thus step 4 has no fault of its own and skips in a full run.

```bash
python3 tools/smoke.py dragonbreath.local --token YOUR_TOKEN
python3 tools/smoke.py 192.168.1.50 --steps 1,2      # only some steps
```

If no control token is set on the device, `--token` can be any value. The default is `$DRAGONBREATH_TOKEN`, or `smoke`. Step 1 checks the token with the auth-gated, read-only `GET /api/v1/system/console`. A wrong token gives "wrong --token".

## Safety

- Stay at the heater during the test. Steps 2, 3 and 5 energize the real heater.
- The tool asks before each step that heats or changes a setting. If you do not
  type `y`, the step is SKIP.
- The heat target is 40 °C by default. The tool refuses a target above 50 °C or above the `max_target_c` setting of the device.
- A heating step refuses to start in these conditions: a fault is latched, the
  mode is not `off`, a sensor is not `ok`, or the chamber is above target − 2 °C.
- The heat command uses the revision of this check. If the state changes before the command (for example, a button arms AUTO), the device rejects it. Then the tool sends nothing more, and the other mode continues.
- Steps 2, 3 and 5 send the v3 `heat` command with `hours: 1`. If the tool stops, the device stops the run at its deadline, after 1 hour.
- After the tool sends `power_on`, the tool is "armed". While it is armed, each
  exit path sends OFF and checks that the relay is off and the mode is `off`.
  This includes a failure, an exception, Ctrl-C, SIGTERM and SIGHUP.
- Before this OFF, the tool reads the state. If another controller has the heater now, the tool does not send OFF. It tells you to watch the heater and records a FAIL. If the state does not come, the tool sends OFF. v3 does not tell who started a run. If the mode is `heat` and the requested target is the target of the tool, the tool counts the run as its own run.
- No step changes a setting.
- If the relay and the mode are not off 3 s after OFF (`--off-verify`), the tool prints
  "Switch the heater off at the mains NOW" and records a FAIL.
- Ctrl-C stops the run. The tool does not ask for the next step.
- At the end, the tool prints the device state and a summary. Each FAIL has an
  action line.

## Steps

| Step | What it does | PASS if |
|---|---|---|
| 1 read-only | Checks the token. `GET /api/v3/state`, `/api/v3/settings`, `/metrics`. Prints the firmware, the reset reason, the uptime, the heap and the RSSI (from `/metrics`), the sensors, the mode and the fault code. | Both sensors are `ok`, no fault is latched (or `--allow-fault`). If `/metrics` exists, the required families are in it and `dragonbreath_fault_latched` agrees with the state. A 404 on `/metrics` is a note. |
| 2 heat on/off | `heat` at the target for 1 hour, wait for `heater.output` true, then `off`. | The relay goes on in `--heat-timeout` (30 s). The relay is off and the mode is `off` in `--off-deadline` (1.0 s, two control ticks) after OFF. |
| 3 device deadline | `heat` at the target for 1 hour. When the relay is on, reads `run.remaining_s` and `run.next_mode`. Reads `run.remaining_s` again after 2 s, then sends `off`. | `run.remaining_s` is 3600 s minus the time since the command (2 s tolerance), and `run.next_mode` is `off`. The second value is smaller by the time between the reads (2 s tolerance). The relay is off and the mode is `off` in `--off-deadline` after OFF. |
| 4 persistence | Needs a latched fault from before the run, with `--allow-fault`. No step of the tool latches a fault that persists, so a full run skips step 4. You power-cycle the heater, or type `r` to send `POST /api/v3/device/restart`. Then `clear_fault`. | `boot_id` changes, the fault is still latched, the mode is `off`. After `clear_fault` and 1.5 s, the fault is not latched. |
| 5 panic-off | `heat` at the target for 1 hour. When the relay is on, you hold a front-panel button for 2 s. | The mode changes to `off`, the relay is off, and the fault code is `panic_off`. Only a held button latches this code. The tool then clears the RAM-only panic-off latch. |

The tool clears only a fault that this run caused: the step 5 panic-off. For each other fault, step 4 shows the code and asks before it clears the fault.

`--allow-fault` lets step 1 pass with a latched fault. Use it only to test the
persistence of an earlier fault: `--steps 1,4 --allow-fault`. The heating steps
still refuse to start while a fault is latched.

If step 1 fails, the tool does not run the other steps. If a step fails or if
you interrupt the test, the exit code is 1.

## If a step fails

1. If the tool tells you to switch off the mains, do that first.
2. Do not keep the firmware. Roll back in Settings > Device of the page: install the previous release, or use **Boot the other slot** (`POST /api/v3/device/boot-inactive`). If that returns `409 fault_latched`, wait 5 s and try again: the device is still writing the latch for older firmware. If it stays 409, the device cannot write its flash. Then install the previous release, and clear the fault there.
3. If a fault stays latched, read its code in the final device state. When you know the cause, clear the fault on the dashboard.
4. Keep the full output of the tool for the bug report.

A failure in step 1 is usually a wrong token, a network problem or a sensor
problem. Read the action line.

## Tests without hardware

`tests/test_smoke.py` runs the tool end to end against a mock API v3 server (`http.server` in a thread). The mock follows `pb_httpd` and `pb_policy`. Its state documents start from the fixture `api/fixtures/state/off.json`. It has the auth header, request IDs, expected revisions and a control tick of 500 ms. A heat run has a device deadline, and `run.remaining_s` counts down to it. Mock options give a run with no deadline and a deadline that does not count down. The mock also has the persisted fault over a reboot (the server is offline for 2 s), panic-off and the `clear_fault` errors. A test makes sure that no step sends a request to API v2 or to `/settings`. CI runs it:

```bash
python3 -m unittest tests/test_smoke.py
```
