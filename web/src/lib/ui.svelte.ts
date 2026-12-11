// The state of the page that is not a state of the device.
import type { Schemas } from '../api/client';

/** A mode that a panel of the mode card starts. */
export type StartMode = Exclude<Schemas['Mode'], 'off'>;

/**
 * The selected tab of the mode card (S5): it shows the panel of a mode and sends nothing.
 * null: the tab of the device mode (AUTO for Off). The print banner (S10) selects AUTO.
 */
export const modeView: { selected: StartMode | null } = $state({ selected: null });

/** The page state of the banners. `hiddenRestart`: the boot_id of a restart banner that "Hide" hid. */
export const ui: { hiddenRestart: string | null } = $state({ hiddenRestart: null });
