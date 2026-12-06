#!/bin/sh
# The checks of the Prusa Connect Local module: go vet, the tests with the race detector, and
# golangci-lint. CI and a local run call it through `mise run test:connect-local`.
#
# The Prusa Connect SDK is not published as a Go module yet. As in the template
# prusa3d/prusa-connect-extension-example, go.mod replaces it with the folder sdk/ of a
# checkout of Prusa Connect at CORE_REF in .core/. Change CORE_REF and `require.core` in
# module.yaml together. To use another tag, remove .core/ first.
# CORE_REPO can name a local clone, to save the download.
set -eu
cd "$(dirname "$0")"

CORE_REF=v0.1.0-beta.3
CORE_REPO=${CORE_REPO:-https://github.com/prusa3d/prusa-connect.git}

if [ ! -d .core/.git ]; then
	git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$CORE_REF" "$CORE_REPO" .core
fi

want=$(git -C .core rev-parse --verify --quiet "refs/tags/$CORE_REF^{commit}" || true)
if [ -z "$want" ] || [ "$(git -C .core rev-parse HEAD)" != "$want" ]; then
	echo "check.sh: .core/ is not at $CORE_REF. Remove .core/ and run again." >&2
	exit 1
fi

go mod tidy -diff
go vet ./...
go test -race -shuffle=on ./...
golangci-lint run ./...
