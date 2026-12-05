// The two places of the page (roadmap S1), in the hash of the URL. The firmware serves one
// file at /next, so the place cannot be a path.
export type Place = 'dashboard' | 'settings';

export const PLACE_HREF = {
	dashboard: '#/',
	settings: '#/settings'
} as const satisfies Record<Place, string>;

export function placeOf(hash: string): Place {
	return hash === PLACE_HREF.settings ? 'settings' : 'dashboard';
}
