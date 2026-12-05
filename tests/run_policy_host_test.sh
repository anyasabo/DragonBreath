#!/bin/sh
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-pb-policy-test"
sh "$root/tests/gen_api_v3.sh" "$out.gen"

"${CC:-cc}" -std=c11 -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/tests/stubs" \
  -I"$out.gen" \
  -I"$root/components/pb_policy/include" \
  -I"$root/components/pb_buttons/include" \
  "$root/components/pb_policy/pb_policy.c" \
  "$root/tests/pb_policy_host_test.c" \
  -lm -o "$out"

"$out"
