"""Tests of tools/diag.py against a mock API v3 device that serves the fixtures.

Run: python3 -m unittest tests/test_diag.py
"""
import contextlib
import importlib.util
import io
import json
import os
import pathlib
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("dragonbreath_diag", ROOT / "tools" / "diag.py")
diag = importlib.util.module_from_spec(SPEC)
assert SPEC.loader
SPEC.loader.exec_module(diag)
FIXTURES = ROOT / "api" / "fixtures"


class Device:
    def __init__(self, states):
        self.states = list(states)       # the fixture names of the next GET /api/v3/state answers
        self.paths = []
        self.auth = []


def make_handler(dev):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            dev.paths.append(self.path)
            dev.auth.append(self.headers.get("X-DragonBreath-Auth"))
            if self.path == "/api/v3/info":
                body = (FIXTURES / "info" / "station.json").read_bytes()
            elif self.path == "/api/v3/state" and dev.states:
                name = dev.states.pop(0) if len(dev.states) > 1 else dev.states[0]
                body = (FIXTURES / "state" / f"{name}.json").read_bytes()
            else:
                body = json.dumps({"error": "not_found"}).encode()
                self.send_response(404)
                self.end_headers()
                self.wfile.write(body)
                return
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
    return H


class DiagTest(unittest.TestCase):
    def run_diag(self, states, samples, *args):
        dev = Device(states)
        srv = ThreadingHTTPServer(("127.0.0.1", 0), make_handler(dev))
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        calls = {"n": 0}

        def sleep(_):
            calls["n"] += 1
            if calls["n"] >= samples:
                raise KeyboardInterrupt

        out = io.StringIO()
        cwd = os.getcwd()
        with tempfile.TemporaryDirectory() as tmp:
            os.chdir(tmp)
            try:
                with mock.patch.object(diag.time, "sleep", sleep), contextlib.redirect_stdout(out):
                    diag.main([f"127.0.0.1:{srv.server_address[1]}", *args])
                with open(diag.CSV) as f:
                    csv = f.read().splitlines()
            finally:
                os.chdir(cwd)
                srv.shutdown()
                srv.server_close()
        return dev, out.getvalue(), csv

    def test_reads_only_v3(self):
        dev, out, csv = self.run_diag(["auto_heating"], 2, "tok")
        self.assertEqual(set(dev.paths), {"/api/v3/info", "/api/v3/state"})
        self.assertEqual(set(dev.auth), {"tok"})
        self.assertIn("rref_kohm=82", out)
        self.assertEqual(csv[0], "t_s,chamber_c,ptc_c,ptc_status,out,mode,fault,reason,peak_c")
        fields = csv[1].split(",")
        self.assertEqual(fields[1:], ["41.5", "92.4", "ok", "1", "auto", "0", "", "92.4"])

    def test_fault_code_and_a_sensor_with_no_value(self):
        _, out, csv = self.run_diag(["off", "fault", "setup_ap"], 3)
        self.assertIn("*** FAULT ptc_overtemp ***", out)
        self.assertEqual(csv[2].split(",")[5:8], ["off", "1", "ptc_overtemp"])
        self.assertEqual(csv[3].split(",")[1:4], ["", "25.0", "ok"])    # chamber: null, status open
        self.assertIn(" -- ", out)

    def test_capture_loader_reads_the_csv(self):
        import sys
        sys.path.insert(0, str(ROOT / "tools"))
        import dbcapture_common as common
        _, _, csv = self.run_diag(["off", "fault"], 2)
        with tempfile.TemporaryDirectory() as tmp:
            p = os.path.join(tmp, "diag.csv")
            with open(p, "w") as f:
                f.write("\n".join(csv) + "\n")
            cap = common.load_capture(p)
        self.assertEqual(cap.kind, "diag")
        self.assertEqual([r["reason"] for r in cap.rows], [None, "ptc_overtemp"])


if __name__ == "__main__":
    unittest.main()
