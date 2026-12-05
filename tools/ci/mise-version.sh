#!/bin/sh
# Write the mise version of mise.toml (min_version) to the step output `version`.
# .github/actions/setup-mise gives it to jdx/mise-action, so CI uses the version of mise.toml.
set -eu
version=$(sed -n 's/^min_version = "\([0-9.]*\)"$/\1/p' mise.toml)
if [ -z "$version" ]; then
    echo "mise-version: mise.toml has no min_version" >&2
    exit 1
fi
echo "version=$version" >> "$GITHUB_OUTPUT"
echo "mise $version (mise.toml min_version)"
