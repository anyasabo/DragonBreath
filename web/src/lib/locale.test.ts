import { describe, expect, test } from 'vitest';
import { pickLocale } from './locale';

describe('pickLocale', () => {
	test('the first language of the browser', () => {
		expect(pickLocale(['de-DE', 'en-US'])).toBe('de-DE');
	});

	test('English if the browser gives no language', () => {
		expect(pickLocale([])).toBe('en');
	});

	test('an invalid tag is skipped', () => {
		expect(pickLocale(['not a tag', 'fr-FR'])).toBe('fr-FR');
	});
});
