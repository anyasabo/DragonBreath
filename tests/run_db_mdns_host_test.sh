#!/bin/sh
# Host test of db_mdns_txt() (tests/db_mdns_host_test.c): the mDNS TXT records (I2).
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-db-mdns-test"

# shellcheck disable=SC2086 # HOST_TEST_CFLAGS is a list of flags
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/components/db_portal/include" \
  "$root/components/db_portal/db_mdns.c" \
  "$root/tests/db_mdns_host_test.c" \
  -o "$out"

"$out"
