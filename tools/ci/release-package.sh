#!/bin/sh
# Package the release assets in dist/: tools/package_release.sh (the app image, the manifest),
# then the SBOMs, the VEX files, the licenses, the component lock, the UI of web/dist and the SBOM of the UI toolchain. The publish step
# (tools/ci/release-publish.sh) hashes them.
#   VERSION=v1.2.3 SOURCE_SHA=... sh tools/ci/release-package.sh BUILD_DIR
# tools/package_release.sh needs esptool. uv installs it and each dependency with the hashes of
# tools/ci/esptool-requirements.txt, in a venv out of the repo.
# ESPTOOL_PYTHON is the Python of the lock (esptool-requirements.txt was compiled for it). It is
# not the Python 3.15 of mise.toml, because cffi and cryptography have no 3.15 wheels in the lock.
set -eu
ESPTOOL_PYTHON=3.12
bdir=$1
venv="${RUNNER_TEMP:-${TMPDIR:-/tmp}}/esptool-venv"
uv venv --quiet --clear --python "$ESPTOOL_PYTHON" "$venv"
uv pip install --quiet --python "$venv" --require-hashes -r tools/ci/esptool-requirements.txt
PATH="$venv/bin:$PATH"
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
cp ui-toolchain/ui-toolchain.cdx.json "dist/dragonbreath-${VERSION}-ui-toolchain.cdx.json"
