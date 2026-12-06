#!/bin/sh
# Host test of components/db_ui/db_ui.c (tests/db_ui_host_test.c): the routes of the new page
# and of the classic page (roadmap R1).
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
out="${TMPDIR:-/tmp}/dragonbreath-db-ui-test"

# gnu17: db_ui.c uses asm labels, as in ESP-IDF. The stubs of tests/stubs_db_ui come first.
# shellcheck disable=SC2086 # HOST_TEST_CFLAGS is a list of flags
"${CC:-cc}" -std=gnu17 -Wall -Wextra -Werror ${HOST_TEST_CFLAGS:-} \
  -I"$root/tests/stubs_db_ui" -I"$root/tests/fuzz/stubs" \
  -I"$root/components/db_ui/include" \
  "$root/components/db_ui/db_ui.c" \
  "$root/tests/db_ui_host_test.c" \
  -o "$out"

"$out"
