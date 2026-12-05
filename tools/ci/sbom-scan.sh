#!/bin/sh
# The vulnerability scans of the SBOM in CI (report only): Grype and esp-idf-sbom (NVD) through
# tools/sbom/sbom.sh scan, and VulnCheck NVD++ if VULNCHECK_TOKEN is set. Then the summary goes
# to the job summary.
#   sh tools/ci/sbom-scan.sh SBOM_DIR
# The SBOM_DIR comes from the ESP-IDF container, so it belongs to root.
set -eu
dir=$1
sudo sh tools/ci/install-scanners.sh
sudo chown -R "$(id -u)" "$dir"
sh tools/sbom/sbom.sh scan "$dir"
if [ -n "${VULNCHECK_TOKEN:-}" ]; then
    sh tools/sbom/sbom.sh nvdpp "$dir"
else
    printf '## NVD++\n\n- Not run: the secret VULNCHECK_TOKEN is not set.\n' >> "$dir/summary.md"
fi
cat "$dir/summary.md" >> "$GITHUB_STEP_SUMMARY"
