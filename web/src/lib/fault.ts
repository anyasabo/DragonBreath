// The cause of a latched fault (C5) as text, with the limits that the device sends.
import type { Schemas } from '../api/client';
import { formatSeconds, formatTemperature } from './format';
import { t } from './i18n';

export function faultCause(safety: Schemas['Safety']): string {
	const { limit_c: limitC, timeout_s: timeoutS } = safety.values;
	const limit = limitC === null ? t('fault.limit_unknown') : formatTemperature(limitC);
	switch (safety.code) {
		case 'ptc_overtemp':
			return t('fault.ptc_overtemp', { limit });
		case 'chamber_overtemp':
			return t('fault.chamber_overtemp', { limit });
		case 'chamber_sensor':
			return t('fault.chamber_sensor');
		case 'ptc_sensor':
			return t('fault.ptc_sensor');
		case 'link_lost':
			return timeoutS === null
				? t('fault.link_lost_no_time')
				: t('fault.link_lost', { timeout: formatSeconds(timeoutS) });
		case 'panic_off':
			return t('fault.panic_off');
		case 'emergency':
			return t('fault.emergency');
		case 'nvs_unreadable':
			return t('fault.nvs_unreadable');
		case 'heater_no_rise':
			return t('fault.heater_no_rise', { limit });
		case 'sensor_roles':
			return t('fault.sensor_roles');
		case 'inhibited':
		case 'none':
			return t('fault.unknown');
	}
}
