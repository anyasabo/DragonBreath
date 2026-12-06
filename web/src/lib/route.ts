// The two places of the page (roadmap S1), in the hash of the URL. The firmware serves one
// file at "/", "/next" and each path of the captive portal (R1), so the place cannot be a path.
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

/**
 * The groups of the one-page Settings before D40 that are not a section: an old link or a
 * bookmark `#/settings/GROUP` opens the section of the group.
 */
const OLD_GROUPS: Record<string, Section> = {
	safety: 'heating',
	'auto-settings': 'heating',
	zones: 'heating',
	services: 'network',
	firmware: 'device'
};

function isSection(s: string): s is Section {
	return (SECTIONS as readonly string[]).includes(s);
}

export function routeOf(hash: string): Route {
	if (hash === PLACE_HREF.settings) return { place: 'settings', section: null, group: null };
	const m = /^#\/settings\/([a-z-]+)(?:\/([a-z-]+))?$/.exec(hash);
	if (m?.[1] !== undefined) {
		if (isSection(m[1])) return { place: 'settings', section: m[1], group: m[2] ?? null };
		const old = m[2] === undefined ? OLD_GROUPS[m[1]] : undefined;
		if (old !== undefined) return { place: 'settings', section: old, group: m[1] };
		return { place: 'settings', section: null, group: null };
	}
	return { place: 'dashboard', section: null, group: null };
}

/** The link to a section of Settings, or to a group of it. */
export function sectionHref(section: Section, group?: string): string {
	return `${PLACE_HREF.settings}/${section}${group === undefined ? '' : `/${group}`}`;
}

/**
 * The navigation from `from` to `to` leaves the current section of Settings: to another
 * section, to the list or to another place (D40). A link to a group of the same section does
 * not leave it.
 */
export function leavesSection(from: Route, to: Route): boolean {
	return (
		from.place === 'settings' &&
		from.section !== null &&
		(to.place !== 'settings' || to.section !== from.section)
	);
}
