#!/bin/sh
# SBOM, license check and vulnerability scans of the firmware image. CI and local runs use this script.
#
#   tools/sbom/sbom.sh create BUILD_DIR OUT_DIR   SBOMs, license check and notices (offline)
#   tools/sbom/sbom.sh scan OUT_DIR               esp-idf-sbom check (NVD) and Grype on the SBOMs of
#                                                 OUT_DIR, and a check for new cJSON releases
#   tools/sbom/sbom.sh nvdpp OUT_DIR              VulnCheck NVD++: CVEs that NVD has not analysed yet.
#                                                 Needs VULNCHECK_TOKEN (free community account).
#
# "create" must run where ESP-IDF built BUILD_DIR: project_description.json has absolute paths.
# In CI that is the ESP-IDF container. "scan" can run anywhere and needs grype on PATH
# (tools/ci/install-scanners.sh, or the devspace).
#
# Exit status: create exits 1 if the license check fails. A vulnerability finding does not fail
# scan or nvdpp: it is in OUT_DIR/summary.md. Decide each finding in tools/sbom/vex.json (OpenVEX).
set -eu

ESP_IDF_SBOM_VERSION=1.5.0

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cmd=${1:-}

esp_idf_sbom() {
    if [ ! -x "$venv/bin/esp-idf-sbom" ]; then
        python3 -m venv "$venv"
        "$venv/bin/python" -m pip install --quiet "esp-idf-sbom==$ESP_IDF_SBOM_VERSION"
    fi
    COLUMNS=200 "$venv/bin/esp-idf-sbom" --no-color --no-progress --no-hint "$@"
}

