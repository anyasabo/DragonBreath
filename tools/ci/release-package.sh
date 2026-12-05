#!/bin/sh
# Package the release assets in dist/: tools/package_release.sh (the app image, the manifest),
# then the SBOMs, the VEX files, the licenses, the component lock and the UI of web/dist. The publish step
# (tools/ci/release-publish.sh) hashes them.
#   VERSION=v1.2.3 SOURCE_SHA=... sh tools/ci/release-package.sh BUILD_DIR
# tools/package_release.sh needs esptool. esptool 5.7.0 has only a source package, and the pipx
# backend of mise installs only wheels. Thus the version is here, and uv installs it.
set -eu
ESPTOOL_VERSION=5.7.0
bdir=$1
uv tool install --quiet "esptool==$ESPTOOL_VERSION"
PATH="$(uv tool dir --bin):$PATH"
export PATH
BUILD_DIR=$bdir sh tools/package_release.sh
cp "$bdir/sbom/dragonbreath.spdx" "dist/dragonbreath-${VERSION}.spdx"
cp "$bdir/sbom/dragonbreath.cdx.json" "dist/dragonbreath-${VERSION}.cdx.json"
cp tools/sbom/vex.json "dist/dragonbreath-${VERSION}.vex.json"
cp "$bdir/sbom/esp-idf.vex.json" "dist/dragonbreath-${VERSION}.esp-idf.vex.json"
cp "$bdir/sbom/licenses.txt" "dist/dragonbreath-${VERSION}-licenses.txt"
cp dependencies.lock dist/dependencies.lock
cp web/dist/index.html "dist/dragonbreath-${VERSION}-ui.html"
cp web/dist/headers.json "dist/dragonbreath-${VERSION}-ui-headers.json"
