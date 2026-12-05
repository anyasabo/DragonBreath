// The English message catalog: all user text of the UI (CLAUDE.md). A value is a text with
// named values in braces ({count}), or the plural forms of Intl.PluralRules for {count}.
// A key that no code uses fails src/lib/i18n/catalog.test.ts.
export const en = {
	'app.title': 'DragonBreath',
	'nav.label': 'Places',
	'place.dashboard': 'Dashboard',
	'place.settings': 'Settings',
	'connection.label': 'Connection:',
	'connection.age': ', {age} ago',
	'connection.connecting': 'Connecting',
	'connection.online': 'Online',
	'connection.stale': 'No new data',
	'connection.offline': 'Offline',
	'connection.sign_in': 'Sign-in needed',
	'settings.classic': 'The settings are on the classic page for now.',
	'settings.classic_link': 'Open the classic page',
	'status.title': 'Status',
	'status.last_known': 'Last known values. The page has no new data from the heater.',
	'state.loading': 'Loading the state of the heater…',
	'state.load_failed':
		'The heater did not send its state. Make sure that it is on the network. The page tries again by itself.',
	'status.chamber': 'Chamber',
	'status.mode': 'Mode',
	'status.action': 'Action',
	'status.target': 'Target',
	'status.reason': 'Reason',
	'status.reason_none': 'None',
	'status.run_ends': 'Run ends',
	'status.run_end_value': '{time} ({left} left)',
	'status.no_target': 'No target',
	'status.after_run': 'After the run',
	'status.after_run_auto': 'AUTO starts again',
	'manual.presets': 'Fill in the target',
	'manual.auto_resumes': 'AUTO starts again when the Manual run ends.',
	'status.turn_off': 'Turn off',
	'command.sending': 'Sending…',
	'result.off': 'Turned off.',
	'result.clear_fault': 'Fault cleared.',
	'error.network':
		'The heater did not answer. Make sure that it is on the network, then try again.',
	'error.http': 'The heater answered with HTTP error {status}. Try again.',
	'error.internal':
		'The heater had an internal error. Try again. If the error stays, restart the heater.',
	'error.not_found': 'The heater does not know this request. Update the firmware of the heater.',
	'error.token_required':
		'The heater needs a control token for commands. Set a token on the classic page, then try again.',
	'error.auth_locked': 'Too many wrong tokens. Wait a few minutes, then try again.',
	'error.invalid_command': 'The heater did not accept the values. Correct them, then try again.',
	'error.revision_conflict':
		'The state changed before the command arrived. Check the new state, then try again.',
	'error.fault_latched': 'A fault is latched. Clear the fault, then try again.',
	'error.inhibited':
		'Heat is blocked until the heater restarts. Restart the heater, then try again.',
	'error.busy':
		'The filter can run only while the heater is idle. Turn off the heat and wait for the cooldown, then try again.',
	'error.persist_failed':
		'The heater could not save the change. Try again. If the error stays, restart the heater.',
	'signin.command': 'The heater needs the control token for this command. Sign in to send it.',
	'signin.read': 'The heater needs the control token to show its state. Sign in to continue.',
	'signin.token': 'Control token',
	'signin.submit': 'Sign in',
	'signin.cancel': 'Cancel',
	'signin.wrong': 'The token is wrong. Check it, then try again.',
	'fault.title': 'Fault',
	'fault.clear': 'Clear fault',
	'fault.stopped':
		'The heater stopped: {cause}. Find and repair the cause, then select Clear fault.',
	'fault.limit_unknown': 'its limit',
	'fault.ptc_overtemp': 'the heater element was above {limit}',
	'fault.chamber_overtemp': 'the chamber was above {limit}',
	'fault.chamber_sensor': 'the chamber sensor failed',
	'fault.ptc_sensor': 'the sensor of the heater element failed',
	'fault.link_lost': 'the controller sent no command for {timeout}',
	'fault.link_lost_no_time': 'the controller stopped sending commands',
	'fault.panic_off': 'a long press on the button of the heater turned it off',
	'fault.emergency': 'an emergency stop',
	'fault.nvs_unreadable': 'the saved fault state was not readable at the start',
	'fault.heater_no_rise':
		'in the first-heat check, the heater element did not get warmer by {limit}',
	'fault.sensor_roles':
		'in the first-heat check, the chamber got warmer than the heater element. The sensor plugs can be crossed',
	'fault.unknown': 'an unknown cause',
	'inhibited.title': 'Heat blocked',
	'inhibited.text': 'Heat is blocked until the heater restarts. Restart the heater to heat again.',
	'mode.title': 'Mode',
	'mode.select': 'Show the settings of a mode',
	'mode.active': '(active)',
	'mode.off_panel': 'The heater does not heat. To set up a mode, select AUTO, Manual or Dry.',
	'mode.off_panel_active': 'To stop {mode}, select Turn off.',
	'confirm.title': '{action}?',
	'confirm.replace': 'This ends {mode}.',
	'confirm.restart': 'This replaces the {mode} run with a new run.',
	'confirm.cancel': 'Cancel',
	'auto.arm': 'Arm AUTO',
	'manual.start': 'Start Manual heat',
	'auto.chamber_target': 'AUTO heats to the chamber target of the printer during a print.',
	'auto.filament_zone':
		'The printer sends no chamber target. During a print, AUTO heats to the target of the filament zone. The zones are on the classic page.',
	'auto.helper':
		'The Klipper helper controls the heat, so AUTO cannot heat. To use AUTO, remove the [dragonbreath] section from the Klipper configuration.',
	'auto.armed': 'AUTO is armed.',
	'auto.preheat_use': 'Use the bed preheat',
	'auto.preheat_hint':
		'If no filament zone applies, AUTO heats to this target while the printer heats its bed.',
	'auto.preheat_target': 'Bed preheat target',
	'auto.preheat_on': 'Bed preheat: on, {target}.',
	'auto.preheat_off': 'Bed preheat: off.',
	'follow.no_target': 'The printer sends no chamber target now.',
	'follow.in_range': 'The chamber target of the printer is in the follow range. AUTO follows it.',
	'follow.below_min':
		'The chamber target of the printer is below the follow range. AUTO does not heat.',
	'follow.above_max_clamped':
		'The chamber target of the printer is above the follow range. AUTO heats to the maximum of the range.',
	'follow.above_max_ignored':
		'The chamber target of the printer is above the follow range. AUTO does not heat.',
	'dry.start': 'Start drying',
	'filter.title': 'Filter',
	'filter.explain': 'The blower runs with no heat and cleans the air of the chamber.',
	'filter.on': 'Filter: on',
	'filter.off': 'Filter: off',
	'filter.run': 'Run the filter',
	'result.filter_on': 'Filter started.',
	'result.filter_off': 'Filter stopped.',
	'dry.presets': 'Fill in the values for a filament',
	'dry.preset_values': '{target}, {hours} hours',
	'result.auto': 'AUTO armed.',
	'result.heat': 'Manual heat started.',
	'result.dry': 'Drying started.',
	'field.target': 'Target',
	'field.hours': 'Hours',
	'field.range': '{min} to {max}',
	'field.enter': 'Enter a value from {min} to {max}.',
	'field.integer': 'Enter a whole number from {min} to {max}.',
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
