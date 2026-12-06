// The groups of Settings with an edit that is not saved (D40). Each group reports its edit
// with `trackUnsaved()`. Before the page leaves a section, it asks "Discard the changes in
// GROUP?" with the names of these groups. When a group leaves the page, its entry goes away.
import { SvelteMap } from 'svelte/reactivity';

const groups = new SvelteMap<symbol, string>();

/**
 * Report the edit of a group while the component is on the page. Call it in the script of the
 * component. `title`: the name of the group in the dialog.
 */
export function trackUnsaved(title: () => string, dirty: () => boolean): void {
	const id = Symbol('group');
	$effect(() => {
		if (!dirty()) return;
		groups.set(id, title());
		return () => {
			groups.delete(id);
		};
	});
}

/**
 * The names of the groups with an edit that is not saved, in the order of the page. A group
 * with two forms (Security: the setting and the token) has its name once.
 */
export function unsavedGroups(): string[] {
	const names: string[] = [];
	for (const name of groups.values()) if (!names.includes(name)) names.push(name);
	return names;
}
