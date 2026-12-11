// The document of GET /api/v1/provisioning, as dc_portal.c provisioning_get() and
// db_portal.c describe_product() build it. v1 has no fixture of the host test: keep this in
// step with describe_product().
import type { Schemas } from '../api/client';

type Field = {
	key: string;
	label: string;
	type: 'text' | 'number' | 'password' | 'select';
	value: string;
	secret?: true;
	options?: { value: string; label: string }[];
};

const f = (key: string, label: string, type: Field['type'], value: string): Field =>
	type === 'password' ? { key, label, type, value: '', secret: true } : { key, label, type, value };
const onOff = (key: string, label: string, on: boolean): Field => ({
	...f(key, label, 'select', on ? '1' : '0'),
	options: [
		{ value: '1', label: 'Enabled' },
		{ value: '0', label: 'Disabled' }
	]
});
const SOURCES = [
	'Klipper (Moonraker)',
	'Bambu LAN',
	'Home Assistant',
	'None',
	'Klipper MQTT',
	'Prusa (PrusaLink)'
];

export function provisioning(ap: boolean, tokenRequired = false): Schemas['V1Provisioning'] {
	return {
		schema: 1,
		product: 'dragonbreath',
		display_name: 'DragonBreath',
		network_mode: ap ? 'ap' : 'station',
		scanning: false,
		networks: [
			{ ssid: 'HomeNet', rssi: -48, secured: true },
			{ ssid: 'Cafe', rssi: -81, secured: false }
		],
		fallback_ap: { ssid: 'DragonBreath-a060ac', password: '', ip: '192.168.4.1', ap_mode: 'temp' },
		product_setup: {
			sections: [
				{
					title: 'Device',
					description:
						'Network hostname used for DHCP and mDNS (<hostname>.local). Changing this requires a restart.',
					fields: [f('hostname', 'Hostname', 'text', 'dragonbreath')]
				},
				// CONFIG_DB_REQUIRE_CONTROL_TOKEN only.
				...(tokenRequired
					? [
							{
								title: 'Security',
								fields: [f('ctl_token', 'Control token (leave blank to keep)', 'password', '')]
							}
						]
					: []),
				{
					title: 'Control source',
					fields: [
						{
							...f('ctl_src', 'Source', 'select', '5'),
							options: SOURCES.map((label, i) => ({ value: String(i), label }))
						}
					]
				},
				{
					title: 'Klipper / Moonraker',
					visible_when: { field: 'ctl_src', value: '0' },
					fields: [
						f('mr_host', 'Host', 'text', ''),
						f('mr_port', 'Port', 'number', '7125'),
						f('mr_key', 'API key (leave blank to keep)', 'password', '')
					]
				},
				{
					title: 'Bambu LAN',
					visible_when: { field: 'ctl_src', value: '1' },
					fields: [
						f('bb_host', 'Printer host', 'text', ''),
						f('bb_serial', 'Serial', 'text', ''),
						f('bb_code', 'Access code (leave blank to keep)', 'password', ''),
						onOff('bb_chamber_ctl', 'Use Bambu chamber sensor for heater control', false)
					],
					discovery: {
						scan: '/api/v3/bambu/scan',
						endpoint: '/api/v3/bambu/discovered',
						list: 'printers',
						label: 'Search for printers on the network',
						fill: { host: 'bb_host', serial: 'bb_serial' }
					}
				},
				{
					title: 'Prusa (PrusaLink)',
					visible_when: { field: 'ctl_src', value: '5' },
					fields: [
						f('pr_host', 'Printer host', 'text', 'core-one.local'),
						f('pr_key', 'API key / PrusaLink password (leave blank to keep)', 'password', '')
					]
				},
				{
					title: 'Home Assistant MQTT',
					fields: [
						f('ha_host', 'Broker host', 'text', ''),
						f('ha_port', 'Port', 'number', '1883'),
						f('ha_user', 'Username', 'text', ''),
						f('ha_pass', 'Password (leave blank to keep)', 'password', ''),
						f('ha_topic', 'Topic prefix', 'text', 'dragonbreath')
					]
				},
				{
					title: 'Syslog and time',
					fields: [
						f('sl_host', 'Syslog server (host or IP, empty = off)', 'text', ''),
						f('sl_port', 'Syslog port', 'number', '514'),
						f('ntp_host', 'NTP server (host or IP, empty = from DHCP)', 'text', '')
					]
				}
			]
		}
	};
}

export { wifiPasswordValid } from '../lib/provisioning';
