"""Tests of tools/ui-toolchain-scan.sh: the SBOM and the audit of the UI toolchain (roadmap B10).

The fixture lock (tests/fixtures/ui-toolchain) has minimist 1.2.0, which has a critical
advisory (GHSA-xvch-5gv4-984h). The scan must report it and exit with 0: an advisory gives a
warning, not a failed job. npm audit and Grype need the network.
"""

import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools" / "ui-toolchain-scan.sh"
FIXTURE = ROOT / "tests" / "fixtures" / "ui-toolchain"


class UiToolchainScanTest(unittest.TestCase):
    def test_an_advisory_is_a_warning(self):
        if shutil.which("npm") is None:
            raise unittest.SkipTest("npm is not installed")
        with tempfile.TemporaryDirectory() as out:
            summary = pathlib.Path(out, "step-summary.md")
            env = dict(os.environ, GITHUB_STEP_SUMMARY=str(summary))
            r = subprocess.run(["sh", str(SCRIPT), str(FIXTURE), out], capture_output=True, text=True, env=env,
                               check=False)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertTrue(pathlib.Path(out, "ui-toolchain.cdx.json").is_file())
            text = summary.read_text()
            self.assertIn("## UI toolchain", text)
            self.assertIn("minimist", text)
            self.assertIn("critical", text)


if __name__ == "__main__":
    unittest.main()
