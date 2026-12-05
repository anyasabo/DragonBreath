#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["jsonschema==4.26.0", "pyyaml==6.0.4"]
# ///
"""Check API v3 documents against the schemas of api/openapi.yaml.

    uv run --script tests/check_api_v3_schema.py api/openapi.yaml DIR

DIR/KIND/NAME.json is checked against components.schemas[SCHEMAS[KIND]]. A document
of a kind in INVALID must fail its schema: the bodies that the firmware rejects, so
that the parser and the schema agree. The check
also fails if an object schema of /api/v3 (all schemas whose name does not start
with "V1") allows other properties: each one must have additionalProperties: false
(or unevaluatedProperties: false around a oneOf), so that a field that the document
does not list fails the check.
"""

import json
import pathlib
import sys

import jsonschema
import referencing
import yaml
from referencing.jsonschema import DRAFT202012

# The directory of a document kind -> its schema in components.schemas.
SCHEMAS = {
    "state": "State",
    "info": "Info",
    "command": "CommandRequest",
    "command_response": "CommandResponse",
    "error": "Error",
    "settings": "Settings",
    "settings_patch": "SettingsPatch",
    "zones": "Zones",
    "zones_put": "ZonesPut",
    "logs": "Logs",
}
# The kinds that must fail their schema.
INVALID = {
    "command_invalid": "CommandRequest",
    "settings_patch_invalid": "SettingsPatch",
    "zones_put_invalid": "ZonesPut",
}


def open_objects(node, where):
    """Yield the paths of object schemas that do not set additionalProperties: false or
    unevaluatedProperties: false. if, then and else are conditions: they add rules to
    the object around them, which has the shape."""
    if isinstance(node, dict):
        is_object = node.get("type") == "object" or "properties" in node
        closed = (node.get("additionalProperties") is False
                  or node.get("unevaluatedProperties") is False)
        if is_object and not closed:
            yield where
        for k, v in node.items():
            if k in ("if", "then", "else"):
                continue
            yield from open_objects(v, f"{where}.{k}")
    elif isinstance(node, list):
        for i, v in enumerate(node):
            yield from open_objects(v, f"{where}[{i}]")


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    doc = yaml.safe_load(pathlib.Path(argv[1]).read_text())
    root = pathlib.Path(argv[2])
    schemas = doc["components"]["schemas"]
    errors = []
    for name, schema in schemas.items():
        if not name.startswith("V1"):
            errors += [f"components.schemas{p[len('x'):]}: set additionalProperties: false"
                       for p in open_objects(schema, f"x.{name}")]

    resource = referencing.Resource.from_contents(doc, default_specification=DRAFT202012)
    registry = referencing.Registry().with_resource("urn:dragonbreath:openapi", resource)
    checked = 0
    for kind_dir in sorted(p for p in root.iterdir() if p.is_dir()):
        must_fail = kind_dir.name in INVALID
        schema_name = INVALID.get(kind_dir.name) or SCHEMAS.get(kind_dir.name)
        if schema_name is None:
            errors.append(f"{kind_dir}: no schema for the kind {kind_dir.name!r} (SCHEMAS)")
            continue
        validator = jsonschema.Draft202012Validator(
            {"$ref": f"urn:dragonbreath:openapi#/components/schemas/{schema_name}"},
            registry=registry, format_checker=jsonschema.FormatChecker())
        for f in sorted(kind_dir.glob("*.json")):
            checked += 1
            if must_fail:
                if validator.is_valid(json.loads(f.read_text())):
                    errors.append(f"{f.relative_to(root)}: the firmware rejects it, "
                                  f"but it matches {schema_name}")
                continue
            for e in validator.iter_errors(json.loads(f.read_text())):
                where = "/".join(str(x) for x in e.absolute_path) or "(document)"
                errors.append(f"{f.relative_to(root)}: {where}: {e.message}")
    for e in errors:
        print(e)
    print(f"api v3 schema check: {checked} documents, {len(errors)} errors")
    return 1 if errors or checked == 0 else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
