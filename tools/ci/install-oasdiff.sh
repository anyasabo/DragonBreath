#!/bin/sh
# Install oasdiff (https://github.com/oasdiff/oasdiff) for tests/check_openapi.sh.
#   sh tools/ci/install-oasdiff.sh [DIR]   (default /usr/local/bin)
# CI and the devspace (dotfiles devspaces/prusa.sh) both call this script, so the version is
# only here. To update, change the version and the SHA-256 from checksums.txt of the release.
# If DIR already has this version, the script does nothing.
set -eu
ver=1.42.0
sha=38e86350eac8a1cb6e0dfe2e87b0fee04ebb44f552e2db693ce7284cbaed9462
dest=${1:-/usr/local/bin}
if [ -x "$dest/oasdiff" ] && "$dest/oasdiff" --version 2>/dev/null | grep -q "$ver"; then
    echo "oasdiff $ver: already in $dest"
    exit 0
fi
mkdir -p "$dest"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL -o "$tmp/oasdiff.tar.gz" \
    "https://github.com/oasdiff/oasdiff/releases/download/v$ver/oasdiff_${ver}_linux_amd64.tar.gz"
echo "$sha  $tmp/oasdiff.tar.gz" | sha256sum -c --quiet
tar -xzf "$tmp/oasdiff.tar.gz" -C "$tmp" oasdiff
install -m 0755 "$tmp/oasdiff" "$dest/oasdiff"
"$dest/oasdiff" --version
