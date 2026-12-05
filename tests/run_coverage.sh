#!/bin/sh
# Line coverage of the host tests (gcc --coverage and gcovr). `mise run test:coverage` and CI
# (job coverage) call this script. Report only: no coverage number fails it.
#   sh tests/run_coverage.sh [OUT_DIR]   (default: coverage)
# OUT_DIR gets coverage.txt and html/index.html. If GITHUB_STEP_SUMMARY is set, the script adds
# the text report to the job summary. CC (default gcc-16) and GCOV (default gcov-16) select the
# compiler. mise.toml pins gcovr.
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out=${1:-coverage}
cd "$root"
rm -rf "$out"
mkdir -p "$out/obj" "$out/html"
# The host-test scripts put their objects in TMPDIR. Keep them in OUT_DIR for gcovr.
TMPDIR="$root/$out/obj" CC="${CC:-gcc-16}" HOST_TEST_CFLAGS="--coverage -O0" sh tests/run_host_tests.sh
gcovr --gcov-executable "${GCOV:-gcov-16}" --root . --filter 'components/' "$out/obj" \
    --txt "$out/coverage.txt" --html-details "$out/html/index.html"
cat "$out/coverage.txt"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    {
        echo '## Host test coverage (components/)'
        echo '```'
        cat "$out/coverage.txt"
        echo '```'
    } >> "$GITHUB_STEP_SUMMARY"
fi
