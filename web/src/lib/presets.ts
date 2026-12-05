// The material presets of Dry (S8). The values are the presets of the classic page
// (docs/OEM_PARITY.md). A preset only fills in the fields: it sends nothing (D13).

export interface DryPreset {
	/** The name of the filament. It is the same in all languages, so it is not in the catalog. */
	name: string;
	target_c: number;
	hours: number;
}

export const DRY_PRESETS: readonly DryPreset[] = [
	{ name: 'PLA', target_c: 45, hours: 6 },
	{ name: 'PETG', target_c: 65, hours: 4 },
	{ name: 'ABS', target_c: 70, hours: 4 },
	{ name: 'Nylon', target_c: 55, hours: 8 }
];

/** The values of a preset. A target above the maximum of the heater becomes the maximum. */
export function dryValues(
	preset: DryPreset,
	maximumC: number
): { target_c: number; hours: number } {
	return { target_c: Math.min(preset.target_c, maximumC), hours: preset.hours };
}
