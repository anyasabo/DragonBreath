#!/bin/sh
# The flash budget of the UI (roadmap B7): the gzip file of web/dist must be at most 64 KiB.
# components/db_ui/CMakeLists.txt runs this check at each firmware build.
#   sh tests/check_ui_budget.sh web/dist/index.html.gz
set -eu
LIMIT=65536
file=$1
if [ ! -f "$file" ]; then
    echo "check_ui_budget: $file is missing. Run: mise run build:ui" >&2
    exit 1
fi
size=$(wc -c < "$file" | tr -d ' ')
if [ "$size" -gt "$LIMIT" ]; then
    echo "check_ui_budget: $file has $size bytes, more than the limit of $LIMIT bytes" >&2
    exit 1
fi
echo "check_ui_budget: $file has $size bytes (limit $LIMIT bytes)"
