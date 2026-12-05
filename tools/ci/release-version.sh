#!/bin/sh
# The version of a release build: the tag of a tag push, else `git describe`. It writes
# version=... to GITHUB_OUTPUT.
set -eu
if [ "${GITHUB_REF_TYPE:-}" = tag ]; then
    v=$GITHUB_REF_NAME
else
    v=$(git describe --tags --always --dirty)
fi
echo "version=$v" | tee -a "$GITHUB_OUTPUT"
