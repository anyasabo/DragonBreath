"""Tests of components/db_ui/ui_dist.cmake: the web/dist check and the header file of the
security headers (roadmap B6 and B7). The component CMakeLists.txt includes the script. The
test runs it in CMake script mode, so it needs no ESP-IDF.
"""

import json
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "components" / "db_ui" / "ui_dist.cmake"

HEADERS = {
    "Content-Security-Policy": "default-src 'none'; script-src 'sha256-a+b/c='",
    "X-Content-Type-Options": "nosniff",
    "Referrer-Policy": "no-referrer",
    "Permissions-Policy": "camera=(), microphone=(), geolocation=()",
}


def run(dist, out):
    cmake = shutil.which("cmake")
    if cmake is None:
        raise unittest.SkipTest("cmake is not installed")
    return subprocess.run([cmake, f"-DDIST={dist}", f"-DOUT={out}", "-P", str(SCRIPT)],
                          capture_output=True, text=True, check=False)


class UiDistTest(unittest.TestCase):
    def test_a_missing_dist_fails_with_the_fix(self):
        with tempfile.TemporaryDirectory() as d:
            r = run(pathlib.Path(d, "dist"), pathlib.Path(d, "h.h"))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("is missing. Run: mise run build:ui", " ".join(r.stderr.split()))

    def test_the_header_file(self):
        with tempfile.TemporaryDirectory() as d:
            dist = pathlib.Path(d, "dist")
            dist.mkdir()
            for f in ("index.html.gz", "bundle-packages.json"):
                (dist / f).write_text("x")
            (dist / "headers.json").write_text(json.dumps(dict(HEADERS, **{"Referrer-Policy": 'a"b\\c'})))
            r = run(dist, pathlib.Path(d, "h.h"))
            self.assertEqual(r.returncode, 0, r.stderr)
            h = pathlib.Path(d, "h.h").read_text()
        self.assertIn("#define DB_UI_CONTENT_SECURITY_POLICY \"default-src 'none'; script-src 'sha256-a+b/c='\"", h)
        self.assertIn('#define DB_UI_REFERRER_POLICY "a\\"b\\\\c"', h)

    def test_a_missing_header_fails(self):
        with tempfile.TemporaryDirectory() as d:
            dist = pathlib.Path(d, "dist")
            dist.mkdir()
            for f in ("index.html.gz", "bundle-packages.json"):
                (dist / f).write_text("x")
            (dist / "headers.json").write_text(json.dumps({"X-Content-Type-Options": "nosniff"}))
            r = run(dist, pathlib.Path(d, "h.h"))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("Content-Security-Policy", r.stderr)


if __name__ == "__main__":
    unittest.main()
