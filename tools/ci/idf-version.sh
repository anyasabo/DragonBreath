#!/bin/sh
# Read the ESP-IDF version of .idf-version, check its form and write IDF_VERSION to GITHUB_ENV.
# The ESP-IDF container steps (espressif/esp-idf-ci-action) read it.
set -eu
v="$(tr -d '[:space:]' < .idf-version)"
if ! printf '%s\n' "$v" | grep -Eq '^v[0-9]+\.[0-9]+(\.[0-9]+)?$'; then
    echo "::error file=.idf-version::'$v' is not an ESP-IDF tag (vX.Y or vX.Y.Z)"
    exit 1
fi
echo "IDF_VERSION=$v" >> "$GITHUB_ENV"
echo "ESP-IDF $v"
