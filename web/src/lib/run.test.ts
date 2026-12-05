import { describe, expect, test } from 'vitest';
import { runEnd } from './run';

describe('runEnd', () => {
	test('no run', () => {
		expect(runEnd(1000, null, 2000)).toBeNull();
	});

	test('the end is the receive time plus the seconds left, and the time left counts down', () => {
		expect(runEnd(1_000_000, 7200, 1_000_000)).toEqual({ end: 8_200_000, left: 7200 });
		expect(runEnd(1_000_000, 7200, 1_061_000)).toEqual({ end: 8_200_000, left: 7139 });
	});

	test('the time left is never below 0', () => {
		expect(runEnd(0, 1, 5000)?.left).toBe(0);
	});
});
