#!/bin/sh
# Build and test the web UI (web/). `mise run build:ui` and `mise run test:ui` call this script,
# in CI and locally. mise.toml pins Node.
#   sh tools/ui.sh build   npm ci, then npm run build: web/dist/ (index.html, index.html.gz, headers.json)
#   sh tools/ui.sh test    npm ci, the Playwright browser, npm run all, then the reproducible build check
#   sh tools/ui.sh size    npm ci, then npm run size: build, then print the gzip sizes (D39)
# npm ci runs only if web/node_modules is older than web/package-lock.json, so a local run
# does not install again each time. CI always starts with no node_modules.
# The Playwright browser: in the devspace, PLAYWRIGHT_BROWSERS_PATH is in $DEVSPACE_DEPS, so a
# reset keeps it. In CI, the default cache of Playwright.
set -eu
# A browser crash writes no core file (in the devspace, the core files fill the disk).
ulimit -c 0

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root/web"

if [ ! -f node_modules/.package-lock.json ] || [ package-lock.json -nt node_modules/.package-lock.json ]; then
    npm ci --no-audit --no-fund
fi

case "${1:-}" in
    build)
        npm run build
        ;;
    size)
        npm run size
        ;;
    test)
        if [ -z "${PLAYWRIGHT_BROWSERS_PATH:-}" ] && [ -n "${DEVSPACE_DEPS:-}" ]; then
            PLAYWRIGHT_BROWSERS_PATH="$DEVSPACE_DEPS/ms-playwright"
            export PLAYWRIGHT_BROWSERS_PATH
        fi
        if [ -n "${CI:-}" ]; then
            npx playwright install --with-deps --only-shell chromium
        else
            # The devspace image has the system libraries (prusa.Dockerfile).
            npx playwright install --only-shell chromium
        fi
        npm run all
        sh "$root/tests/check_ui_reproducible.sh"
        ;;
    *)
        echo "usage: sh tools/ui.sh build|test|size" >&2
        exit 2
        ;;
esac
