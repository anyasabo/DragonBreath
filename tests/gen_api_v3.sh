#!/bin/sh
# Generate the API v3 headers from api/openapi.yaml into OUTDIR, for a host build
# (the host tests and the fuzzers). The firmware build runs the same generator
# (components/pb_httpd/CMakeLists.txt).
#   sh tests/gen_api_v3.sh OUTDIR
# It uses `uv run --script`, else a python3 that has PyYAML.
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
if command -v uv >/dev/null 2>&1; then
    uv run --quiet --script "$root/tools/gen_api_v3.py" "$root/api/openapi.yaml" "$1"
elif python3 -c 'import yaml' 2>/dev/null; then
    python3 "$root/tools/gen_api_v3.py" "$root/api/openapi.yaml" "$1"
else
    echo "gen_api_v3.sh: install uv, or PyYAML for python3" >&2
    exit 1
fi
