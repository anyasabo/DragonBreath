#!/bin/sh
# Build firmware profiles. `mise run build:firmware [PROFILE ...]` and the ESP-IDF container
# steps of CI call this script.
#   sh tools/build-firmware.sh [PROFILE ...]      (default: dev)
# Profiles and their build directories:
#   dev                    build/                        sdkconfig.defaults only (UART console)
#   release                build-release/                + sdkconfig.release, -fstack-usage (DB_STACK_USAGE)
#   hil-devboard           build-hil-devboard/           + sdkconfig.hil-devboard
#   hil-devboard-uart      build-hil-devboard-uart/      + sdkconfig.hil-devboard-uart
#   debug-devboard-native  build-debug-devboard-native/  + sdkconfig.debug-devboard-native
#   extra-warnings         build-extra-warnings/         DB_EXTRA_WARNINGS=ON, log in build-extra-warnings.log
# Environment:
#   BUILD_DIR    the build directory (only with one profile)
#   IDF_ACTIONS  the idf.py actions (default "build"). After a new Kconfig option: "reconfigure build".
# ESP-IDF: idf.py from PATH (the CI container, or a sourced export.sh). Else the devspace
# install $DEVSPACE_DEPS/esp-idf/VERSION/env.sh, with VERSION from .idf-version.
# The checks of a profile run after its build: the compile-out checks of the dev-board
# profiles, the first-heat check of dev and release, and the app size check of each profile.
# tools/check-firmware.sh has the ELF checks.
# The caller takes the devspace lock: flock /workspaces/prusa/.heavy.lock nice -n 10 mise run build:firmware
set -eu

root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"
[ $# -gt 0 ] || set -- dev
if [ -n "${BUILD_DIR:-}" ] && [ $# -gt 1 ]; then
    echo "build-firmware: BUILD_DIR needs one profile" >&2
    exit 2
fi

if ! command -v idf.py >/dev/null 2>&1; then
    ver=$(tr -d '[:space:]' < .idf-version)
    envfile="${DEVSPACE_DEPS:-/nonexistent}/esp-idf/$ver/env.sh"
    if [ ! -f "$envfile" ]; then
        echo "build-firmware: no idf.py in PATH and no $envfile. Install ESP-IDF $ver, or source its export.sh." >&2
        exit 2
    fi
    # shellcheck disable=SC1090 # written by the devspace ESP-IDF setup
    . "$envfile"
    # shellcheck disable=SC1091
    . "$IDF_PATH/export.sh" >/dev/null
fi

build_one() {
    profile=$1
    extra=""
    case "$profile" in
        dev)                   bdir=build; defaults="sdkconfig.defaults" ;;
        release)               bdir=build-release; defaults="sdkconfig.defaults;sdkconfig.release"; extra="-DDB_STACK_USAGE=ON" ;;
        hil-devboard)          bdir=build-hil-devboard; defaults="sdkconfig.defaults;sdkconfig.hil-devboard" ;;
        hil-devboard-uart)     bdir=build-hil-devboard-uart; defaults="sdkconfig.defaults;sdkconfig.hil-devboard-uart" ;;
        debug-devboard-native) bdir=build-debug-devboard-native; defaults="sdkconfig.defaults;sdkconfig.debug-devboard-native" ;;
        extra-warnings)        bdir=build-extra-warnings; defaults="sdkconfig.defaults"; extra="-DDB_EXTRA_WARNINGS=ON" ;;
        *) echo "build-firmware: unknown profile $profile" >&2; exit 2 ;;
    esac
    bdir=${BUILD_DIR:-$bdir}
    mkdir -p "$bdir"

    # ESP-IDF applies a defaults file only to the options that the sdkconfig does not set. If a
    # defaults file is newer than the sdkconfig of the build directory, delete the sdkconfig.
    if [ -f "$bdir/sdkconfig" ]; then
        old_ifs=$IFS
        IFS=';'
        for f in $defaults; do
            if [ "$f" -nt "$bdir/sdkconfig" ]; then
                echo "build-firmware: $f is newer than $bdir/sdkconfig: the build writes a new sdkconfig"
                rm -f "$bdir/sdkconfig"
                break
            fi
        done
        IFS=$old_ifs
    fi

    echo "== build-firmware: $profile in $bdir"
    # A release image must be the same as the CI image (CONFIG_APP_REPRODUCIBLE_BUILD). With
    # CCACHE_BASEDIR set (the devspace), ccache gives the compiler relative paths, and __FILE__
    # differs from a CI build. An empty CCACHE_BASEDIR turns that off.
    # shellcheck disable=SC2086 # IDF_ACTIONS and extra are lists of words
    if [ "$profile" = release ]; then
        CCACHE_BASEDIR= idf.py -B "$bdir" -D "SDKCONFIG=$bdir/sdkconfig" -D "SDKCONFIG_DEFAULTS=$defaults" \
            $extra ${IDF_ACTIONS:-build}
    elif [ "$profile" = extra-warnings ]; then
        # The log is for tools/ci/count-extra-warnings.sh. No pipe: sh has no pipefail.
        status=0
        idf.py -B "$bdir" -D "SDKCONFIG=$bdir/sdkconfig" -D "SDKCONFIG_DEFAULTS=$defaults" \
            $extra ${IDF_ACTIONS:-build} > "$bdir.log" 2>&1 || status=$?
        cat "$bdir.log"
        [ "$status" -eq 0 ] || exit "$status"
    else
        idf.py -B "$bdir" -D "SDKCONFIG=$bdir/sdkconfig" -D "SDKCONFIG_DEFAULTS=$defaults" \
            $extra ${IDF_ACTIONS:-build}
    fi

    case "$profile" in
        dev|release) sh tests/check_first_heat_enforced.sh "$bdir" ;;
        hil-devboard|hil-devboard-uart) sh tests/check_hil_compileout.sh "$bdir" ;;
        debug-devboard-native) sh tests/check_devboard_compileout.sh "$bdir" ;;
    esac
    # A build that wrote an image keeps a margin of 10 % in the app partition (roadmap B7).
    # check_app_size.py fails if the partition table is missing.
    if [ -f "$bdir/dragonbreath.bin" ]; then
        python3 tools/check_app_size.py "$bdir"
    fi
}

for p in "$@"; do
    build_one "$p"
done
