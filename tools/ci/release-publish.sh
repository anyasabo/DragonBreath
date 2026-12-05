#!/usr/bin/env bash
# Publish the GitHub release of VERSION with the assets of dist/ and SHA256SUMS.txt.
# The notes are the section of VERSION in CHANGELOG.md and the install text below.
#   GH_TOKEN=... VERSION=v1.2.3 IS_TAG=true bash tools/ci/release-publish.sh
# IS_TAG=false (workflow_dispatch) makes a draft.
set -euo pipefail
# Pull this version's section from CHANGELOG.md (## [x.y.z] .. next ## [).
changelog="$(awk -v v="${VERSION#v}" '
  $0 ~ ("^## \\[" v "\\]") {f=1; next}
  f && /^## \[/ {exit}
  f {print}
' CHANGELOG.md 2>/dev/null || true)"
install="$(cat <<EOF
**Install (no USB — recommended):** on the stock Panda web UI ("Firmware Update"), upload \`dragonbreath-${VERSION}.bin\`. It installs as an app through the stock firmware's own OTA — the stock bootloader/partitions stay in place, so you can revert to Panda later over WiFi.
**Update / revert (already on DragonBreath):** upload \`dragonbreath-${VERSION}.bin\` via \`/fw\`; to return to Panda, upload your stock backup's **app** image via \`/fw\`.
**Recovery only (USB):** from a source checkout, \`uv run tools/flash.py\` (backs up stock first). The full/factory image is not published — build it locally if you need it.

> **Alpha/beta testers:** if your unit was USB-flashed, **restore your stock backup first, then install this via the stock updater** — a stock-layout install can't be reached by OTA from a native-layout one.

| asset | purpose |
|---|---|
| \`dragonbreath-${VERSION}.bin\` | application image — install via stock's OTA, or update/revert via \`/fw\` |
| \`manifest.json\` | provenance (source SHA, ESP-IDF, vendored-core) + per-artifact SHA-256 |
| \`SHA256SUMS.txt\` | \`sha256sum -c SHA256SUMS.txt\` |
| \`dragonbreath-${VERSION}.spdx\` | SBOM (SPDX 2.2) of the components linked into the image |
| \`dragonbreath-${VERSION}.cdx.json\` | the same SBOM as CycloneDX JSON |
| \`dragonbreath-${VERSION}.vex.json\` | OpenVEX: the decision and the reason for each CVE that a scanner reports and that does not apply |
| \`dragonbreath-${VERSION}.esp-idf.vex.json\` | OpenVEX: Espressif's decisions for the ESP-IDF components |
| \`dragonbreath-${VERSION}-licenses.txt\` | licenses and copyright notices of the components in the image |
| \`dependencies.lock\` | exact versions of the managed components (dragon-core and others) |
EOF
)"
if [ -n "$(printf '%s' "$changelog" | tr -d '[:space:]')" ]; then
  notes="${changelog}"$'\n\n'"${install}"
else
  notes="$install"
fi
# Title = just the version, so the GitHub Releases left-nav (which truncates)
# shows the version instead of a row of identical "DragonBreath firmw…".
flags=(--title "${VERSION}" --notes "$notes")
[ "$IS_TAG" = "true" ] || flags+=(--draft)
case "$VERSION" in *alpha*|*beta*|*rc*) flags+=(--prerelease);; esac
# App-only release: the OTA app image is the product. The factory image
# + install bundle are still built (recovery/dev machinery stays in the
# repo) but no longer published — install/revert is app-only over stock OTA.
# SHA256SUMS.txt lists exactly the published assets in this list.
assets=("dragonbreath-${VERSION}.bin" manifest.json "dragonbreath-${VERSION}.spdx" \
        "dragonbreath-${VERSION}.cdx.json" "dragonbreath-${VERSION}.vex.json" \
        "dragonbreath-${VERSION}.esp-idf.vex.json" "dragonbreath-${VERSION}-licenses.txt" \
        dependencies.lock "dragonbreath-${VERSION}-ui.html" "dragonbreath-${VERSION}-ui-headers.json" \
        "dragonbreath-${VERSION}-ui-toolchain.cdx.json")
( cd dist && sha256sum "${assets[@]}" > SHA256SUMS.txt )
gh release create "$VERSION" "${flags[@]}" \
  "${assets[@]/#/dist/}" \
  dist/SHA256SUMS.txt
