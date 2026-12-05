#!/bin/sh
# The UI build is reproducible (roadmap B7): two builds of the same source give the same bytes.
# The firmware image embeds web/dist/index.html.gz, so the image stays reproducible too.
# tools/ui.sh test runs this check after npm run all.
#   sh tests/check_ui_reproducible.sh
set -eu
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$root/web"
for n in 1 2; do
    npx vite build --logLevel error --outDir "$tmp/$n" --emptyOutDir
done
for f in index.html index.html.gz headers.json bundle-packages.json bundle-licenses.txt; do
    if ! cmp -s "$tmp/1/$f" "$tmp/2/$f"; then
        echo "check_ui_reproducible: two builds gave a different $f" >&2
        exit 1
    fi
done
echo "check_ui_reproducible: two builds gave the same bytes"
