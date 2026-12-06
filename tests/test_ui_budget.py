"""Tests of tests/check_ui_budget.sh: the gzip file of the UI must be at most 96 KiB (roadmap B7, D39)."""

import os
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECK = ROOT / "tests" / "check_ui_budget.sh"


def run_check(size):
    with tempfile.TemporaryDirectory() as tmp:
        page = pathlib.Path(tmp) / "index.html.gz"
        page.write_bytes(os.urandom(size))
        return subprocess.run(["sh", str(CHECK), str(page)], capture_output=True, text=True, check=False)


class UiBudgetTest(unittest.TestCase):
    def test_a_file_of_100_kib_fails(self):
        r = run_check(100 * 1024)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("102400 bytes", r.stderr)
        self.assertIn("98304", r.stderr)

    def test_a_file_of_70_kib_passes(self):
        r = run_check(70 * 1024)
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_a_file_at_the_limit_passes_and_prints_the_size(self):
        r = run_check(96 * 1024)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("98304 bytes", r.stdout)

    def test_a_missing_file_fails(self):
        r = subprocess.run(["sh", str(CHECK), "/nonexistent/index.html.gz"], capture_output=True, text=True, check=False)
        self.assertNotEqual(r.returncode, 0)


if __name__ == "__main__":
    unittest.main()
