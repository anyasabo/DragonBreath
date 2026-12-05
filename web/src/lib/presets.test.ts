import { expect, test } from 'vitest';
import { DRY_PRESETS, dryValues } from './presets';

test('the dry presets of the classic page', () => {
	expect(DRY_PRESETS.map((p) => [p.name, p.target_c, p.hours])).toEqual([
		['PLA', 45, 6],
		['PETG', 65, 4],
		['ABS', 70, 4],
		['Nylon', 55, 8]
	]);
});

test('a preset above the maximum target fills in the maximum', () => {
	const abs = DRY_PRESETS[2];
	if (abs === undefined) throw new Error('no ABS');
	expect(dryValues(abs, 70)).toEqual({ target_c: 70, hours: 4 });
	expect(dryValues(abs, 60)).toEqual({ target_c: 60, hours: 4 });
});
