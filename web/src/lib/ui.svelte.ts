// The state of the page that is not a state of the device.
import type { Schemas } from '../api/client';

/**
 * The selected radio of the mode control (S5): it shows the panel of a mode and sends nothing.
 * null: the radio of the device mode. The print banner (S10) selects AUTO.
 */
export const modeView: { selected: Schemas['Mode'] | null } = $state({ selected: null });

/** The page state of the banners. `hiddenRestart`: the boot_id of a restart banner that "Hide" hid. */
export const ui: { hiddenRestart: string | null } = $state({ hiddenRestart: null });
