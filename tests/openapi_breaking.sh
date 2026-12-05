#!/bin/sh
# Compare api/openapi.yaml of the git work tree REPO with the document of the last release
# tag (vX.Y.Z) that has one: `oasdiff breaking`. A breaking change or a warning fails,
# unless info.version of the work tree has a new major number. api/oasdiff-levels.txt
# raises the level of a removed optional response field to error: a client can read
# each field that the device sends.
#   sh tests/openapi_breaking.sh OASDIFF REPO
set -eu
oasdiff=$1
repo=$2
doc="$repo/api/openapi.yaml"

base_tag=""
for t in $(git -C "$repo" tag -l 'v[0-9]*' --sort=-v:refname); do
    if git -C "$repo" cat-file -e "$t:api/openapi.yaml" 2>/dev/null; then base_tag=$t; break; fi
done
if [ -z "$base_tag" ]; then
    echo "no release tag has api/openapi.yaml: no base for the breaking-change check"
    exit 0
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git -C "$repo" show "$base_tag:api/openapi.yaml" > "$tmp/base.yaml"
# The major number of info.version.
major() {
    awk '/^info:/ { f = 1; next } f && /^[^ ]/ { exit }
         f && $1 == "version:" { split($2, v, "."); print v[1] + 0; exit }' "$1"
}
new=$(major "$doc")
old=$(major "$tmp/base.yaml")
if [ -z "$new" ] || [ -z "$old" ]; then
    echo "openapi_breaking: no info.version in $doc or in $base_tag" >&2
    exit 1
fi
if [ "$new" -gt "$old" ]; then
    echo "info.version major $new is above $old of $base_tag: breaking changes are allowed"
    exit 0
fi
echo "base: $base_tag"
levels="$repo/api/oasdiff-levels.txt"
[ -f "$levels" ] || levels="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)/api/oasdiff-levels.txt"
"$oasdiff" breaking --fail-on WARN --severity-levels "$levels" "$tmp/base.yaml" "$doc"
