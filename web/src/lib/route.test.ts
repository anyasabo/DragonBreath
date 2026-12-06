import { describe, expect, it } from 'vitest';
import { groupHref, routeOf } from './route';

describe('routeOf', () => {
	it('finds the place and the group', () => {
		expect(routeOf('')).toEqual({ place: 'dashboard', group: null });
		expect(routeOf('#/')).toEqual({ place: 'dashboard', group: null });
		expect(routeOf('#/settings')).toEqual({ place: 'settings', group: null });
		expect(routeOf(groupHref('sensors'))).toEqual({ place: 'settings', group: 'sensors' });
	});

	it('gives the dashboard for an unknown hash', () => {
		expect(routeOf('#/settings/')).toEqual({ place: 'dashboard', group: null });
		expect(routeOf('#/other')).toEqual({ place: 'dashboard', group: null });
	});
});
