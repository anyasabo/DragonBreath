// All user text comes from the message catalog (CLAUDE.md). ESLint has no rule that finds a
// text in Svelte markup, so this test parses each .svelte file with the Svelte compiler. It
// fails on a text node with a letter, and on a static attribute with a letter that a person
// sees or hears (aria-label, title, alt, placeholder, label).
import { readFileSync, readdirSync } from 'node:fs';
import { join, relative } from 'node:path';
import { parse } from 'svelte/compiler';
import { describe, expect, test } from 'vitest';

const SRC = join(import.meta.dirname, '..', '..');
const LETTER = /\p{L}/u;
const TEXT_ATTRIBUTES = new Set([
	'aria-label',
	'aria-description',
	'title',
	'alt',
	'placeholder',
	'label'
]);

interface Node {
	type?: unknown;
	data?: unknown;
	name?: unknown;
	value?: unknown;
	start?: unknown;
	[key: string]: unknown;
}

function isNode(v: unknown): v is Node {
	return typeof v === 'object' && v !== null;
}

/** The raw texts of a component: "LINE: TEXT". */
export function rawTexts(source: string): string[] {
	const ast = parse(source, { modern: true });
	const found: string[] = [];
	const lineOf = (pos: unknown): number =>
		typeof pos === 'number' ? source.slice(0, pos).split('\n').length : 0;
	const walk = (node: unknown, inStyleOrScript: boolean): void => {
		if (Array.isArray(node)) {
			for (const n of node) walk(n, inStyleOrScript);
			return;
		}
		if (!isNode(node)) return;
		if (node.type === 'Text' && typeof node.data === 'string' && LETTER.test(node.data)) {
			found.push(`${String(lineOf(node.start))}: ${node.data.trim()}`);
		}
		if (node.type === 'Attribute') {
			if (!(typeof node.name === 'string' && TEXT_ATTRIBUTES.has(node.name))) return;
			if (!Array.isArray(node.value)) return;
			for (const part of node.value) {
				if (
					isNode(part) &&
					part.type === 'Text' &&
					typeof part.data === 'string' &&
					LETTER.test(part.data)
				) {
					found.push(`${String(lineOf(part.start))}: ${node.name}="${part.data}"`);
				}
			}
			return;
		}
		for (const [key, child] of Object.entries(node)) {
			if (key === 'parent') continue;
			walk(child, inStyleOrScript);
		}
	};
	walk(ast.fragment, false);
	return found;
}

function svelteFiles(dir: string): string[] {
	return readdirSync(dir, { withFileTypes: true }).flatMap((e) => {
		const path = join(dir, e.name);
		if (e.isDirectory()) return svelteFiles(path);
		return e.name.endsWith('.svelte') ? [path] : [];
	});
}

describe('raw text in components', () => {
	test('finds a text in the markup', () => {
		expect(rawTexts('<p>Heating</p>')).toEqual(['1: Heating']);
	});

	test('finds a text in an accessible attribute', () => {
		expect(rawTexts('<button aria-label="Close">{x}</button>')).toEqual(['1: aria-label="Close"']);
	});

	test('accepts expressions, numbers and symbols', () => {
		expect(rawTexts('<p>{t(\'app.title\')} – 42 %</p><b class="x">{y}</b>')).toEqual([]);
	});

	test('the components of src/ have no raw text', () => {
		const found = svelteFiles(SRC).flatMap((f) =>
			rawTexts(readFileSync(f, 'utf8')).map((r) => `${relative(SRC, f)}:${r}`)
		);
		expect(found).toEqual([]);
	});
});
