// The English message catalog: all user text of the UI (CLAUDE.md). A value is a text with
// named values in braces ({count}), or the plural forms of Intl.PluralRules for {count}.
// A key that no code uses fails src/lib/i18n/catalog.test.ts.
export const en = {
	'app.title': 'DragonBreath',
	'nav.label': 'Places',
	'place.dashboard': 'Dashboard',
	'place.settings': 'Settings',
	'connection.status': 'Connection: {state}',
	'connection.connecting': 'Connecting',
	'connection.online': 'Online',
	'connection.stale': 'No data for {age}',
	'connection.offline': 'Offline',
	'settings.classic': 'The settings are on the classic page for now.',
	'settings.classic_link': 'Open the classic page',
	'status.title': 'Status',
	'status.last_known': 'Last known values. The page has no new data from the heater.',
	'state.loading': 'Loading the state of the heater…',
	'state.load_failed':
		'The heater did not send its state. Make sure that it is on the network, then load the page again.',
	'status.chamber': 'Chamber',
	'status.mode': 'Mode',
	'status.action': 'Action',
	'status.target': 'Target',
	'status.reason': 'Reason',
	'status.reason_none': 'None',
	'status.run_ends': 'Run ends',
	'status.run_end_value': '{time} ({left} left)',
	'status.no_target': 'No target',
	'mode.off': 'Off',
	'mode.auto': 'AUTO',
	'mode.heat': 'Manual',
	'mode.dry': 'Dry',
	'target.manual': '{target}, set in Manual',
	'target.drying': '{target}, set in Dry',
	'target.filament_zone': '{target}, from the filament zone of the print',
	'target.printer_chamber': '{target}, from the chamber target of the printer',
	'target.bed_preheat': '{target}, from the bed preheat',
	'reason.mode_off': 'The mode is Off.',
	'reason.run_ended': 'The run time ended.',
	'reason.no_print': 'The printer does not print.',
	'reason.no_target':
		'The printer source sends no chamber target and does not tell if the printer prints.',
	'reason.no_printer_target':
		'The print has no chamber target, no filament zone and no bed preheat.',
	'reason.printer_offline': 'The printer is not connected. Make sure that the printer is on.',
	'reason.source_not_configured':
		'No printer is set up. Set the printer source on the classic page.',
	'reason.target_below_follow_min': 'The chamber target of the printer is below the follow range.',
	'reason.target_above_follow_max': 'The chamber target of the printer is above the follow range.',
	'reason.klipper_helper_owns_heat': 'The Klipper helper controls the heat.',
	'reason.fault_latched': 'A fault stopped the heater.',
	'reason.inhibited': 'Heat is blocked until the heater restarts.',
	'sensor.no_reading': 'No reading: {why}',
	'sensor.open': 'the sensor is not connected.',
	'sensor.short': 'the sensor has a short circuit.',
	'sensor.uninit': 'the sensor has no reading yet.',
	'action.off': 'Off',
	'action.idle': 'Idle',
	'action.waiting': 'Waiting',
	'action.heating': 'Heating',
	'action.holding': 'Holding',
	'action.drying': 'Drying',
	'action.cooling_down': 'Cooling down',
	'action.filtering': 'Filtering',
	'action.fault': 'Fault'
} as const satisfies Record<string, Message>;

export type Message = string | PluralMessage;

export interface PluralMessage {
	readonly one: string;
	readonly other: string;
	readonly zero?: string;
	readonly two?: string;
	readonly few?: string;
	readonly many?: string;
}
