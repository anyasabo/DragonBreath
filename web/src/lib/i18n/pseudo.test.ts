import { describe, expect, test } from 'vitest';
import { en } from './en';
import { pseudoCatalog, pseudoText, rawWords } from './pseudo';

describe('pseudo-localization (T1)', () => {
	test('a text gets accents, brackets and 40 % more length', () => {
		const text = pseudoText('Turn off');
		expect(text.startsWith('⟦Ţûŕñ öƒƒ')).toBe(true);
		expect(text.endsWith('⟧')).toBe(true);
		expect(text.length).toBeGreaterThanOrEqual(Math.ceil('Turn off'.length * 1.4) + 2);
		expect(text).not.toMatch(/[A-Za-z]/);
	});

	test('the names of the values stay', () => {
		expect(pseudoText('Join {ssid}?')).toMatch(/^⟦Ĵöîñ \{ssid\}\?/);
	});

	test('each message and each plural form of the catalog is converted', () => {
		const pseudo = pseudoCatalog(en);
		expect(Object.keys(pseudo)).toEqual(Object.keys(en));
		for (const message of Object.values(pseudo)) {
			const forms = typeof message === 'string' ? [message] : Object.values(message);
			for (const form of forms) expect(form).toMatch(/^⟦.*⟧$/s);
		}
	});

	test('a text that is not in the catalog is found', () => {
		const allowed = new Set(['HomeNet']);
		expect(rawWords(`${pseudoText('Status')} 24.3°C HomeNet`, allowed, ['°C'])).toEqual([]);
		expect(rawWords(`${pseudoText('Mode')} Off`, allowed, [])).toEqual(['Off']);
		// A message in a message.
		const inner = pseudoText('Failed: {error}').replace('{error}', pseudoText('Timeout'));
		expect(rawWords(inner, allowed, [])).toEqual([]);
	});
});
