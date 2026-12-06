// The settings of the device (roadmap F1): GET and PATCH /api/v3/settings. The device reports
// the limits of each number (C8), so the page checks a field against them before a save. The
// device checks again: its error names the field, and the page shows it next to that field.
import type { Schemas } from '../api/client';
import { t } from './i18n';

export type Settings = Schemas['Settings'];
export type SettingsPatch = Schemas['SettingsPatch'];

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

/** The fields of a patch whose value differs from the settings. */
export function changed<K extends keyof SettingsPatch>(
	draft: Pick<Required<SettingsPatch>, K>,
	current: Record<K, unknown>
): SettingsPatch {
	const out: Record<string, unknown> = {};
	for (const key of Object.keys(draft) as K[]) {
		if (draft[key] !== current[key]) out[key] = draft[key];
	}
	return out;
}
