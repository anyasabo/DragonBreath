"""End-to-end tests of tools/smoke.py against a mock API v3 device.

Run: python3 -m unittest tests/test_smoke.py

The mock follows components/pb_httpd and pb_policy: auth (token or any non-empty
header), request ids, expected revisions, a 500 ms control tick that a command wakes,
the device deadline of a heat run (run.remaining_s counts down), the persisted fault
over a reboot (with ~2 s offline), panic-off and the clear_fault errors. The state
documents start from the fixture api/fixtures/state/off.json, so they have the shape
of the contract.

API v3 has no lease and no heartbeat (D21). The tool must send no v2 request.
"""
import contextlib
import copy
import importlib.util
import io
import json
import math
import os
import pathlib
import signal
import threading
import time
import unittest
import urllib.parse
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("dragonbreath_smoke", ROOT / "tools" / "smoke.py")
smoke = importlib.util.module_from_spec(SPEC)
assert SPEC.loader
SPEC.loader.exec_module(smoke)

TOKEN = "tok"
TICK_S = 0.5
STATE_FIXTURE = json.loads((ROOT / "api" / "fixtures" / "state" / "off.json").read_text())


class MockDevice:
    """Simulated firmware state. tick() is the control loop."""

    def __init__(self):
        self.lock = threading.Lock()
        self.wake = threading.Event()
        self.token = TOKEN
        self.boot_id = uuid.uuid4().hex
        self.rev = 1
        self.mode, self.target, self.output = "off", 0.0, False
        self.chamber, self.chamber_status = 25.0, "ok"
        self.fault, self.code, self.persisted = False, "none", False
        self.inhibited, self.persist_fail = False, False
        self.run_end = None            # time.monotonic() at the device deadline of a heat run
        self.deadline_bug = None       # None, "null" (no remaining_s) or "frozen" (no countdown)
        self.comms_s = 300
        self.metrics = True
        self.down_until = 0.0
        self.relay_stuck = False       # a relay that stays on after OFF
        self.cut_next = set()          # apply these commands, then cut the response
        self.garbage_state = 0         # this many GET /state answers are a 200 with an HTML body
        self.owner = None
        self.panic_after = None        # seconds after relay on, then a button panic-off
        self.on_since = 0.0
        self.commands = []
        self.paths = []                # (method, path) of each request
        self.bodies = []               # the JSON body of each v3 command

    def remaining_s(self):
        """run.remaining_s of pb_api_v3_json.c: whole seconds to the deadline, at least 1."""
        if self.run_end is None or self.deadline_bug == "null":
            return None
        if self.deadline_bug == "frozen":
            return 3600
        return max(1, math.ceil(self.run_end - time.monotonic()))

    def snapshot(self):
        st = copy.deepcopy(STATE_FIXTURE)
        heating = self.mode == "heat" and not self.fault
        st.update(boot_id=self.boot_id, firmware="9.9.9-mock", revision=self.rev, mode=self.mode)
        # pb_api_v3_json.c sends a temperature with one decimal.
        st["target"].update(requested_c=round(self.target, 1), effective_c=round(self.target, 1),
                            maximum_c=70.0)
        remaining = self.remaining_s() if self.mode == "heat" else None
        st["run"] = ({"remaining_s": remaining, "next_mode": "off"} if remaining is not None
                     else {"remaining_s": None, "next_mode": None})
        st["heater"].update(demand=heating, output=self.output, duty=1.0 if self.output else 0.0)
        st["sensors"]["chamber"] = {"temperature_c": self.chamber if self.chamber_status == "ok" else None,
                                    "status": self.chamber_status}
        st["sensors"]["ptc"] = {"temperature_c": 30.0, "status": "ok"}
        st["safety"].update(fault_latched=self.fault, inhibited=self.inhibited, code=self.code)
        st["boot"].update(uptime_s=12, reset_reason="poweron")
        return st

    def _off(self):
        self.mode, self.target, self.run_end = "off", 0.0, None
        self.rev += 1
        self.wake.set()

    def latch(self, code, persist):
        self.fault, self.code, self.persisted = True, code, persist
        self._off()

    def tick(self):
        with self.lock:
            now = time.monotonic()
            if self.mode == "heat" and self.run_end is not None and now >= self.run_end:
                self._off()                              # the device deadline of the run
            if self.panic_after is not None and self.output and now - self.on_since >= self.panic_after:
                self.panic_after = None
                self.latch("panic_off", persist=False)
            demand = self.mode == "heat" and not self.fault and self.chamber < self.target - 1
            if demand and not self.output:
                self.on_since = now
            self.output = demand or (self.output and self.relay_stuck)

    def reboot(self):
        with self.lock:
            self.down_until = time.monotonic() + 2.0
            self.boot_id = uuid.uuid4().hex
            self.mode, self.target, self.output, self.run_end = "off", 0.0, False, None
            self.inhibited = False
            if not (self.fault and self.persisted):
                self.fault, self.code = False, "none"
            self.rev = 1

    def metrics_text(self):
        return "\n".join([
            "# HELP dragonbreath_build_info Firmware version.",
            "# TYPE dragonbreath_build_info gauge",
            'dragonbreath_build_info{version="9.9.9-mock",idf_version="v5.3"} 1',
            "dragonbreath_uptime_seconds 12.5",
            "dragonbreath_heap_free_bytes 90000",
            "dragonbreath_wifi_rssi_dbm -60",
            f'dragonbreath_temperature_celsius{{sensor="chamber"}} {self.chamber}',
            'dragonbreath_sensor_status{sensor="chamber",status="ok"} 1',
            f"dragonbreath_heater_relay_on {int(self.output)}",
            f"dragonbreath_fault_latched {int(self.fault or self.inhibited)}",
            f'dragonbreath_mode{{mode="off"}} {int(self.mode == "off")}',
            "",
        ])

    def auth_ok(self, header):
        return bool(header) and (self.token is None or header == self.token)

    # ---- request handlers: return (status, JSON object) ----------------------

    def command(self, body):
        """POST /api/v3/command."""
        self.bodies.append(body)
        rid, actor, cmd = body.get("request_id"), body.get("actor") or {}, body.get("command") or {}
        if (not rid or "api_version" in body or actor.get("kind") not in ("web", "klipper")
                or not actor.get("id") or "name" not in cmd):
            return 400, {"error": "invalid_command"}
        name, rev = cmd["name"], body.get("expected_revision")
        self.commands.append(name)
        if name == "off":
            self._off()
        elif not isinstance(rev, int):
            return 400, {"error": "invalid_command"}
        elif rev != self.rev:
            return 409, {"error": "revision_conflict", "request_id": rid, "state": self.snapshot()}
        elif name == "heat":
            hours = cmd.get("hours")
            if (not isinstance(cmd.get("target_c"), (int, float)) or cmd["target_c"] < 30
                    or not isinstance(hours, int) or not 1 <= hours <= 24):
                return 400, {"error": "invalid_command"}
            if self.inhibited:
                return 409, {"error": "inhibited"}
            if self.fault:
                return 409, {"error": "fault_latched"}
            self.mode, self.target = "heat", float(cmd["target_c"])
            self.run_end = time.monotonic() + hours * 3600
            self.owner = actor["id"]
            self.rev += 1
            self.wake.set()
        elif name == "clear_fault":
            if self.inhibited:
                return 409, {"error": "inhibited"}
            if self.persist_fail:
                return 500, {"error": "persist_failed"}
            self.fault, self.code, self.persisted = False, "none", False
            self._off()
        else:
            return 400, {"error": "invalid_command"}
        return 200, {"request_id": rid, "state": self.snapshot()}

    def settings(self):
        return {"api_version": 3,
                "max_target_c": {"value": 70.0, "min": 30.0, "max": 70.0, "default": 70.0},
                "comms_timeout_s": {"value": self.comms_s, "min": 10, "max": 300, "default": 300}}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, status, obj, ctype="application/json", cut=False):
        raw = obj.encode() if isinstance(obj, str) else json.dumps(obj).encode()
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw[:10] if cut else raw)
        if cut:
            self.close_connection = True

    def offline(self):
        if time.monotonic() < self.server.dev.down_until:
            self.close_connection = True   # no response: the client sees a dropped connection
            return True
        return False

    def do_GET(self):
        dev = self.server.dev
        if self.offline():
            return
        with dev.lock:
            dev.paths.append(("GET", self.path))
            if self.path == "/api/v3/state":
                if dev.garbage_state > 0:
                    dev.garbage_state -= 1
                    return self.send(200, "<html>busy</html>", "text/html")
                return self.send(200, dev.snapshot())
            if self.path == "/api/v1/system/console":
                if not dev.auth_ok(self.headers.get("X-DragonBreath-Auth")):
                    return self.send(403, {"ok": False, "error": "authorization required"})
                return self.send(200, "I (123) boot: mock\n", "text/plain")
            if self.path == "/api/v3/settings":
                return self.send(200, dev.settings())
            if self.path == "/metrics" and dev.metrics:
                return self.send(200, dev.metrics_text(), "text/plain; version=0.0.4")
        self.send(404, {"error": "not_found"})

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n else b""

    def do_POST(self):
        dev = self.server.dev
        raw = self.body()
        if self.offline():
            return
        url = urllib.parse.urlsplit(self.path)
        if not dev.auth_ok(self.headers.get("X-DragonBreath-Auth")):
            return self.send(403, {"error": "auth_failed"})
        reboot = cut = False
        with dev.lock:
            dev.paths.append(("POST", url.path))
            if url.path == "/api/v3/command":
                status, out = dev.command(json.loads(raw or b"{}"))
            elif url.path == "/api/v3/device/restart":
                if dev.mode != "off" or dev.output:
                    status, out = 409, {"error": "heater_active"}
                else:
                    status, out, reboot = 202, {"action": "restart"}, True
            else:
                status, out = 404, {"error": "not_found"}
            if url.path.endswith("/command") and dev.commands and dev.commands[-1] in dev.cut_next:
                dev.cut_next.discard(dev.commands[-1])
                cut = True
        self.send(status, out, cut=cut)
        if reboot:
            threading.Timer(0.3, dev.reboot).start()


