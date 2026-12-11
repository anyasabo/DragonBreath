"""Tests of tests/check_openapi_routes.py (the routes of the C source against api/openapi.yaml)
and of tests/openapi_breaking.sh (oasdiff against the document of the last release tag).

The route check needs PyYAML. It runs with `uv run --script`, which reads its PEP 723 block.
The breaking-change test needs oasdiff (mise.toml): $OASDIFF or PATH. Run it with
`mise run test:python`.
"""

import os
import pathlib
import shutil
import subprocess
import tempfile
import textwrap
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECK = ROOT / "tests" / "check_openapi_routes.py"

PORTAL = """\
static const httpd_uri_t builtins[] = {
    { .uri = "/api/v1/system/logs", .method = HTTP_GET, .handler = logs_get },
    { .uri = "/", .method = HTTP_GET, .handler = spa_get },
};
static const httpd_uri_t catchall = { .uri = "/*", .method = HTTP_GET, .handler = spa_get };
"""

# The /api/v3 routes come from the document (tools/gen_api_v3.py). The source has
# only the 404 routes.
NOT_FOUND = "".join(
    f'    {{ .uri = "/api/?*", .method = HTTP_{m}, .handler = not_found }},\n'
    for m in ("GET", "POST", "PUT", "PATCH", "DELETE"))
HTTPD = "#define ROUTES_MAX 48\n" + NOT_FOUND

DB_PORTAL = "    httpd.max_uri_handlers = 48;\n"

DOC = """\
openapi: 3.1.0
info: {title: t, version: 3.0.0}
paths:
  /api/v3/state:
    get:
      responses: {'200': {description: ok}}
  /api/v1/system/logs:
    get:
      responses: {'200': {description: ok}}
"""


def run(root, extra=()):
    uv = shutil.which("uv")
    if uv is None:
        raise unittest.SkipTest("uv is not installed")
    return subprocess.run(
        [uv, "run", "--quiet", "--script", str(CHECK), "--root", str(root),
         "--portal", str(root / "dc_portal.c"), *extra],
        capture_output=True, text=True)


