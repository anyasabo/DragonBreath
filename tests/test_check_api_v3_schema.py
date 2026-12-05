"""Tests of open_objects() in tests/check_api_v3_schema.py: each object schema of /api/v3 must be closed.

The check is a uv script with dependencies. This test runs it with `uv run --with`, so that
open_objects() runs with the real imports.
"""

import json
import pathlib
import shutil
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

PROGRAM = """
import json, sys
sys.path.insert(0, "tests")
from check_api_v3_schema import open_objects
print(json.dumps(list(open_objects(json.loads(sys.argv[1]), "x"))))
"""


def open_paths(schema):
    uv = shutil.which("uv")
    if uv is None:
        raise unittest.SkipTest("uv is not installed")
    r = subprocess.run(
        [uv, "run", "--quiet", "--no-project", "--with", "jsonschema==4.26.0", "--with", "pyyaml==6.0.4",
         "python", "-c", PROGRAM, json.dumps(schema)],
        cwd=ROOT, capture_output=True, text=True, check=True)
    return json.loads(r.stdout)


class OpenObjectsTest(unittest.TestCase):
    def test_a_branch_is_not_an_object(self):
        schema = {"type": "object", "additionalProperties": False,
                  "if": {"properties": {"a": {"type": "object"}}}, "then": {"required": ["b"]}}
        self.assertEqual(open_paths(schema), [])

    def test_an_open_object_inside_a_branch_fails(self):
        schema = {"type": "object", "additionalProperties": False,
                  "then": {"properties": {"b": {"type": "object"}}},
                  "else": {"properties": {"c": {"type": "object", "additionalProperties": False}}}}
        self.assertEqual(open_paths(schema), ["x.then.properties.b"])


if __name__ == "__main__":
    unittest.main()
