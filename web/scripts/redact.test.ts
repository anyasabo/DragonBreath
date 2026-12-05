import { describe, expect, test } from 'vitest';
import { PLACEHOLDERS, redact } from './redact.mjs';

describe('redact', () => {
	test('replaces the device ID, the boot ID and each SSID at each depth', () => {
		const doc = {
			device_id: 'dragonbreath-a1b2c3',
			boot_id: 'ffffffffffffffffffffffffffffffff',
			mode: 'off',
			networks: [{ ssid: 'HomeNet', rssi: -50 }],
			nested: { ap: { ssid: 'Other' } }
		};
		expect(redact(doc)).toEqual({
			device_id: PLACEHOLDERS.device_id,
			boot_id: PLACEHOLDERS.boot_id,
			mode: 'off',
			networks: [{ ssid: PLACEHOLDERS.ssid, rssi: -50 }],
			nested: { ap: { ssid: PLACEHOLDERS.ssid } }
		});
	});

	test('keeps null and other values', () => {
		expect(redact({ ssid: null, n: 1 })).toEqual({ ssid: null, n: 1 });
	});
});
