import { readFileSync, readdirSync } from 'node:fs';
import { join, relative } from 'node:path';
import { describe, expect, test } from 'vitest';
import { en } from './en';
import { formatMessage, t } from './index';

const SRC = join(import.meta.dirname, '..', '..');

function sources(dir: string): string[] {
	return readdirSync(dir, { withFileTypes: true }).flatMap((e) => {
		const path = join(dir, e.name);
		if (e.isDirectory()) return sources(path);
		const code = /\.(ts|svelte)$/.test(e.name) && !/\.test\.ts$|\.d\.ts$/.test(e.name);
		return code ? [path] : [];
	});
}

describe('the message catalog', () => {
	test('each key is used in the code as a literal', () => {
		const code = sources(SRC)
			.filter((f) => !relative(SRC, f).startsWith(join('lib', 'i18n')))
			.map((f) => readFileSync(f, 'utf8'))
			.join('\n');
		const unused = Object.keys(en).filter(
			(k) => !code.includes(`'${k}'`) && !code.includes(`"${k}"`)
		);
		expect(unused).toEqual([]);
	});

	test('only a fallback sends a person to the classic page', () => {
		// Parity is complete (F9): each setting is on this page. Only the fallback for a product
		// schema that this page cannot read links to the classic page at /classic (R1), until R3
		// removes it.
		const classic = Object.entries(en)
			.filter(([, text]) => JSON.stringify(text).includes('classic page'))
			.map(([key]) => key);
		expect(classic).toEqual(['services.classic']);
	});

	test('t() gives the text of a key', () => {
		expect(t('app.title')).toBe('DragonBreath');
	});

	test('named values and plural forms', () => {
		const hours = { one: '{count} hour left of {name}', other: '{count} hours left of {name}' };
		expect(formatMessage(hours, { count: 1, name: 'Dry' })).toBe('1 hour left of Dry');
		expect(formatMessage(hours, { count: 1200, name: 'Dry' })).toBe('1,200 hours left of Dry');
		expect(formatMessage('Target {value}', { value: '48 °C' })).toBe('Target 48 °C');
	});
});
