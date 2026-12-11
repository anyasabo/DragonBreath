// The state of the page that is not a state of the device.
import type { Schemas } from '../api/client';

/** A mode that a panel of the mode card starts. */
export type StartMode = Exclude<Schemas['Mode'], 'off'>;

/**
 * The selected tab of the mode card (S5): it shows the panel of a mode and sends nothing.
 * null: the tab of the device mode (AUTO for Off). The print banner (S10) selects AUTO.
 */
export const modeView: { selected: StartMode | null } = $state({ selected: null });

/**
 * The boot_id of the restart banner that "Hide" hid. It stays in sessionStorage, so that the
 * banner stays hidden after a load of the page in this tab (review 4.7). A new restart has a
 * new boot_id, so its banner shows again.
 */
const HIDDEN_RESTART_KEY = 'dragonbreath.hiddenRestart';

function readHiddenRestart(): string | null {
	try {
		return sessionStorage.getItem(HIDDEN_RESTART_KEY);
	} catch {
		// Storage can be blocked: then "Hide" lasts until the next load.
		return null;
	}
}

/** The page state of the banners. */
export const ui: { hiddenRestart: string | null } = $state({ hiddenRestart: readHiddenRestart() });

/** Hide the restart banner of this boot. */
export function hideRestart(bootId: string): void {
	ui.hiddenRestart = bootId;
	try {
		sessionStorage.setItem(HIDDEN_RESTART_KEY, bootId);
	} catch {
		// Storage can be blocked: the banner stays hidden until the next load.
	}
}