class RouteCheckTest(unittest.TestCase):
    def tree(self, doc=DOC, httpd=HTTPD, portal=PORTAL, db_portal=DB_PORTAL):
        d = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, d)
        (d / "api").mkdir()
        (d / "api" / "openapi.yaml").write_text(textwrap.dedent(doc))
        (d / "components" / "pb_httpd").mkdir(parents=True)
        (d / "components" / "pb_httpd" / "pb_httpd.c").write_text(httpd)
        (d / "components" / "db_portal").mkdir(parents=True)
        (d / "components" / "db_portal" / "db_portal.c").write_text(db_portal)
        (d / "dc_portal.c").write_text(portal)
        return d

    def test_same_routes_pass(self):
        r = run(self.tree())
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_v3_route_by_hand_fails(self):
        # A /api/v3 route must come from the document, so a registration in the
        # source fails, also if the document has the path.
        httpd = HTTPD + 'httpd_uri_t state = { .uri = "/api/v3/state", .method = HTTP_GET, .handler = state_get };\n'
        r = run(self.tree(httpd=httpd))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("GET /api/v3/state", r.stdout + r.stderr)

    def test_v1_route_in_document_not_in_source_fails(self):
        doc = DOC + "  /api/v1/system/other:\n    get:\n      responses: {'200': {description: ok}}\n"
        r = run(self.tree(doc=doc))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("GET /api/v1/system/other", r.stdout + r.stderr)

    def test_v1_method_counts(self):
        doc = DOC.replace("  /api/v1/system/logs:\n    get:", "  /api/v1/system/logs:\n    post:")
        r = run(self.tree(doc=doc))
        self.assertNotEqual(r.returncode, 0)

    def test_v1_route_of_the_portal_counts(self):
        portal = PORTAL.replace("/api/v1/system/logs", "/api/v1/system/other")
        r = run(self.tree(portal=portal))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("/api/v1/system/other", r.stdout + r.stderr)

    def test_other_routes_are_not_compared(self):
        httpd = HTTPD + 'httpd_uri_t diag = { .uri = "/diag", .method = HTTP_GET, .handler = x };\n'
        r = run(self.tree(httpd=httpd))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_v2_route_fails(self):
        # R3 removed API v2. A new /api/v2 route fails.
        httpd = HTTPD + 'httpd_uri_t v2 = { .uri = "/api/v2/state", .method = HTTP_GET, .handler = x };\n'
        r = run(self.tree(httpd=httpd))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("GET /api/v2/state", r.stdout + r.stderr)

    def test_missing_api_404_route_fails(self):
        # Without "/api/?*" for each method, an unknown /api path gets the page of the
        # catch-all "/*" (a removed /api/v2 path got 200 text/html).
        for method in ("GET", "POST", "PUT", "PATCH", "DELETE"):
            httpd = HTTPD.replace(f'.method = HTTP_{method},', '.method = HTTP_OPTIONS,')
            r = run(self.tree(httpd=httpd))
            self.assertNotEqual(r.returncode, 0, method)
            self.assertIn(f"{method} /api/?*", r.stdout + r.stderr)
        httpd = HTTPD.replace('"/api/?*"', '"/api/v3/*"')
        r = run(self.tree(httpd=httpd))
        self.assertNotEqual(r.returncode, 0)

    def test_registration_that_the_check_cannot_read_fails(self):
        httpd = HTTPD + 'httpd_uri_t odd = {\n    .uri = "/api/v1/odd",\n    .method = HTTP_GET };\n'
        r = run(self.tree(httpd=httpd))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("/api/v1/odd", r.stdout + r.stderr)

    def test_fewer_than_four_free_handlers_fails(self):
        # 9 handlers: 3 in the portal file, 5 in pb_httpd.c, 1 v3 operation of the document.
        r = run(self.tree(db_portal="    httpd.max_uri_handlers = 12;\n"))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("max_uri_handlers", r.stdout + r.stderr)
        r = run(self.tree(db_portal="    httpd.max_uri_handlers = 13;\n"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_fewer_than_four_free_product_slots_fails(self):
        r = run(self.tree(httpd=HTTPD.replace("ROUTES_MAX 48", "ROUTES_MAX 5")))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("ROUTES_MAX", r.stdout + r.stderr)


BASE = """\
openapi: 3.1.0
info:
  title: t
  version: VERSION
paths:
  /api/v3/state:
    get:
      responses:
        '200':
          description: ok
          content:
            application/json:
              schema:
                type: object
                required: [mode]
                properties:
                  mode: {type: string}
                  revision: {type: integer}
"""


def oasdiff():
    for c in (os.environ.get("OASDIFF"), shutil.which("oasdiff")):
        if c and os.access(c, os.X_OK):
            return c
    raise unittest.SkipTest("oasdiff is not installed")


class BreakingCheckTest(unittest.TestCase):
    def repo(self, tagged, current):
        tool = oasdiff()
        d = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, d)
        git = ["git", "-C", str(d), "-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false"]
        subprocess.run(["git", "init", "-q", str(d)], check=True)
        (d / "api").mkdir()
        if tagged is not None:
            (d / "api" / "openapi.yaml").write_text(tagged)
            subprocess.run(git + ["add", "api/openapi.yaml"], check=True)
            subprocess.run(git + ["commit", "-q", "-m", "base"], check=True)
            subprocess.run(git + ["tag", "v1.0.0"], check=True)
        (d / "api" / "openapi.yaml").write_text(current)
        return subprocess.run(["sh", str(ROOT / "tests" / "openapi_breaking.sh"), tool, str(d)],
                              capture_output=True, text=True)

    def test_added_field_passes(self):
        doc = BASE.replace("VERSION", "3.0.0")
        r = self.repo(doc, doc.replace("revision: {type: integer}",
                                       "revision: {type: integer}\n                  extra: {type: string}"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_removed_field_fails(self):
        doc = BASE.replace("VERSION", "3.0.0")
        r = self.repo(doc, doc.replace("                  revision: {type: integer}\n", ""))
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_removed_field_with_a_new_major_passes(self):
        r = self.repo(BASE.replace("VERSION", "3.0.0"),
                      BASE.replace("VERSION", "4.0.0").replace("                  revision: {type: integer}\n", ""))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_no_tagged_document_passes(self):
        r = self.repo(None, BASE.replace("VERSION", "3.0.0"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("no release tag", r.stdout)


if __name__ == "__main__":
    unittest.main()
