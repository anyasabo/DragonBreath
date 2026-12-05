// The check of a number field of a mode panel. The device checks again (C7). The page checks
// first, so that the error is next to its field.
import { t } from './i18n';

export interface NumberRule {
	min: number;
	max: number;
	integer: boolean;
}

/** The value of a field, or the text of its error. */
export function checkNumber(
	raw: number | null | undefined,
	rule: NumberRule,
	format: (v: number) => string
): { ok: true; value: number } | { ok: false; error: string } {
	const range = { min: format(rule.min), max: format(rule.max) };
	if (raw === null || raw === undefined || !Number.isFinite(raw)) {
		return { ok: false, error: t('field.required', range) };
	}
	if (raw < rule.min || raw > rule.max) return { ok: false, error: t('field.range', range) };
	if (rule.integer && !Number.isInteger(raw)) {
		return { ok: false, error: t('field.integer', range) };
	}
	return { ok: true, value: raw };
}
