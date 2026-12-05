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
	'status.action': 'Action',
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
