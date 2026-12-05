"""Tests of tools/check_app_size.py: the app image must use at most 90 % of the smallest app partition (roadmap B7)."""

import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECK = ROOT / "tools" / "check_app_size.py"


def entry(ptype, subtype, offset, size, label):
    return struct.pack("<HBBII16sI", 0x50AA, ptype, subtype, offset, size, label.encode(), 0)


def table(*entries):
    data = b"".join(entries) + b"\xff" * 32
    return data + b"\xff" * (0xC00 - len(data))


def run_check(image_size, *extra):
    with tempfile.TemporaryDirectory() as tmp:
        bdir = pathlib.Path(tmp)
        (bdir / "partition_table").mkdir()
        (bdir / "partition_table" / "partition-table.bin").write_bytes(
            table(
                entry(1, 2, 0x9000, 0x5000, "nvs"),
                entry(0, 0x10, 0x10000, 0x100000, "app0"),
                entry(0, 0x11, 0x110000, 0x80000, "app1"),
            )
        )
        (bdir / "dragonbreath.bin").write_bytes(b"\0" * image_size)
        return subprocess.run(
            [sys.executable, str(CHECK), str(bdir), *extra], capture_output=True, text=True, check=False
        )


class AppSizeTest(unittest.TestCase):
    def test_an_image_under_90_percent_of_the_smallest_app_partition_passes(self):
        r = run_check(0x70000)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("87.5 %", r.stdout)

    def test_an_image_over_90_percent_fails(self):
        r = run_check(0x74000)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("app1", r.stderr)
        self.assertIn("90", r.stderr)

    def test_the_limit_is_an_option(self):
        self.assertNotEqual(run_check(0x10000, "--max-percent", "10").returncode, 0)

    def test_a_table_with_no_app_partition_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdir = pathlib.Path(tmp)
            (bdir / "partition_table").mkdir()
            (bdir / "partition_table" / "partition-table.bin").write_bytes(table(entry(1, 2, 0x9000, 0x5000, "nvs")))
            (bdir / "dragonbreath.bin").write_bytes(b"\0")
            r = subprocess.run([sys.executable, str(CHECK), str(bdir)], capture_output=True, text=True, check=False)
            self.assertNotEqual(r.returncode, 0)


if __name__ == "__main__":
    unittest.main()
