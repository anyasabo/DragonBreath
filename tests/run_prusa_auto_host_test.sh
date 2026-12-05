#!/bin/sh
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-prusa-auto-test"
sh "$root/tests/gen_api_v3.sh" "$out.gen"   # pb_policy.h includes pb_api_v3_codes.h

# build OUT [INCLUDE_DIR]: an INCLUDE_DIR with the real dc_prusa.h comes before
# tests/stubs, so the test then uses the real struct instead of the stub.
build() {
  # shellcheck disable=SC2086
  "${CC:-cc}" -std=c11 -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
    ${2:+-I"$2"} \
    -I"$root/tests/stubs" \
    -I"$root/main" \
    -I"$out.gen" \
    -I"$root/components/pb_policy/include" \
    -I"$root/components/pb_buttons/include" \
    "$root/main/db_prusa_auto.c" \
    "$root/tests/db_prusa_auto_host_test.c" \
    -lm -o "$1"
}

build "$out"
"$out"

# The stub can drift from the real header. If the real dc_prusa.h is here
# (DC_PRUSA_INCLUDE, or the managed component of an ESP-IDF build), run the
# test again against it.
real="${DC_PRUSA_INCLUDE:-$root/managed_components/dc_prusa/include}"
if [ -f "$real/dc_prusa.h" ]; then
  build "$out-real" "$real"
  "$out-real"
  echo "db_prusa_auto: also checked against $real/dc_prusa.h"
else
  echo "db_prusa_auto: no real dc_prusa.h (set DC_PRUSA_INCLUDE); checked against the stub only"
fi