class SmokeTest(unittest.TestCase):
    def setUp(self):
        self.dev = MockDevice()
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.dev = self.dev
        self.stop = threading.Event()
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        threading.Thread(target=self._ticker, daemon=True).start()
        self.prompts = []

    def tearDown(self):
        self.stop.set()
        self.dev.wake.set()
        self.server.shutdown()
        self.server.server_close()

    def _ticker(self):
        while not self.stop.is_set():
            self.dev.wake.wait(TICK_S)
            self.dev.wake.clear()
            self.dev.tick()

    def run_tool(self, *args, answers=("y",), token=TOKEN):
        answers = list(answers)

        def ask(prompt):
            self.prompts.append(prompt)
            answer = answers.pop(0) if len(answers) > 1 else answers[0]
            return answer(prompt) if callable(answer) else answer

        host = f"127.0.0.1:{self.server.server_address[1]}"
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = smoke.main([host, "--token", token, *args], ask=ask)
        return code, out.getvalue()

    def assert_safe_end(self):
        time.sleep(0.1)
        self.assertEqual(self.dev.mode, "off")
        self.assertFalse(self.dev.output)

    def old_paths(self):
        """The requests to API v2 or to the old /settings route."""
        return {p for _, p in self.dev.paths if p.startswith("/api/v2/") or p.split("?")[0] == "/settings"}

    def test_full_run_passes(self):
        def answer(prompt):   # the "operator" holds a button in step 5
            if "Step 5" in prompt:
                self.dev.panic_after = 0.3
            return "r" if "Step 4" in prompt else "y"
        code, out = self.run_tool(answers=(answer,))
        self.assertEqual(code, 0, out)
        for n in (1, 2, 3, 5):
            self.assertRegex(out, rf"PASS\s+{n} ")
        # No step latches a fault that persists, so step 4 has nothing to test.
        self.assertRegex(out, r"SKIP\s+4 persistence: no fault is latched")
        self.assertIn("no fault latched", out)
        self.assertNotIn("mains", out)
        self.assertFalse(self.dev.fault)
        self.assert_safe_end()

    def test_no_step_uses_api_v2_or_settings(self):
        def answer(prompt):
            if "Step 5" in prompt:
                self.dev.panic_after = 0.3
            return "y"
        code, out = self.run_tool("--steps", "1,2,3,5", answers=(answer,))
        self.assertEqual(code, 0, out)
        self.assertEqual(self.old_paths(), set())
        self.assertIn(("GET", "/api/v1/system/console"), self.dev.paths)
        self.assertNotIn("PATCH", {m for m, _ in self.dev.paths})
        heat = [b for b in self.dev.bodies if b["command"]["name"] == "heat"]
        self.assertEqual(len(heat), 3)
        for b in heat:
            self.assertEqual(b["command"], {"name": "heat", "target_c": 40.0, "hours": 1})
            self.assertEqual(b["actor"], {"kind": "web", "id": "smoke-test"})
            self.assertIsInstance(b["expected_revision"], int)

    def test_step1_prints_the_health_from_v3_and_metrics(self):
        code, out = self.run_tool("--steps", "1")
        self.assertEqual(code, 0, out)
        self.assertIn("uptime 12 s  heap 90000 B  RSSI -60 dBm", out)
        self.assertIn("reset reason poweron", out)
        self.assertIn("comms_timeout_s 300", out)

    def test_step5_off_without_panic_fails(self):
        def answer(prompt):   # the mode goes off, but not from a button
            if "Step 5" in prompt:
                threading.Timer(1.5, lambda: self.dev.latch("ptc_overtemp", persist=True)).start()
            return "y"
        code, out = self.run_tool("--steps", "5", answers=(answer,))
        self.assertEqual(code, 1)
        self.assertIn("not panic_off", out)
        self.assertTrue(self.dev.fault)

    def test_metrics_absent_is_a_note(self):
        self.dev.metrics = False
        code, out = self.run_tool("--steps", "1")
        self.assertEqual(code, 0, out)
        self.assertIn("/metrics not present (404)", out)

    def test_metrics_missing_family_fails(self):
        self.dev.metrics_text = lambda: "dragonbreath_uptime_seconds 1\n"
        code, out = self.run_tool("--steps", "1")
        self.assertEqual(code, 1)
        self.assertIn("/metrics misses dragonbreath_build_info", out)

    def test_parse_metrics(self):
        m = smoke.parse_metrics('# TYPE a gauge\na{x="1",y="b c"} 2\nb_total 3.5 1700000000\n')
        self.assertEqual(m["a"], [({"x": "1", "y": "b c"}, 2.0)])
        self.assertEqual(m["b_total"], [({}, 3.5)])

    def test_wrong_token_is_not_an_emergency(self):
        code, out = self.run_tool(token="wrong")
        self.assertEqual(code, 1)
        self.assertIn("wrong --token", out)
        self.assertIn("Run again with the correct --token.", out)
        self.assertNotIn("mains", out)
        self.assertEqual(self.dev.commands, [])

    def test_no_device_token_accepts_any_header(self):
        self.dev.token = None
        code, out = self.run_tool("--steps", "1", token="anything")
        self.assertEqual(code, 0, out)
        self.assertIn("token ok", out)

    def test_sensor_fault_fails_step1_and_stops(self):
        self.dev.chamber_status = "open"
        code, out = self.run_tool()
        self.assertEqual(code, 1)
        self.assertIn("sensor not ok: chamber", out)
        self.assertEqual(self.dev.commands, [])

    def test_latched_fault_needs_allow_fault(self):
        self.dev.latch("chamber_overtemp", persist=True)
        code, out = self.run_tool("--steps", "1")
        self.assertEqual(code, 1)
        self.assertIn("--allow-fault", out)
        code, out = self.run_tool("--steps", "1", "--allow-fault")
        self.assertEqual(code, 0, out)
        self.assertIn("a fault stays latched: chamber_overtemp", out)

    def test_decline_skips_without_heat(self):
        code, out = self.run_tool("--steps", "2,3,5", answers=("n",))
        self.assertEqual(code, 0, out)
        self.assertEqual(out.count("[SKIP]"), 3)
        self.assertEqual(self.dev.commands, [])
        self.assert_safe_end()

    def test_ctrl_c_at_a_prompt_stops_the_run(self):
        code, out = self.run_tool("--steps", "2,3", answers=(mock.Mock(side_effect=KeyboardInterrupt),))
        self.assertEqual(code, 1)
        self.assertEqual(len(self.prompts), 1)
        self.assertNotIn("Step 3", out)
        self.assertEqual(self.dev.commands, [])

    def test_other_controller_is_not_touched(self):
        self.dev.mode = "auto"
        code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertIn("Stop the other controller first.", out)
        self.assertEqual(self.dev.commands, [])
        self.assertEqual(self.dev.mode, "auto")

    def test_revision_race_gives_no_heat_and_no_off(self):
        def arm_auto(prompt):   # a button arms AUTO between precheck and power_on
            with self.dev.lock:
                self.dev.mode = "auto"
                self.dev.rev += 1
            return "y"
        code, out = self.run_tool("--steps", "2", answers=(arm_auto,))
        self.assertEqual(code, 1)
        self.assertIn("the device state changed", out)
        self.assertEqual(self.dev.commands, ["heat"])
        self.assertEqual(self.dev.mode, "auto")

    def test_refuses_hot_chamber(self):
        self.dev.chamber = 39.0
        code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertIn("above target-2", out)
        self.assertEqual(self.dev.commands, [])

    def test_a_target_with_two_decimals_is_still_our_run(self):
        """The device sends the target with one decimal. An exit path must still send OFF."""
        with mock.patch.object(smoke.Smoke, "wait_relay_on", side_effect=smoke.Fail("test")):
            code, out = self.run_tool("--steps", "2", "--target", "40.25")
        self.assertEqual(code, 1)
        self.assertNotIn("Another controller", out)
        self.assertEqual(self.dev.commands, ["heat", "off"])
        self.assert_safe_end()

    def test_target_above_50_is_refused(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            smoke.parse_args(["host", "--target", "55"])

    def test_network_error_mid_off_recovers(self):
        self.dev.cut_next = {"off"}
        code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 0, out)
        self.assertGreaterEqual(self.dev.commands.count("off"), 2)
        self.assertNotIn("mains", out)
        self.assert_safe_end()

    def test_relay_stuck_on_after_off_warns(self):
        self.dev.relay_stuck = True
        code, out = self.run_tool("--steps", "2", "--off-verify", "1")
        self.assertEqual(code, 1)
        self.assertIn("Switch the heater off at the mains NOW", out)
        self.assertRegex(out, r"FAIL\s+OFF check")
        self.assertIn("== Final device state ==\n  mode off  relay on=True", out)

    def test_step3_checks_the_device_deadline(self):
        code, out = self.run_tool("--steps", "3")
        self.assertEqual(code, 0, out)
        self.assertRegex(out, r"PASS\s+3 device deadline: deadline in 35\d\d s, counts down")
        self.assertEqual(self.dev.commands, ["heat", "off"])
        self.assertFalse(self.dev.fault)
        self.assert_safe_end()

    def test_step3_without_a_deadline_fails_and_ends_off(self):
        self.dev.deadline_bug = "null"
        code, out = self.run_tool("--steps", "3")
        self.assertEqual(code, 1)
        self.assertIn("the heat run has no device deadline", out)
        self.assertIn("does not stop if its controller stops", out)
        self.assertEqual(self.dev.commands, ["heat", "off"])
        self.assert_safe_end()

    def test_step3_deadline_that_does_not_count_down_fails(self):
        self.dev.deadline_bug = "frozen"
        code, out = self.run_tool("--steps", "3")
        self.assertEqual(code, 1)
        self.assertIn("it does not count down", out)
        self.assert_safe_end()

    def test_step4_needs_a_latched_fault(self):
        code, out = self.run_tool("--steps", "4")
        self.assertEqual(code, 0, out)
        self.assertIn("step 4 needs one", out)
        self.assertNotIn("step 3", out)

    def test_lost_persistence_fails(self):
        self.dev.latch("emergency", persist=False)
        code, out = self.run_tool("--steps", "4", answers=("r",))
        self.assertEqual(code, 1)
        self.assertIn("NOT latched after the reboot", out)

    def test_foreign_fault_is_cleared_only_on_request(self):
        self.dev.latch("chamber_overtemp", persist=True)
        code, out = self.run_tool("--steps", "4", answers=("r", "n"))
        self.assertEqual(code, 0, out)
        self.assertIn("did not cause the fault", self.prompts[-1])
        self.assertIn("left latched", out)
        self.assertTrue(self.dev.fault)

    def test_clear_persist_failed_is_explained(self):
        self.dev.latch("chamber_overtemp", persist=True)
        self.dev.persist_fail = True
        code, out = self.run_tool("--steps", "4", answers=("r", "y"))
        self.assertEqual(code, 1)
        self.assertIn("could not save to NVS", out)

    def test_sigterm_and_sighup_while_heating_send_off(self):
        for sig in (signal.SIGTERM, signal.SIGHUP):
            with self.subTest(sig=sig.name):
                before = signal.getsignal(sig)

                def kill(sig=sig):
                    os.kill(os.getpid(), sig)
                    time.sleep(2)
                with mock.patch.object(smoke.Smoke, "wait_relay_on", side_effect=kill):
                    code, out = self.run_tool("--steps", "2")
                self.assertEqual(code, 1)
                self.assertIn("interrupted", out)
                self.assertEqual(self.dev.commands[-1], "off")
                self.assertEqual(signal.getsignal(sig), before)
                self.assert_safe_end()

    # ---- interrupts and broken answers on the paths that must end with OFF ----

    def patch_command(self, on_power_on):
        """Run on_power_on(original, client, args, kwargs) in place of the heat request."""
        original = smoke.Client.command

        def command(client, name, *args, **kwargs):
            if name == "heat":
                return on_power_on(original, client, (name, *args), kwargs)
            return original(client, name, *args, **kwargs)
        return mock.patch.object(smoke.Client, "command", autospec=True, side_effect=command)

    def interrupt_first_cleanup_off(self):
        original, calls = smoke.Smoke.off_and_verify, []

        def off_and_verify(s, window):
            calls.append(window)
            if len(calls) == 1:
                raise KeyboardInterrupt
            return original(s, window)
        return mock.patch.object(smoke.Smoke, "off_and_verify", autospec=True, side_effect=off_and_verify)

    def test_ctrl_c_after_power_on_is_sent_sends_off(self):
        def sent_then_interrupt(original, client, args, kwargs):
            original(client, *args, **kwargs)
            raise KeyboardInterrupt
        with self.patch_command(sent_then_interrupt):
            code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertEqual(self.dev.commands, ["heat", "off"])
        self.assertNotIn("mains", out)
        self.assert_safe_end()

    def test_no_answer_to_power_on_sends_off(self):
        self.dev.cut_next = {"heat"}
        code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertIn("no answer to heat", out)
        self.assertEqual(self.dev.commands, ["heat", "off"])
        self.assert_safe_end()

    def test_unknown_power_on_does_not_stop_another_controller(self):
        def other_takes_over(original, client, args, kwargs):
            with self.dev.lock:   # Klipper takes the heater; our request is lost
                self.dev.command({"request_id": "k1", "expected_revision": self.dev.rev,
                                  "actor": {"kind": "klipper", "id": "u1-klippy"},
                                  "command": {"name": "heat", "target_c": 45, "hours": 2}})
            raise smoke.NetError("timed out")
        with self.patch_command(other_takes_over):
            code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertIn("Another controller has the heater", out)
        self.assertNotIn("off", self.dev.commands)
        self.assertEqual((self.dev.mode, self.dev.target, self.dev.owner), ("heat", 45.0, "u1-klippy"))

    def test_ctrl_c_during_cleanup_off_still_ends_off(self):
        with mock.patch.object(smoke.Smoke, "wait_relay_on", side_effect=smoke.Fail("test")), \
                self.interrupt_first_cleanup_off():
            code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertIn("interrupted", out)
        self.assertNotIn("mains", out)
        self.assert_safe_end()

    def test_interrupt_in_step3_sends_off(self):
        with mock.patch.object(smoke.Smoke, "wait_relay_on", side_effect=KeyboardInterrupt):
            code, out = self.run_tool("--steps", "3")
        self.assertEqual(code, 1)
        self.assertEqual(self.dev.commands, ["heat", "off"])
        self.assert_safe_end()

    def test_malformed_state_answers_are_retried(self):
        def garbage_then_fail():
            self.dev.garbage_state = 4
            raise smoke.Fail("test")
        with mock.patch.object(smoke.Smoke, "wait_relay_on", side_effect=garbage_then_fail):
            code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertNotIn("mains", out)
        self.assertIn("RESULT: FAIL", out)
        self.assert_safe_end()

    def test_malformed_state_forever_warns_and_prints_summary(self):
        def garbage_forever():
            self.dev.garbage_state = 10**6
            raise smoke.Fail("test")
        with mock.patch.object(smoke.Smoke, "wait_relay_on", side_effect=garbage_forever):
            code, out = self.run_tool("--steps", "2", "--off-verify", "1")
        self.assertEqual(code, 1)
        self.assertIn("Switch the heater off at the mains NOW", out)
        self.assertIn("could not read the state", out)
        self.assertIn("== Summary ==", out)

    def test_reboot_while_heating_ends_off(self):
        original = smoke.Smoke.wait_relay_on

        def on_then_reboot(s):
            original(s)
            self.dev.reboot()
        with mock.patch.object(smoke.Smoke, "wait_relay_on", autospec=True, side_effect=on_then_reboot):
            code, out = self.run_tool("--steps", "2")
        self.assertEqual(code, 1)
        self.assertNotIn("mains", out)
        self.assertIn("== Summary ==", out)
        self.assert_safe_end()


if __name__ == "__main__":
    unittest.main()
