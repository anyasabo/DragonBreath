#!/bin/sh
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-httpd-follow-test"
sh "$root/tests/gen_api_v3.sh" "$out.gen"   # pb_policy.h includes pb_api_v3_codes.h

# shellcheck disable=SC2086
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/tests/stubs" \
  -I"$root/components/pb_httpd" \
  -I"$out.gen" \
  -I"$root/components/pb_policy/include" \
  -I"$root/components/pb_buttons/include" \
  "$root/tests/pb_httpd_follow_host_test.c" \
  -lm -o "$out"

"$out"
