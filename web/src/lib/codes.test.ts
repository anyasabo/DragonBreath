// T3: each code of api/openapi.yaml that the page shows has a message in the catalog. The
// `satisfies Record<…>` of the maps fails svelte-check for most enums. This test reads the
// contract itself, and also covers the error codes, whose map is partial: a new error code
// would show only "HTTP 409".
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, test } from 'vitest';
import { parse } from 'yaml';
import { ERROR_KEYS } from './command.svelte';
import { faultCause } from './fault';
import { t } from './i18n';
import { settingErrorText } from './settings';
import { en } from './i18n/en';
import {
	ACTION_KEYS,
	ADVICE_KEYS,
	BOOT_RESULT_KEYS,
	FIRST_HEAT_STORED_KEYS,
	FOLLOW_KEYS,
	MODE_KEYS,
	REASON_KEYS,
	RESET_REASON_KEYS,
	SENSOR_KEYS,
	TARGET_KEYS
} from './labels';

interface Doc {
	components: { schemas: Record<string, { enum?: unknown[] } | undefined> };
}

/** The codes of an enum of the contract. */
function codes(doc: Doc, schema: string): string[] {
	const values = doc.components.schemas[schema]?.enum;
	if (values === undefined) throw new Error(`${schema}: no enum in the contract`);
	return values.map(String);
}

/**
 * The problems of a map from codes to catalog keys: a code with no key (except `silent`, the
 * codes that the page does not show as a text), and a key that is not in the catalog.
 */
function missingMessages(
	doc: Doc,
	schema: string,
	keys: Readonly<Record<string, string>>,
	silent: readonly string[] = []
): string[] {
	const problems: string[] = [];
	for (const code of codes(doc, schema)) {
		if (silent.includes(code)) continue;
		const key = keys[code];
		if (key === undefined) problems.push(`${schema}.${code}: no message`);
		else if (!(key in en)) problems.push(`${schema}.${code}: ${key} is not in en.ts`);
	}
	return problems;
}

const contract = parse(
	readFileSync(join(import.meta.dirname, '..', '..', '..', 'api', 'openapi.yaml'), 'utf8')
) as Doc;

describe('a message for each code of the contract', () => {
	test('a new code with no message fails', () => {
		const doc = structuredClone(contract);
		doc.components.schemas['Action']?.enum?.push('melting');
		expect(missingMessages(doc, 'Action', ACTION_KEYS)).toEqual(['Action.melting: no message']);
		expect(missingMessages(doc, 'Action', { ...ACTION_KEYS, off: 'action.gone' })).toContain(
			'Action.off: action.gone is not in en.ts'
		);
	});

	test.each([
		['Action', ACTION_KEYS, []],
		['Mode', MODE_KEYS, []],
		['HeatReason', REASON_KEYS, []],
		// `none` has no target, `ok` and the follow `none` have no text.
		['TargetSource', TARGET_KEYS, ['none']],
		['SensorStatus', SENSOR_KEYS, ['ok']],
		['FollowStatus', FOLLOW_KEYS, ['none']],
		['ResetReason', RESET_REASON_KEYS, []],
		['BootModeResult', BOOT_RESULT_KEYS, []],
		['FirstHeatStored', FIRST_HEAT_STORED_KEYS, []],
		['AdviceCode', ADVICE_KEYS, []],
		// `auth_failed` opens the sign-in form, which has its own text.
		['ErrorCode', ERROR_KEYS, ['auth_failed']]
	] as const)('%s', (schema, keys, silent) => {
		expect(missingMessages(contract, schema, keys, silent)).toEqual([]);
	});

	// settingErrorText() has a generic text for an unknown constraint: a new code must not get it.
	// `type` gets it on purpose: the page sends only values of the correct type.
	test('SettingConstraint: each code has its own text', () => {
		for (const code of codes(contract, 'SettingConstraint').filter((c) => c !== 'type')) {
			const error = { error: 'invalid_setting', constraint: code, limit: 1 };
			const text = settingErrorText(error as Parameters<typeof settingErrorText>[0], String);
			expect(text, code).not.toBe(t('setting.invalid'));
		}
	});

	// faultCause() is a switch with no default: a new code gives undefined.
	test('FaultCode: each code has a cause', () => {
		for (const code of codes(contract, 'FaultCode')) {
			const safety = { code, values: { limit_c: null, timeout_s: null } };
			const cause = faultCause(safety as Parameters<typeof faultCause>[0]) as string | undefined;
			expect(cause, code).toBeTypeOf('string');
		}
	});
});
