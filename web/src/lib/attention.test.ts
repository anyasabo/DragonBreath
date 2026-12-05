import { expect, test } from 'vitest';
import { STATES } from '../mocks/fixtures';
import { banners } from './attention';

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
		manual: [],
		manual_over_auto: [],
		dry: [],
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
