// Numbers, units and times for the display, with Intl (CLAUDE.md). The API sends °C and
// seconds. The temperature unit is a device setting (D15): the conversion is only for the
// display. A number field and its limits stay in °C (D35): use formatCelsius() for them.
import { LOCALE } from './locale';
import { display } from './unit.svelte';

export type TemperatureUnit = 'c' | 'f';

/** A temperature in the unit of the setting, for example "48.9°C" (en) or "48,9 °C" (de). */
export function formatTemperature(celsius: number, unit: TemperatureUnit = display.unit): string {
	const value = unit === 'f' ? (celsius * 9) / 5 + 32 : celsius;
	return new Intl.NumberFormat(LOCALE, {
		style: 'unit',
		unit: unit === 'f' ? 'fahrenheit' : 'celsius',
		maximumFractionDigits: 1
	}).format(value);
}

/** A temperature in °C: the unit of each number field (D35). */
export function formatCelsius(celsius: number): string {
	return formatTemperature(celsius, 'c');
}

/** A clock time, for example "21:30" or "9:30 PM" (the hour cycle of the locale). */
export function formatClock(date: Date): string {
	return new Intl.DateTimeFormat(LOCALE, { hour: 'numeric', minute: '2-digit' }).format(date);
}

interface DurationFormat {
	format(duration: { hours?: number; minutes?: number }): string;
}
type DurationFormatConstructor = new (
	locale: string,
	options: { style: 'short' | 'long' | 'narrow'; minutesDisplay: 'always' | 'auto' }
) => DurationFormat;

/** A duration in hours and minutes, for example "2 hr, 5 min". Seconds are rounded down. */
export function formatDuration(seconds: number): string {
	const total = Math.max(0, Math.floor(seconds / 60));
	const hours = Math.floor(total / 60);
	const minutes = total % 60;
	const parts = hours > 0 ? { hours, minutes } : { minutes };
	const ctor = (Intl as { DurationFormat?: DurationFormatConstructor }).DurationFormat;
	if (ctor !== undefined) {
		return new ctor(LOCALE, { style: 'short', minutesDisplay: 'always' }).format(parts);
	}
	const unit = (value: number, name: 'hour' | 'minute'): string =>
		new Intl.NumberFormat(LOCALE, { style: 'unit', unit: name, unitDisplay: 'short' }).format(
			value
		);
	const list =
		hours > 0 ? [unit(hours, 'hour'), unit(minutes, 'minute')] : [unit(minutes, 'minute')];
	return new Intl.ListFormat(LOCALE, { style: 'short', type: 'unit' }).format(list);
}

/** A short age in whole seconds, for example "25 sec". */
export function formatSeconds(seconds: number): string {
	return new Intl.NumberFormat(LOCALE, {
		style: 'unit',
		unit: 'second',
		unitDisplay: 'short',
		maximumFractionDigits: 0
	}).format(Math.max(0, Math.floor(seconds)));
}
