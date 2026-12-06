#!/bin/sh
# Host test of pb_ha_fmt (tests/pb_ha_host_test.c): the Home Assistant climate vocabulary (I1).
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-pb-ha-test"
sh "$root/tests/gen_api_v3.sh" "$out.gen"

# shellcheck disable=SC2086 # HOST_TEST_CFLAGS is a list of flags
"${CC:-cc}" -std=c11 -Wall -Wextra -Wswitch-enum -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/tests/stubs" \
  -I"$out.gen" \
  -I"$root/components/pb_ha" \
  -I"$root/components/pb_policy/include" \
  -I"$root/components/pb_buttons/include" \
  "$root/components/pb_policy/pb_policy_status.c" \
  "$root/components/pb_ha/pb_ha_fmt.c" \
  "$root/tests/pb_ha_host_test.c" \
  -lm -o "$out"

"$out"
