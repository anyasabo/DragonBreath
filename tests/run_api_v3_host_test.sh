#!/bin/sh
# Host test of the API v3 documents (tests/pb_api_v3_host_test.c), in three steps:
# 1. The C checks.
# 2. The documents of the fixed inputs must equal api/fixtures (the fixtures of the UI).
#    After a change of a document, write them again:
#      sh tests/run_api_v3_host_test.sh --update
# 3. Each document must match its schema in api/openapi.yaml
#    (tests/check_api_v3_schema.py). It needs uv. CI sets API_SCHEMA=require, so that
#    a missing uv fails the test. Else the step is skipped.
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-pb-api-v3-test"
sh "$root/tests/gen_api_v3.sh" "$out.gen"

# shellcheck disable=SC2086 # HOST_TEST_CFLAGS is a list of flags
"${CC:-cc}" -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/tests/stubs" \
  -I"$root/tests/vendor/cjson" \
  -I"$out.gen" \
  -I"$root/components/pb_httpd" \
  -I"$root/components/pb_policy/include" \
  -I"$root/components/pb_buttons/include" \
  "$root/components/pb_httpd/pb_api_v3_json.c" \
  "$root/components/pb_httpd/pb_api_v3_printer.c" \
  "$root/components/pb_httpd/pb_api_v3_command.c" \
  "$root/components/pb_httpd/pb_api_v3_settings.c" \
  "$root/components/pb_httpd/pb_api_v3_device.c" \
  "$root/components/pb_policy/pb_policy_status.c" \
  "$root/tests/vendor/cjson/cJSON.c" \
  "$root/tests/pb_api_v3_host_test.c" \
  -lm -o "$out"

if [ "${1:-}" = "--update" ]; then
    rm -rf "$root/api/fixtures"
    "$out" --dump "$root/api/fixtures"
    echo "api/fixtures written"
    exit 0
fi

rm -rf "$out.d"
"$out" --dump "$out.d"
if ! diff -r "$root/api/fixtures" "$out.d"; then
    echo "api/fixtures is not current. Run: sh tests/run_api_v3_host_test.sh --update" >&2
    exit 1
fi

if command -v uv >/dev/null 2>&1; then
    uv run --quiet --script "$root/tests/check_api_v3_schema.py" "$root/api/openapi.yaml" "$out.d"
elif [ "${API_SCHEMA:-}" = "require" ]; then
    echo "uv not found: cannot check the documents against api/openapi.yaml" >&2
    exit 1
else
    echo "uv not found: the schema check of the documents is skipped"
fi
