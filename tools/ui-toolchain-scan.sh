#!/bin/sh
# The SBOM and the audit of the UI toolchain (roadmap B10): all the npm packages of the lock,
# also the dev dependencies (Vite, the Svelte compiler, Playwright). `mise run check:ui-toolchain`
# runs it, in CI (the job ui) and locally.
#   sh tools/ui-toolchain-scan.sh [UI_DIR=web] [OUT_DIR=ui-toolchain]
# It writes OUT_DIR/ui-toolchain.cdx.json (CycloneDX, from the lock) and OUT_DIR/summary.md with
# the Grype and npm audit findings. If GITHUB_STEP_SUMMARY is set, it adds the summary there.
# A finding is a warning: the script exits 0 (owner rule: an advisory does not fail the build).
# A scan that cannot run (no network) is also a warning. Only a failed SBOM fails the script.
set -eu
ui=${1:-web}
out=${2:-ui-toolchain}
mkdir -p "$out"
sbom="$out/ui-toolchain.cdx.json"
summary="$out/summary.md"

(cd "$ui" && npm sbom --sbom-format cyclonedx --package-lock-only) > "$sbom"
count=$(python3 -c 'import json,sys; print(len(json.load(open(sys.argv[1])).get("components", [])))' "$sbom")
{
    echo "## UI toolchain"
    echo
    echo "- SBOM: $count npm packages of \`$ui/package-lock.json\` (\`$sbom\`)."
} > "$summary"

if command -v grype >/dev/null 2>&1; then
    if grype "sbom:$sbom" -q -o table > "$out/grype.txt" 2> "$out/grype.err"; then
        findings=$(($(wc -l < "$out/grype.txt") - 1))
        [ "$findings" -lt 0 ] && findings=0
        echo "- Grype: $findings findings." >> "$summary"
        if [ "$findings" -gt 0 ]; then
            { echo; echo '```'; cat "$out/grype.txt"; echo '```'; } >> "$summary"
        fi
    else
        echo "- Grype: not run ($(tail -1 "$out/grype.err"))." >> "$summary"
    fi
else
    echo "- Grype: not run (not on PATH: mise install)." >> "$summary"
fi

audit_rc=0
(cd "$ui" && npm audit --package-lock-only --json) > "$out/npm-audit.json" 2> "$out/npm-audit.err" || audit_rc=$?
# npm audit exits 1 when it finds an advisory. Its JSON then has "vulnerabilities".
python3 -I - "$out/npm-audit.json" "$audit_rc" "$out/npm-audit.err" >> "$summary" <<'PY'
import json, sys
path, rc, err = sys.argv[1], int(sys.argv[2]), sys.argv[3]
try:
    report = json.load(open(path))
    vulns = report["vulnerabilities"]
except (OSError, ValueError, KeyError):
    lines = [l.strip() for l in open(err, errors="replace") if l.strip()]
    print(f"- npm audit: not run (exit {rc}: {lines[-1] if lines else 'no error text'}).")
    sys.exit(0)
print(f"- npm audit: {len(vulns)} packages with an advisory.")
for name, v in sorted(vulns.items()):
    titles = sorted({a["title"] for a in v.get("via", []) if isinstance(a, dict)})
    print(f"  - {name} ({v.get('severity')}): {'; '.join(titles) or 'through ' + ', '.join(str(a) for a in v.get('via', []))}")
PY

cat "$summary"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    cat "$summary" >> "$GITHUB_STEP_SUMMARY"
fi
