#!/bin/sh
# Count the warnings of the extra-warnings build (tools/build-firmware.sh extra-warnings) for each
# flag and owner, and write the table to the job summary. Report only.
#   sh tools/ci/count-extra-warnings.sh [LOG]   (default: build-extra-warnings.log)
set -eu
log=${1:-build-extra-warnings.log}
{
    echo '## Extra warnings (DB_EXTRA_WARNINGS=ON)'
    echo 'Unique locations. "ESP-IDF" counts warnings in ESP-IDF headers that first-party code includes.'
    echo
    echo '| flag | first-party | dragon-core | ESP-IDF |'
    echo '|---|---:|---:|---:|'
    sed -nE '/^[^ :]+:[0-9]+:[0-9]+: warning: .*\[-W[^]]+\]$/p' "$log" | sort -u |
        awk '{
            flag = $NF; gsub(/[][]/, "", flag); src = $1
            if (src ~ /managed_components\//) o = 2
            else if (src ~ /\/esp-idf\/|^\/opt\/esp\/idf\//) o = 3
            else o = 1
            n[flag, o]++; f[flag] = 1
        } END {
            for (k in f) printf "| `%s` | %d | %d | %d |\n", k, n[k, 1], n[k, 2], n[k, 3]
        }' | sort
} >> "$GITHUB_STEP_SUMMARY"
