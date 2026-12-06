// The theme of this browser (F5): as the system, light or dark. It is not a device setting:
// each phone or desktop keeps its own choice in local storage. tokens.css reads `data-theme`
// of <html>. With no attribute, the page follows the system.
export type Theme = 'system' | 'light' | 'dark';

export const THEME_KEY = 'dragonbreath.theme';

/** The stored theme. A missing or unknown value is 'system'. */
export function readTheme(storage: Pick<Storage, 'getItem'> | undefined): Theme {
	let v: string | null = null;
	try {
		v = storage?.getItem(THEME_KEY) ?? null;
	} catch {
		// Storage can be blocked: then the page follows the system.
	}
	return v === 'light' || v === 'dark' ? v : 'system';
}

/** Store the theme and set it on the root element. */
export function applyTheme(
	theme: Theme,
	root: Pick<HTMLElement, 'setAttribute' | 'removeAttribute'>,
	storage?: Pick<Storage, 'setItem' | 'removeItem'>
): void {
	if (theme === 'system') root.removeAttribute('data-theme');
	else root.setAttribute('data-theme', theme);
	try {
		if (theme === 'system') storage?.removeItem(THEME_KEY);
		else storage?.setItem(THEME_KEY, theme);
	} catch {
		// Storage can be blocked: the theme then applies only to this page load.
	}
}
