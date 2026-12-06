// The settings of the device (roadmap F1): GET and PATCH /api/v3/settings. The device reports
// the limits of each number (C8), so the page checks a field against them before a save. The
// device checks again: its error names the field, and the page shows it next to that field.
import { send, type Schemas } from '../api/client';
import type { RequestResult } from './command.svelte';
import { checkNumber } from './fields';
import { formatTemperature } from './format';
import { t } from './i18n';

export type Settings = Schemas['Settings'];
export type SettingsPatch = Schemas['SettingsPatch'];

/** The settings with a number value and limits. */
export type NumberKey = {
	[K in keyof Settings]: Settings[K] extends Schemas['NumberSetting'] ? K : never;
}[keyof Settings];

/** Send a patch of the settings. The response is the settings after the change. */
export function patchSettings(patch: SettingsPatch): Promise<RequestResult<Settings>> {
	return send('patch', '/api/v3/settings', patch);
}

/**
 * Check number fields against the limits of the device. `integer` tells which keys need a
 * whole number. The values are °C unless `format` is given.
 */
export function checkNumbers<K extends NumberKey>(
	keys: readonly K[],
	values: Record<K, number | null>,
	settings: Settings,
	integer: (key: K) => boolean,
	format: (key: K) => (v: number) => string = () => formatTemperature
): { values: Partial<Record<K, number>>; errors: Partial<Record<K, string>> } {
	const out: Partial<Record<K, number>> = {};
	const errors: Partial<Record<K, string>> = {};
	for (const k of keys) {
		const s = settings[k];
		const c = checkNumber(values[k], { min: s.min, max: s.max, integer: integer(k) }, format(k));
		if (c.ok) out[k] = c.value;
		else errors[k] = c.error;
	}
	return { values: out, errors };
}

/** The text of an `invalid_setting` error for its field. `format` formats the limit. */
export function settingErrorText(error: Schemas['Error'], format: (v: number) => string): string {
	const limit = error.limit ?? null;
	switch (error.constraint) {
		case 'minimum':
			return limit === null ? t('setting.invalid') : t('setting.minimum', { limit: format(limit) });
		case 'maximum':
			return limit === null ? t('setting.invalid') : t('setting.maximum', { limit: format(limit) });
		case 'integer':
			return t('setting.integer');
		case 'follow_order':
			return t('setting.follow_order');
		case 'too_many':
			return t('setting.too_many');
		case 'too_long':
			return limit === null ? t('setting.invalid') : t('setting.too_long', { limit });
		case 'not_custom':
			return t('setting.not_custom');
		case 'unknown_field':
			return t('error.not_found');
		default:
			return t('setting.invalid');
	}
}

/** The fields of a draft whose value differs from the value of the settings. */
export function changed(draft: SettingsPatch, settings: Settings): SettingsPatch {
	const out: Record<string, unknown> = {};
	const current = settings as unknown as Record<string, { value: unknown } | undefined>;
	for (const [key, value] of Object.entries(draft)) {
		if (value !== current[key]?.value) out[key] = value;
	}
	return out;
}
