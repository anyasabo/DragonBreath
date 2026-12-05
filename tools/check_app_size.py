#!/usr/bin/env python3
"""Fail if the app image uses more than 90 % of the smallest app partition (roadmap B7).

ESP-IDF fails a build only if the image does not fit. This check keeps a margin for the
next OTA image. tools/build-firmware.sh runs it after each build.

Run: python3 tools/check_app_size.py BUILD_DIR [--max-percent 90]

It reads BUILD_DIR/dragonbreath.bin and BUILD_DIR/partition_table/partition-table.bin.
The format of the table: ESP-IDF components/partition_table/gen_esp32part.py. Each entry has
32 bytes: the magic 0x50AA, the type, the subtype, the offset, the size, a label of
16 bytes and the flags. The type 0 is app. Other magic values end the table (0xEBEB is the MD5 entry).
"""

import argparse
import pathlib
import struct
import sys

ENTRY = struct.Struct("<HBBII16sI")
MAGIC = 0x50AA
APP_TYPE = 0


def app_partitions(table: bytes) -> list[tuple[str, int]]:
    parts = []
    for off in range(0, len(table) - ENTRY.size + 1, ENTRY.size):
        magic, ptype, _subtype, _offset, size, label, _flags = ENTRY.unpack_from(table, off)
        if magic != MAGIC:
            break
        if ptype == APP_TYPE:
            parts.append((label.rstrip(b"\0").decode(errors="replace"), size))
    return parts


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("build_dir", type=pathlib.Path)
    parser.add_argument("--max-percent", type=float, default=90.0)
    args = parser.parse_args()
    image = args.build_dir / "dragonbreath.bin"
    parts = app_partitions((args.build_dir / "partition_table" / "partition-table.bin").read_bytes())
    if not parts:
        print(f"check_app_size: {args.build_dir}: the partition table has no app partition", file=sys.stderr)
        return 1
    label, size = min(parts, key=lambda p: p[1])
    used = image.stat().st_size
    percent = 100.0 * used / size
    line = f"{image}: {used} bytes, {percent:.1f} % of the app partition {label} ({size} bytes)"
    if percent > args.max_percent:
        print(f"check_app_size: {line}, more than {args.max_percent:g} %", file=sys.stderr)
        return 1
    print(f"check_app_size: {line}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
