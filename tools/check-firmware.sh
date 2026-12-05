#!/bin/sh
# Static checks of a release build. `mise run check:firmware` and the ESP-IDF container step of CI
# call this script, after `tools/build-firmware.sh release`.
#   sh tools/check-firmware.sh [BUILD_DIR]   (default: build-release)
# - tools/elf_check.py: the calls that the control task can reach (log, printf, soft double,
#   blocking, malloc) against tools/elf_check_allowlist.txt, and the worst-case stack of each
#   task (--stack, from the -fstack-usage files of DB_STACK_USAGE).
# - tools/ram_treemap.py: BUILD_DIR/ram-treemap.svg.
# It needs the Python and the toolchain of ESP-IDF (source its export.sh).
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
bdir=${1:-$root/build-release}
python3 "$root/tools/elf_check.py" --ci --stack \
    --allowlist "$root/tools/elf_check_allowlist.txt" "$bdir/dragonbreath.elf"
python3 "$root/tools/ram_treemap.py" --top 30 -o "$bdir/ram-treemap.svg" "$bdir/dragonbreath.map"
