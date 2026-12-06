// The two places of the page (roadmap S1), in the hash of the URL. The firmware serves one
// file at /next, so the place cannot be a path.
// Settings has one page for each section (D40): `#/settings` is the list of the sections,
// `#/settings/SECTION` a section, and `#/settings/SECTION/GROUP` a group of a section.
export type Place = 'dashboard' | 'settings';

export const PLACE_HREF = {
	dashboard: '#/',
	settings: '#/settings'
} as const satisfies Record<Place, string>;

/** The sections of Settings, in the order of the list. */
export const SECTIONS = ['heating', 'sensors', 'network', 'security', 'device', 'log'] as const;
export type Section = (typeof SECTIONS)[number];

export interface Route {
	place: Place;
	/** The section of Settings to show, or null for the list of the sections. */
	section: Section | null;
	/** The id of a group of the section to put the focus on, or null. */
	group: string | null;
}

function isSection(s: string): s is Section {
	return (SECTIONS as readonly string[]).includes(s);
}

export function routeOf(hash: string): Route {
	if (hash === PLACE_HREF.settings) return { place: 'settings', section: null, group: null };
	const m = /^#\/settings\/([a-z-]+)(?:\/([a-z-]+))?$/.exec(hash);
	if (m?.[1] !== undefined) {
		if (!isSection(m[1])) return { place: 'settings', section: null, group: null };
		return { place: 'settings', section: m[1], group: m[2] ?? null };
	}
	return { place: 'dashboard', section: null, group: null };
}

/** The link to a section of Settings, or to a group of it. */
export function sectionHref(section: Section, group?: string): string {
	return `${PLACE_HREF.settings}/${section}${group === undefined ? '' : `/${group}`}`;
}
