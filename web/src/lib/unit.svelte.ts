// The temperature unit of the display (D15, F5): the device setting `ui.temperature_unit`.
// The page sets it when it loads the settings and after a save. The API stays in °C.
import { get } from '../api/client';
import type { TemperatureUnit } from './format';

export const display: { unit: TemperatureUnit } = $state({ unit: 'c' });

/** Set the unit from the settings of the device. */
export function useSettingsUnit(settings: {
	ui: { temperature_unit: { value: TemperatureUnit } };
}): void {
	display.unit = settings.ui.temperature_unit.value;
}

/** Load the unit at the start. If the settings do not load (a read token), the unit stays. */
export function loadDisplayUnit(): void {
	void get('/api/v3/settings').then((r) => {
		if (r.ok) useSettingsUnit(r.data);
	});
}
