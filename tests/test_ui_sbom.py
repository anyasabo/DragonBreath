"""Tests of tools/sbom/ui_manifests.py: the npm packages of the page in the image SBOM (roadmap B9).

The script writes an esp-idf-sbom manifest for each package of web/dist/bundle-packages.json,
and the sbom.yml of components/db_ui that lists them. A license that
tools/sbom/license-policy.json does not allow fails the script, so a copyleft or unknown
license stops the firmware build.
"""

import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools" / "sbom" / "ui_manifests.py"

SVELTE = {"name": "svelte", "version": "5.60.2", "license": "MIT", "purl": "pkg:npm/svelte@5.60.2",
          "url": "https://svelte.dev", "supplier": "Organization: sveltejs"}


def run(packages):
    tmp = tempfile.TemporaryDirectory()
    d = pathlib.Path(tmp.name)
    (d / "bundle-packages.json").write_text(json.dumps(packages))
    out = d / "component"
    out.mkdir()
    (out / "sbom_old.yml").write_text("name: old\n")
    r = subprocess.run([sys.executable, "-I", str(SCRIPT), str(d / "bundle-packages.json"), str(out)],
                       capture_output=True, text=True, check=False)
    return r, out, tmp


class UiSbomTest(unittest.TestCase):
    def test_a_gpl_package_fails(self):
        gpl = dict(SVELTE, name="copyleft-lib", license="GPL-3.0-only", purl="pkg:npm/copyleft-lib@1.0.0")
        r, _, tmp = run([SVELTE, gpl])
        tmp.cleanup()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("copyleft-lib", r.stderr)
        self.assertIn("GPL-3.0-only", r.stderr)

    def test_an_unknown_license_fails(self):
        r, _, tmp = run([dict(SVELTE, license="LicenseRef-Unknown")])
        tmp.cleanup()
        self.assertNotEqual(r.returncode, 0)

    def test_the_manifests(self):
        r, out, tmp = run([SVELTE, dict(SVELTE, name="@scope/lib", purl="pkg:npm/%40scope/lib@5.60.2",
                                        license="MIT OR GPL-3.0-only")])
        try:
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(sorted(p.name for p in out.iterdir()),
                             ["sbom.yml", "sbom_npm_scope_lib.yml", "sbom_npm_svelte.yml"])
            svelte = (out / "sbom_npm_svelte.yml").read_text()
            for line in ('name: "svelte"', 'version: "5.60.2"', 'license: "MIT"', 'purl: "pkg:npm/svelte@5.60.2"',
                         'url: "https://svelte.dev"', 'supplier: "Organization: sveltejs"'):
                self.assertIn(line, svelte)
            sbom = (out / "sbom.yml").read_text()
            self.assertIn("virtpackages:\n  - sbom_npm_scope_lib.yml\n  - sbom_npm_svelte.yml\n", sbom)
            self.assertIn('license: "MIT"', sbom)
        finally:
            tmp.cleanup()


if __name__ == "__main__":
    unittest.main()
