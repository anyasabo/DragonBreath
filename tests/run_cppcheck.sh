#!/bin/sh
# cppcheck over the code of this repo (components/ and main/). `mise run check:cppcheck` and CI
# (job cppcheck) call this script.
# It fails on each error, warning, performance or portability finding (--error-exitcode).
# tools/cppcheck-defs.h removes the GNU asm labels on the extern binary-blob symbols, which
# cppcheck cannot parse. Other false positives are suppressed inline at the site with a
# reason. The missing ESP-IDF headers and the branch-limit note of the normal check level are
# suppressed globally (informational).
# CPPCHECK=require makes a missing cppcheck an error. CI sets it. Else the check is skipped.
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"
if ! command -v cppcheck >/dev/null 2>&1; then
    if [ "${CPPCHECK:-}" = require ]; then
        echo "run_cppcheck: cppcheck not found" >&2
        exit 1
    fi
    echo "run_cppcheck: cppcheck not found: the check is skipped"
    exit 0
fi
cppcheck --version
set --
for d in components/*/include; do set -- "$@" "-I$d"; done
cppcheck \
    --include=tools/cppcheck-defs.h \
    --enable=warning,performance,portability \
    --inline-suppr \
    --suppress=missingInclude \
    --suppress=missingIncludeSystem \
    --suppress=normalCheckLevelMaxBranches \
    --error-exitcode=2 \
    --std=c11 \
    "$@" \
    components/ main/
