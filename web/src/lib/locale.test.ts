import { describe, expect, test } from 'vitest';
import { pickLocale } from './locale';

describe('pickLocale', () => {
	test('English with the region of the first language of the browser', () => {
		expect(pickLocale(['de-DE', 'en-US'])).toBe('en-DE');
		expect(pickLocale(['en-GB'])).toBe('en-GB');
	});

	test('a language with no region gets its likely region', () => {
		expect(pickLocale(['de'])).toBe('en-DE');
	});

	test('English if the browser gives no language', () => {
		expect(pickLocale([])).toBe('en');
	});

	test('an invalid tag is skipped', () => {
		expect(pickLocale(['not a tag', 'fr-FR'])).toBe('en-FR');
	});
});
