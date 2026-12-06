#!/bin/sh
# The checks of the Prusa Connect Local module: go vet, the tests with the race detector, and
# golangci-lint. CI and a local run call it through `mise run test:connect-local`.
#
# The Prusa Connect SDK is not published as a Go module yet. As in the template
# prusa3d/prusa-connect-extension-example, go.mod replaces it with the folder sdk/ of a
# checkout of Prusa Connect at CORE_REF in .core/. Change CORE_REF, CORE_COMMIT and
# `require.core` in module.yaml together. To use another tag, remove .core/ first.
# CORE_REPO can name a local clone, to save the download.
set -eu
cd "$(dirname "$0")"

CORE_REF=v0.1.0-beta.3
# The commit of CORE_REF. A tag can move, so the check compares the checkout with this commit.
CORE_COMMIT=8093c2177599e245d4ff8aac558e201fd8fa5dde
CORE_REPO=${CORE_REPO:-https://github.com/prusa3d/prusa-connect.git}

if [ ! -d .core/.git ]; then
	git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$CORE_REF" "$CORE_REPO" .core
fi

if [ "$(git -C .core rev-parse HEAD)" != "$CORE_COMMIT" ]; then
	echo "check.sh: .core/ is not at $CORE_REF ($CORE_COMMIT). Remove .core/ and run again." >&2
	exit 1
fi

go mod tidy -diff
go vet ./...
go test -race -shuffle=on ./...
golangci-lint run ./...
