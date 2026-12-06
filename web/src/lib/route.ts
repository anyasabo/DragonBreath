// The two places of the page (roadmap S1), in the hash of the URL. The firmware serves one
// file at /next, so the place cannot be a path. `#/settings/GROUP` opens Settings at a group.
export type Place = 'dashboard' | 'settings';

export const PLACE_HREF = {
	dashboard: '#/',
	settings: '#/settings'
} as const satisfies Record<Place, string>;

export interface Route {
	place: Place;
	/** The id of a settings group to show, or null. */
	group: string | null;
}

export function routeOf(hash: string): Route {
	if (hash === PLACE_HREF.settings) return { place: 'settings', group: null };
	const m = /^#\/settings\/([a-z-]+)$/.exec(hash);
	if (m?.[1] !== undefined) return { place: 'settings', group: m[1] };
	return { place: 'dashboard', group: null };
}

/** The link to a settings group. */
export function groupHref(group: string): string {
	return `${PLACE_HREF.settings}/${group}`;
}
