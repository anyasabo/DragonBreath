// Each fixture of api/fixtures/ against its schema of api/openapi.yaml, with ajv. The C2 host
// test checks the same documents with jsonschema (tests/check_api_v3_schema.py). Both read
// the kinds from api/fixture-schemas.json.
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { Ajv2020 } from 'ajv/dist/2020.js';
import addFormats from 'ajv-formats';
import { describe, expect, test } from 'vitest';
import { parse } from 'yaml';

const API = join(import.meta.dirname, '..', '..', '..', 'api');
const FIXTURES = join(API, 'fixtures');

interface Kinds {
	valid: Record<string, string>;
	invalid: Record<string, string>;
}

const kinds = JSON.parse(readFileSync(join(API, 'fixture-schemas.json'), 'utf8')) as Kinds;
const doc = parse(readFileSync(join(API, 'openapi.yaml'), 'utf8')) as object;

function validator(schema: string): (data: unknown) => boolean {
	const ajv = new Ajv2020({ strict: false, allErrors: true });
	addFormats(ajv);
	ajv.addSchema(doc, 'openapi');
	const validate = ajv.compile({ $ref: `openapi#/components/schemas/${schema}` });
	return (data) => validate(data);
}

function documents(kind: string): [string, unknown][] {
	const dir = join(FIXTURES, kind);
	return readdirSync(dir)
		.filter((f) => f.endsWith('.json'))
		.map((f) => [f, JSON.parse(readFileSync(join(dir, f), 'utf8'))]);
}

describe('api/fixtures', () => {
	test('each directory has a kind', () => {
		const dirs = readdirSync(FIXTURES, { withFileTypes: true })
			.filter((d) => d.isDirectory())
			.map((d) => d.name);
		const known = [...Object.keys(kinds.valid), ...Object.keys(kinds.invalid)];
		expect(dirs.filter((d) => !known.includes(d))).toEqual([]);
	});

	for (const [kind, schema] of Object.entries(kinds.valid)) {
		test(`${kind} matches ${schema}`, () => {
			const valid = validator(schema);
			const docs = documents(kind);
			expect(docs.length).toBeGreaterThan(0);
			expect(docs.filter(([, d]) => !valid(d)).map(([f]) => f)).toEqual([]);
		});
	}

	for (const [kind, schema] of Object.entries(kinds.invalid)) {
		test(`${kind} fails ${schema}`, () => {
			const valid = validator(schema);
			expect(
				documents(kind)
					.filter(([, d]) => valid(d))
					.map(([f]) => f)
			).toEqual([]);
		});
	}

	test('a state with a number as the mode fails', () => {
		const valid = validator('State');
		const off = documents('state').find(([f]) => f === 'off.json');
		expect(off).toBeDefined();
		expect(valid({ ...(off?.[1] as object), mode: 3 })).toBe(false);
	});
});
