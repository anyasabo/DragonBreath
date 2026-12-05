import { afterEach, describe, expect, test, vi } from 'vitest';
import { formatClock, formatDuration, formatSeconds, formatTemperature } from './format';

describe('format', () => {
	test('temperatures in °C and °F', () => {
		expect(formatTemperature(48.9)).toBe('48.9°C');
		expect(formatTemperature(60, 'f')).toBe('140°F');
	});

	test('clock times', () => {
		expect(formatClock(new Date(2026, 11, 5, 21, 30))).toBe('9:30 PM');
	});

	test('ages in seconds', () => {
		expect(formatSeconds(25.9)).toBe('25 sec');
		expect(formatSeconds(-1)).toBe('0 sec');
	});

	test('durations', () => {
		expect(formatDuration(125 * 60 + 59)).toBe('2 hr, 5 min');
		expect(formatDuration(59)).toBe('0 min');
		expect(formatDuration(-5)).toBe('0 min');
	});

	describe('without Intl.DurationFormat', () => {
		afterEach(() => {
			vi.unstubAllGlobals();
		});

		test('durations use hours and minutes', () => {
			// Only the fallback uses ListFormat: the spy proves that the fallback ran.
			const RealListFormat = Intl.ListFormat;
			const listFormat = vi.fn(function (
				this: unknown,
				...args: ConstructorParameters<typeof Intl.ListFormat>
			) {
				return new RealListFormat(...args);
			});
			vi.stubGlobal(
				'Intl',
				Object.create(Intl, {
					DurationFormat: { value: undefined },
					ListFormat: { value: listFormat }
				})
			);
			expect(formatDuration(125 * 60)).toBe('2 hr, 5 min');
			expect(formatDuration(59)).toBe('0 min');
			expect(listFormat).toHaveBeenCalledTimes(2);
		});
	});
});
