#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["pyyaml==6.0.4"]
# ///
"""Check the routes of the C source against api/openapi.yaml.

- /api/v3: the build generates the route table from the document (tools/gen_api_v3.py),
  so the source must not register a /api/v3 path by hand.
- The 404 routes: the product source must register "/api/?*" for GET, POST, PUT, PATCH and
  DELETE. Then an unknown /api path gets 404 {"error":"not_found"}, not the page of the
  catch-all GET route "/*" of dc_portal (a client of a removed API version reads an error).
- /api/v1 (the portal routes of dragon-core, not generated): each registration in the
  source must be a path and a method of the document, and the reverse.
- /api/v2: R3 of docs/ui-roadmap.md removed API v2. A registration of a /api/v2 path fails.
- A registration is one line: { .uri = "...", .method = HTTP_X, ... }. A ".uri" line that
  does not have this form fails, so that the check never skips a route.
- The handler budget: httpd.max_uri_handlers of db_portal.c and ROUTES_MAX of pb_httpd.c
  must each keep at least 4 free handlers. The /api/v3 operations of the document count.

Sources: components/*/*.c and main/*.c of --root, and the dc_portal.c of dragon-core
(--portal, default managed_components/dc_portal/dc_portal.c after an ESP-IDF build).

Run: uv run --script tests/check_openapi_routes.py [--root DIR] [--portal FILE]
"""

import argparse
import pathlib
import re
import sys

import yaml

MIN_FREE = 4
METHODS = ("get", "put", "post", "delete", "patch", "options", "head")
URI_LINE = re.compile(r'\.uri\s*=\s*"([^"]*)"')
ROUTE = re.compile(r'\.uri\s*=\s*"([^"]*)"\s*,\s*\.method\s*=\s*HTTP_([A-Z]+)')
V1 = "/api/v1/"
V2 = "/api/v2/"
V3 = "/api/v3/"
NOT_FOUND = "/api/?*"
NOT_FOUND_METHODS = ("GET", "POST", "PUT", "PATCH", "DELETE")


def registrations(path):
    """Return ([(method, uri)], [errors]) for the route lines of one C file."""
    routes, errors = [], []
    for n, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
        uri = URI_LINE.search(line)
        if not uri:
            continue
        m = ROUTE.search(line)
        if not m:
            errors.append(f"{path}:{n}: cannot read the route (put .uri and .method on one line): "
                          f"{uri.group(1)}")
            continue
        routes.append((m.group(2), m.group(1)))
    return routes, errors


def document_routes(doc):
    out = set()
    for path, item in (doc.get("paths") or {}).items():
        for method in METHODS:
            if method in (item or {}):
                out.add((method.upper(), path))
    return out


def define(path, pattern, name):
    m = re.search(pattern, path.read_text(errors="replace"))
    if not m:
        raise SystemExit(f"{path}: no {name}")
    return int(m.group(1))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--root", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[1])
    ap.add_argument("--portal", type=pathlib.Path)
    ap.add_argument("--openapi", type=pathlib.Path)
    args = ap.parse_args(argv)
    root = args.root
    portal = args.portal or root / "managed_components" / "dc_portal" / "dc_portal.c"
    openapi = args.openapi or root / "api" / "openapi.yaml"
    if not portal.is_file():
        raise SystemExit(f"{portal}: not found. Build the firmware first, or give --portal.")

    product_files = sorted(root.glob("components/*/*.c")) + sorted(root.glob("main/*.c"))
    errors = []
    product, everything = [], []
    for f in product_files + [portal]:
        routes, errs = registrations(f)
        errors += errs
        everything += routes
        if f != portal:
            product += routes

    doc_all = document_routes(yaml.safe_load(openapi.read_text()))
    for m, u in sorted(r for r in everything if r[1].startswith(V3) and "*" not in r[1]):
        errors.append(f"{m} {u}: registered by hand. Add it to {openapi.name}: the build "
                      "generates the /api/v3 route table (tools/gen_api_v3.py)")
    for m, u in sorted(r for r in everything if r[1].startswith(V2)):
        errors.append(f"{m} {u}: R3 removed API v2. Add the route to /api/v3 in {openapi.name}")
    for m in NOT_FOUND_METHODS:
        if (m, NOT_FOUND) not in product:
            errors.append(f"{m} {NOT_FOUND}: not registered in the product source. An unknown /api "
                          "path then gets the page of the catch-all, not 404 not_found")
    source = {(m, u) for m, u in everything if u.startswith(V1) and "*" not in u}
    doc = {(m, u) for m, u in doc_all if u.startswith(V1)}
    for m, u in sorted(source - doc, key=lambda r: (r[1], r[0])):
        errors.append(f"{m} {u}: registered in the source, not in {openapi.name}")
    for m, u in sorted(doc - source, key=lambda r: (r[1], r[0])):
        errors.append(f"{m} {u}: in {openapi.name}, not registered in the source")
    generated = sorted(r for r in doc_all if r[1].startswith(V3))
    everything += generated
    product += generated

    max_handlers = define(root / "components" / "db_portal" / "db_portal.c",
                          r"httpd\.max_uri_handlers\s*=\s*(\d+)", "httpd.max_uri_handlers")
    if max_handlers - len(everything) < MIN_FREE:
        errors.append(f"httpd.max_uri_handlers is {max_handlers} and {len(everything)} handlers are in use: "
                      f"keep at least {MIN_FREE} free (db_portal.c)")
    routes_max = define(root / "components" / "pb_httpd" / "pb_httpd.c",
                        r"#define\s+ROUTES_MAX\s+(\d+)", "ROUTES_MAX")
    if routes_max - len(product) < MIN_FREE:
        errors.append(f"ROUTES_MAX is {routes_max} and {len(product)} product routes are in use: "
                      f"keep at least {MIN_FREE} free (pb_httpd.c)")

    for e in errors:
        print(e)
    print(f"openapi routes: {len(source)} v1 in the source, {len(doc)} v1 and {len(generated)} v3 "
          "in the document; "
          f"handlers {len(everything)} of {max_handlers}; product routes {len(product)} of {routes_max}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
