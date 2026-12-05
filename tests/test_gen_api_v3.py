"""Tests of tools/gen_api_v3.py: the C headers that the build generates from api/openapi.yaml.

Run: python3 -m unittest tests/test_gen_api_v3.py (needs uv, or a python3 with PyYAML).
"""

import pathlib
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
GEN = ROOT / "tools" / "gen_api_v3.py"

DOC = """\
openapi: 3.1.0
info: {title: t, version: 3.0.0}
paths:
  /api/v3/state:
    get:
      operationId: getState
      responses: {'200': {description: ok}}
  /api/v1/system/logs:
    get:
      responses: {'200': {description: ok}}
components:
  schemas:
    Mode:
      type: string
      enum: ['off', auto, heat, dry]
    State:
      type: object
      properties:
        mode: {$ref: '#/components/schemas/Mode'}
    V1Thing:
      type: object
      properties:
        x: {type: string, enum: [a]}
"""


def generate(doc):
    d = pathlib.Path(tempfile.mkdtemp())
    (d / "openapi.yaml").write_text(textwrap.dedent(doc))
    uv = shutil.which("uv")
    cmd = [uv, "run", "--quiet", "--script"] if uv else [sys.executable]
    r = subprocess.run([*cmd, str(GEN), str(d / "openapi.yaml"), str(d / "out")],
                       capture_output=True, text=True)
    return d, r


class GenTest(unittest.TestCase):
    def run_gen(self, doc):
        d, r = generate(doc)
        self.addCleanup(shutil.rmtree, d)
        return d / "out", r

    def test_route_table_from_operations(self):
        out, r = self.run_gen(DOC)
        self.assertEqual(r.returncode, 0, r.stderr)
        routes = (out / "pb_api_v3_routes.h").read_text()
        self.assertIn('{ .uri = "/api/v3/state", .method = HTTP_GET, .handler = pb_v3_get_state }', routes)
        self.assertIn("esp_err_t pb_v3_get_state(httpd_req_t *req);", routes)
        self.assertIn("#define PB_V3_ROUTE_COUNT 1", routes)
        self.assertNotIn("/api/v1", routes)

    def test_code_table_from_enum(self):
        out, r = self.run_gen(DOC)
        self.assertEqual(r.returncode, 0, r.stderr)
        codes = (out / "pb_api_v3_codes.h").read_text()
        self.assertIn("PB_V3_MODE_OFF,", codes)
        self.assertIn("PB_V3_MODE__COUNT", codes)
        self.assertIn('{"off", "auto", "heat", "dry"}', codes)
        self.assertNotIn("V1_THING", codes)   # the v1 schemas are not v3 codes

    def test_operation_without_id_fails(self):
        out, r = self.run_gen(DOC.replace("      operationId: getState\n", ""))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("GET /api/v3/state: no operationId", r.stderr)
        self.assertFalse(out.exists())

    def test_inline_enum_fails(self):
        doc = DOC.replace("        mode: {$ref: '#/components/schemas/Mode'}",
                          "        mode: {type: string, enum: [a, b]}")
        _, r = self.run_gen(doc)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("components.schemas.State.properties.mode: an inline enum", r.stderr)

    def test_two_values_with_one_c_name_fail(self):
        doc = DOC.replace("enum: ['off', auto, heat, dry]", "enum: [a-b, a_b]")
        _, r = self.run_gen(doc)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("two values give one C name", r.stderr)

    def test_value_that_is_not_a_string_fails(self):
        # YAML 1.1 reads a bare off as false. Quote it: 'off'.
        doc = DOC.replace("enum: ['off', auto, heat, dry]", "enum: [off, auto, heat, dry]")
        _, r = self.run_gen(doc)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("components.schemas.Mode: the value False is not a string", r.stderr)


if __name__ == "__main__":
    unittest.main()
