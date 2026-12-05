#!/bin/sh
# Install Ubuntu packages in a CI container job (ubuntu:26.10). Run it as root.
#   sh tools/ci/apt-install.sh PACKAGE ...
# The devspace image has the same packages (dotfiles homeserver/files/devspace/prusa.Dockerfile).
set -eu
apt-get update -qq
apt-get install -y -qq --no-install-recommends "$@" >/dev/null
echo "apt-install: $*"
