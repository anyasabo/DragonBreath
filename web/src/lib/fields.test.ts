import { describe, expect, test } from 'vitest';
import { checkNumber } from './fields';

const RULE = { min: 1, max: 24, integer: true };

describe('checkNumber', () => {
	test('a value in the range', () => {
		expect(checkNumber(3, RULE, String)).toEqual({ ok: true, value: 3 });
	});

	test('an empty, a low and a high value tell the range', () => {
		const error = { ok: false, error: 'Enter a value from 1 to 24.' };
		expect(checkNumber(null, RULE, String)).toEqual(error);
		expect(checkNumber(Number.NaN, RULE, String)).toEqual(error);
		expect(checkNumber(0, RULE, String)).toEqual(error);
		expect(checkNumber(25, RULE, String)).toEqual(error);
	});

	test('a fraction for a whole number', () => {
		expect(checkNumber(1.5, RULE, String)).toEqual({
			ok: false,
			error: 'Enter a whole number from 1 to 24.'
		});
		expect(checkNumber(1.5, { ...RULE, integer: false }, String)).toEqual({ ok: true, value: 1.5 });
	});
});
