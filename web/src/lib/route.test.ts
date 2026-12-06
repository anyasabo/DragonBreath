import { describe, expect, it } from 'vitest';
import { leavesSection, routeOf, sectionHref } from './route';

describe('routeOf', () => {
	it('finds the place, the section and the group', () => {
		expect(routeOf('')).toEqual({ place: 'dashboard', section: null, group: null });
		expect(routeOf('#/')).toEqual({ place: 'dashboard', section: null, group: null });
		expect(routeOf('#/settings')).toEqual({ place: 'settings', section: null, group: null });
		expect(routeOf(sectionHref('sensors'))).toEqual({
			place: 'settings',
			section: 'sensors',
			group: null
		});
		expect(routeOf(sectionHref('network', 'services'))).toEqual({
			place: 'settings',
			section: 'network',
			group: 'services'
		});
	});

	it('opens the section of a group for a link of the one-page Settings (before D40)', () => {
		const old = (group: string): unknown => routeOf(`#/settings/${group}`);
		expect(old('services')).toEqual({ place: 'settings', section: 'network', group: 'services' });
		expect(old('safety')).toEqual({ place: 'settings', section: 'heating', group: 'safety' });
		expect(old('auto-settings')).toEqual({
			place: 'settings',
			section: 'heating',
			group: 'auto-settings'
		});
		expect(old('zones')).toEqual({ place: 'settings', section: 'heating', group: 'zones' });
		expect(old('firmware')).toEqual({ place: 'settings', section: 'device', group: 'firmware' });
	});

	it('gives the list of the sections for an unknown section', () => {
		expect(routeOf('#/settings/other')).toEqual({ place: 'settings', section: null, group: null });
	});

	it('gives the dashboard for an unknown hash', () => {
		expect(routeOf('#/settings/')).toEqual({ place: 'dashboard', section: null, group: null });
		expect(routeOf('#/other')).toEqual({ place: 'dashboard', section: null, group: null });
	});
});

describe('sectionHref', () => {
	it('gives the link of a section and of a group in it', () => {
		expect(sectionHref('heating')).toBe('#/settings/heating');
		expect(sectionHref('network', 'services')).toBe('#/settings/network/services');
	});
});

describe('leavesSection', () => {
	const r = (hash: string) => routeOf(hash);
	it('is true for another section, the list and another place', () => {
		expect(leavesSection(r('#/settings/heating'), r('#/settings/sensors'))).toBe(true);
		expect(leavesSection(r('#/settings/heating'), r('#/settings'))).toBe(true);
		expect(leavesSection(r('#/settings/heating'), r('#/'))).toBe(true);
	});
	it('is false for a group of the same section and outside a section', () => {
		expect(leavesSection(r('#/settings/heating'), r('#/settings/heating/zones'))).toBe(false);
		expect(leavesSection(r('#/settings'), r('#/settings/heating'))).toBe(false);
		expect(leavesSection(r('#/'), r('#/settings'))).toBe(false);
	});
});
