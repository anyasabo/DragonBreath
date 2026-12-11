import { expect, test } from 'vitest';
import { STATES } from '../mocks/fixtures';
import { banners, cleanRestart } from './attention';

test('the banners of each fixture', () => {
	const got = Object.fromEntries(Object.entries(STATES).map(([name, doc]) => [name, banners(doc)]));
	expect(got).toEqual({
		off: [],
		off_printing: ['print'],
		off_klipper: [],
		off_klipper_helper: [],
		restarted: ['restart'],
		first_heat_wrong_roles: ['first_heat'],
		auto_armed: [],
		auto_heating: [],
		auto_holding: [],
		manual: [],
		manual_over_auto: [],
		dry: [],
		fan_only: [],
		fault: ['fault'],
		inhibited: ['inhibited'],
		setup_ap: []
	});
});

test('a print in AUTO and a print with a fault show no print banner', () => {
	const doc = structuredClone(STATES.off_printing);
	doc.mode = 'auto';
	expect(banners(doc)).toEqual([]);
	doc.mode = 'off';
	doc.safety.fault_latched = true;
	expect(banners(doc)).toEqual(['fault']);
});

test('a restart after a crash, a watchdog or a low voltage needs attention', () => {
	expect(cleanRestart('poweron')).toBe(true);
	expect(cleanRestart('sw')).toBe(true);
	expect(cleanRestart('ext')).toBe(true);
	for (const r of ['unknown', 'panic', 'int_wdt', 'task_wdt', 'wdt', 'brownout'] as const) {
		expect(cleanRestart(r)).toBe(false);
	}
});
