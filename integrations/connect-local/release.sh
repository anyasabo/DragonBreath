#!/bin/sh
# Build the release directory release/ that `prusa-connect module add -from` takes:
# module.yaml, README.md and one binary for each platform of module.yaml. Each binary is
# built with CGO off and -trimpath, as in the template prusa3d/prusa-connect-extension-example.
# Run check.sh first: it puts the SDK in .core/.
set -eu
cd "$(dirname "$0")"

name=$(sed -n 's/^name:[[:space:]]*//p' module.yaml | head -1)
platforms=$(sed -n '/^platforms:/,/^[^ ]/s/^  - //p' module.yaml)

rm -rf release
mkdir release
cp module.yaml README.md release/

for platform in $platforms; do
	goos=${platform%%_*}
	goarch=${platform#*_}
	echo "release.sh: building ${name}_$platform"
	CGO_ENABLED=0 GOOS=$goos GOARCH=$goarch go build -trimpath -ldflags='-s -w' -o "release/${name}_$platform" .
done
