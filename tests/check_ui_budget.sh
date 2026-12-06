#!/bin/sh
# The flash budget of the UI (roadmap B7): the gzip file of web/dist must be at most 96 KiB.
# components/db_ui/CMakeLists.txt runs this check at each firmware build.
# The reason for the limit (D39): the release image uses about 1.37 MB of the 1.97 MB app
# partition, and the device sends the page with an ETag, so a browser loads it again only after
# a firmware change. The limit stops an accidental large increase, for example a dependency.
# tools/check_app_size.py checks the complete image. To measure the parts: mise run size:ui.
#   sh tests/check_ui_budget.sh web/dist/index.html.gz
set -eu
LIMIT=98304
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
