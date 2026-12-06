import { describe, expect, it } from 'vitest';
import { routeOf, sectionHref } from './route';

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
