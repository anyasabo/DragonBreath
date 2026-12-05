#!/bin/sh
# Check api/openapi.yaml. `mise run check:openapi` runs this script, in CI and locally.
#   sh tests/check_openapi.sh
# 1. The routes of the source against the document, and the handler budget
#    (tests/check_openapi_routes.py). It needs uv.
# 2. The lint of @redocly/cli with redocly.yaml (recommended-strict: a warning fails).
# 3. oasdiff breaking: the document against the document of the last release tag that has
#    one. A breaking change fails, unless info.version has a new major number. It needs
#    the git tags.
# mise.toml pins uv, redocly and oasdiff.
# OPENAPI_TOOLS=require makes a missing tool an error. CI sets it. Else the step is skipped.
# The dc_portal.c of dragon-core: $DC_PORTAL_C, else managed_components/ (after an ESP-IDF
# build), else a download at the commit that main/idf_component.yml pins.
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
doc="$root/api/openapi.yaml"
require="${OPENAPI_TOOLS:-}"
status=0

missing() {
    if [ "$require" = require ]; then
        echo "check_openapi: $1 not found" >&2
        exit 1
    fi
    echo "check_openapi: $1 not found: $2 skipped"
}

portal="${DC_PORTAL_C:-}"
if [ -z "$portal" ] && [ -f "$root/managed_components/dc_portal/dc_portal.c" ]; then
    portal="$root/managed_components/dc_portal/dc_portal.c"
fi
if [ -z "$portal" ]; then
    pin=$(awk '/^  dc_portal:/ { f = 1; next } f && /^  [^ ]/ { exit }
               f && $1 == "version:" { print $2; exit }' "$root/main/idf_component.yml")
    url=$(awk '/^  dc_portal:/ { f = 1; next } f && /^  [^ ]/ { exit }
               f && $1 == "git:" { print $2; exit }' "$root/main/idf_component.yml")
    cache="${XDG_CACHE_HOME:-$HOME/.cache}/dragonbreath/dc_portal-$pin"
    if [ ! -f "$cache/dc_portal.c" ]; then
        rm -rf "$cache.tmp"
        git init -q "$cache.tmp"
        git -C "$cache.tmp" fetch -q --depth 1 --filter=blob:none "$url" "$pin"
        mkdir -p "$cache"
        git -C "$cache.tmp" show "$pin:components/dc_portal/dc_portal.c" > "$cache/dc_portal.c"
        rm -rf "$cache.tmp"
    fi
    portal="$cache/dc_portal.c"
fi

echo "== routes ($portal)"
if command -v uv >/dev/null 2>&1; then
    uv run --quiet --script "$root/tests/check_openapi_routes.py" --root "$root" --portal "$portal" || status=1
else
    missing uv "the route check"
fi

echo "== redocly lint"
if command -v redocly >/dev/null 2>&1; then
    redocly lint --config "$root/redocly.yaml" --format=stylish "$doc" || status=1
else
    missing redocly "the lint"
fi

echo "== oasdiff breaking"
oasdiff="${OASDIFF:-$(command -v oasdiff || true)}"
if [ -z "$oasdiff" ]; then
    missing oasdiff "the breaking-change check"
else
    sh "$root/tests/openapi_breaking.sh" "$oasdiff" "$root" || status=1
fi

exit $status