case "$cmd" in
create)
    [ $# -eq 3 ] || { echo "usage: $0 create BUILD_DIR OUT_DIR" >&2; exit 2; }
    build=$2 out=$3
    desc="$build/project_description.json"
    [ -f "$desc" ] || { echo "sbom.sh: $desc not found. Build first." >&2; exit 2; }
    mkdir -p "$out"
    venv="$out/.venv"

    # Only the linked components (--rem-unused), and no configuration-only components such as
    # bt (--rem-config). Without --rem-config, the CycloneDX output lists NimBLE, which is not linked.
    esp_idf_sbom create --rem-unused --rem-config -o "$out/dragonbreath.spdx" "$desc"
    esp_idf_sbom create --rem-unused --rem-config --format cyclonedx-json \
        --vex-format openvex --vex-output "$out/esp-idf.vex.json" \
        -o "$out/dragonbreath.cdx.json" "$desc"

    # Licenses: the check fails the script. The notices go into each release.
    esp_idf_sbom license --format json --packages -o "$out/licenses.json" "$desc"
    esp_idf_sbom license --unify-copyrights -o "$out/licenses.txt" "$desc"
    # The toolchain has the picolibc license file. Find it from the compiler on PATH (idf.py
    # environment) or in the ESP-IDF tools directory (export.sh of a devspace install).
    picolibc=
    gcc=$(command -v riscv32-esp-elf-gcc || true)
    for f in ${gcc:+"$(dirname "$gcc")/../share/licenses/picolibc/COPYING.picolibc"} \
             "${IDF_TOOLS_PATH:-$HOME/.espressif}"/tools/riscv32-esp-elf/*/riscv32-esp-elf/share/licenses/picolibc/COPYING.picolibc; do
        if [ -f "$f" ]; then picolibc=$f; break; fi
    done
    if [ -n "$picolibc" ]; then
        { printf '\n\n==== picolibc (COPYING.picolibc of the toolchain) ====\n\n'; cat "$picolibc"; } >> "$out/licenses.txt"
    else
        echo "sbom.sh: warning: COPYING.picolibc not found; licenses.txt has no picolibc text" >&2
    fi
    # The npm packages in the web UI (components/db_ui) are virtual packages with no files, so
    # esp-idf-sbom has no license text for them. The UI build writes the texts (web/dist).
    if grep -q '"db_ui"' "$desc"; then
        ui_licenses="$here/../../web/dist/bundle-licenses.txt"
        [ -f "$ui_licenses" ] || { echo "sbom.sh: $ui_licenses not found. Run: mise run build:ui" >&2; exit 2; }
        { printf '\n\n==== The npm packages of the web UI (web/dist/bundle-licenses.txt) ====\n\n'; cat "$ui_licenses"; } >> "$out/licenses.txt"
    fi
    # The license check fails the script. Write its output to a file first: in a pipe to tee,
    # the exit status would be the one of tee.
    license_rc=0
    python3 -I "$here/license_check.py" "$out/licenses.json" "$here/license-policy.json" \
        > "$out/license-check.txt" || license_rc=$?
    cat "$out/license-check.txt"
    {
        echo "## SBOM: esp-idf-sbom $ESP_IDF_SBOM_VERSION"
        echo
        echo "- $(tail -1 "$out/license-check.txt")"
        echo
    } > "$out/summary.md"
    [ "$license_rc" -eq 0 ] || { echo "sbom.sh: the license check failed" >&2; exit 1; }
    ;;
scan)
    [ $# -eq 2 ] || { echo "usage: $0 scan OUT_DIR" >&2; exit 2; }
    out=$2
    command -v grype >/dev/null || { echo "sbom.sh: grype not found (tools/ci/install-scanners.sh)" >&2; exit 2; }
    # esp-idf-sbom check sends live NVD requests (NVDAPIKEY in the environment makes them
    # faster). It runs here, not in create, so that an NVD outage cannot fail a build or a
    # release. It gets its own venv, because the venv of create can come from a container.
    venv="$out/.venv-scan"
    rc=0
    to=; command -v timeout >/dev/null && to="timeout 900"
    $to "$0" _check "$out" || rc=$?
    python3 -I - "$out/esp-idf-sbom-check.json" "$rc" >> "$out/summary.md" <<'EOF'
import json, sys
rc = sys.argv[2]
try:
    d = json.load(open(sys.argv[1]))
except (OSError, ValueError):
    print(f"- esp-idf-sbom check did not finish (exit code {rc}). See the job log.")
    print()
    sys.exit(0)
recs = [r for r in d["records"] if r.get("vulnerable") in ("YES", "MAYBE")]
print(f"- esp-idf-sbom check: {len(recs)} open CVEs after tools/sbom/vex.json.")
if recs:
    print()
    print("| status | package | version | CVE | severity |")
    print("|---|---|---|---|---|")
    for r in recs:
        print(f"| {r['vulnerable']} | {r['pkg_name']} | {r['pkg_version']} | {r['cve_id']} | {r.get('cvss_base_severity') or '-'} |")
print()
EOF
    # Espressif's statements and ours. Grype applies "not_affected" statements as ignore rules.
    grype "sbom:$out/dragonbreath.cdx.json" --vex "$out/esp-idf.vex.json" --vex "$here/vex.json" \
        -o json --file "$out/grype.json" -q
    python3 -I - "$out/grype.json" >> "$out/summary.md" <<'EOF'
import json, sys
d = json.load(open(sys.argv[1]))
m = d["matches"]
print(f"## Grype {d['descriptor']['version']}")
print()
print(f"- Open matches: {len(m)}. Matches that a VEX statement decides: {len(d.get('ignoredMatches', []))}.")
if m:
    print()
    print("| severity | package | version | vulnerability |")
    print("|---|---|---|---|")
    seen = set()
    for x in m:
        a, v = x["artifact"], x["vulnerability"]
        k = (a["name"], a["version"], v["id"])
        if k not in seen:
            seen.add(k)
            print(f"| {v.get('severity', '?')} | {a['name']} | {a['version']} | {v['id']} |")
print()
EOF
    # cJSON has no fixed release for its 2026 CVEs (tools/sbom/vex.json). When a newer release
    # exists, bump espressif/cjson and review the cJSON statements. Renovate cannot see the ESP
    # Component Registry, so this check is the reminder.
    python3 -I - "$out/dragonbreath.cdx.json" >> "$out/summary.md" <<'EOF' || true
import json, sys, urllib.request
have = next((c["version"] for c in json.load(open(sys.argv[1]))["components"] if c.get("name") == "cJSON"), None)
req = urllib.request.Request("https://api.github.com/repos/DaveGamble/cJSON/releases/latest",
                             headers={"User-Agent": "dragonbreath-sbom"})
latest = json.load(urllib.request.urlopen(req, timeout=30))["tag_name"].lstrip("v")
print("## Watched components")
print()
if have and latest != have:
    print(f"- **cJSON {latest} is released; the image has {have}.** Bump espressif/cjson and review the cJSON statements in tools/sbom/vex.json.")
else:
    print(f"- cJSON: the image has {have}, the latest release is {latest}.")
print()
EOF
    ;;
nvdpp)
    [ $# -eq 2 ] || { echo "usage: $0 nvdpp OUT_DIR" >&2; exit 2; }
    out=$2
    [ -n "${VULNCHECK_TOKEN:-}" ] || { echo "sbom.sh: VULNCHECK_TOKEN is not set" >&2; exit 2; }
    cache=${XDG_CACHE_HOME:-$HOME/.cache}/vulncheck
    export_zip="$cache/nist-nvd2-$(date -u +%F).zip"
    mkdir -p "$cache"
    if [ ! -f "$export_zip" ]; then
        # The token goes on stdin, not on the command line.
        url=$(printf 'header = "Authorization: Bearer %s"\n' "$VULNCHECK_TOKEN" |
            curl -fsS -K - -A dragonbreath-sbom/1 https://api.vulncheck.com/v3/backup/nist-nvd2 |
            python3 -I -c 'import json,sys; print(json.load(sys.stdin)["data"][0]["url"])')
        curl -fsSL -o "$export_zip.tmp" "$url"
        mv "$export_zip.tmp" "$export_zip"
        find "$cache" -name 'nist-nvd2-*.zip' ! -name "$(basename "$export_zip")" -delete
    fi
    python3 -I "$here/match_nvdpp.py" --json "$out/dragonbreath.cdx.json" "$export_zip" \
        --vex "$out/esp-idf.vex.json" --vex "$here/vex.json" > "$out/nvdpp.json"
    python3 -I - "$out/nvdpp.json" >> "$out/summary.md" <<'EOF'
import json, sys
rows = json.load(open(sys.argv[1]))
print("## NVD++ (CVEs that NVD has not analysed yet)")
print()
print(f"- Open matches: {len(rows)}. Data: NVD++ by VulnCheck (https://vulncheck.com/nvd2).")
if rows:
    print()
    print("| component | CVE | NVD status | source |")
    print("|---|---|---|---|")
    for r in rows:
        print(f"| {r['component']} | {r['cve']} | {r['status'] or ''} | {'+'.join(r['sources'])} |")
print()
EOF
    ;;
_check)
    # Internal: one esp-idf-sbom check of OUT_DIR. scan runs it under a timeout.
    out=$2
    venv="$out/.venv-scan"
    esp_idf_sbom check --vex "$here/vex.json" --format json -o "$out/esp-idf-sbom-check.json" \
        "$out/dragonbreath.spdx" || [ -f "$out/esp-idf-sbom-check.json" ]
    ;;
*)
    echo "usage: $0 create BUILD_DIR OUT_DIR | scan OUT_DIR | nvdpp OUT_DIR" >&2
    exit 2
    ;;
esac
