#!/bin/sh
# Host test of pb_policy_status() (tests/pb_policy_status_host_test.c).
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-pb-policy-status-test"
sh "$root/tests/gen_api_v3.sh" "$out.gen"

# shellcheck disable=SC2086 # HOST_TEST_CFLAGS is a list of flags
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/tests/stubs" \
  -I"$out.gen" \
  -I"$root/components/pb_policy/include" \
  -I"$root/components/pb_buttons/include" \
  "$root/components/pb_policy/pb_policy_status.c" \
  "$root/tests/pb_policy_status_host_test.c" \
  -lm -o "$out"

"$out"
