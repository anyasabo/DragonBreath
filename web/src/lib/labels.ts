// The catalog key of each API code. Each key is a literal, so the unused-key test sees it,
// and the Record type fails svelte-check when the API adds a code.
import type { Schemas } from '../api/client';
import type { MessageKey } from './i18n';

export const ACTION_KEYS = {
	off: 'action.off',
	idle: 'action.idle',
	waiting: 'action.waiting',
	heating: 'action.heating',
	holding: 'action.holding',
	drying: 'action.drying',
	cooling_down: 'action.cooling_down',
	filtering: 'action.filtering',
	fault: 'action.fault'
} as const satisfies Record<Schemas['Action'], MessageKey>;

/** Why the fan runs: the text after "Fan:". */
export const FAN_REASON_KEYS = {
	off: 'fan.reason_off',
	fault: 'fan.reason_fault',
	cooling_down: 'fan.reason_cooling_down',
	heater: 'fan.reason_heater',
	fan_only: 'fan.reason_fan_only',
	auto_filter: 'fan.reason_auto_filter'
} as const satisfies Record<Schemas['FanReason'], MessageKey>;

/** The source of the regulation temperature. The label of the chamber sensor row too. */
export const REGULATION_KEYS = {
	chamber_sensor: 'regulation.chamber_sensor',
	printer: 'regulation.printer'
} as const satisfies Record<Schemas['RegulationSource'], MessageKey>;

export const MODE_KEYS = {
	off: 'mode.off',
	auto: 'mode.auto',
	heat: 'mode.heat',
	dry: 'mode.dry',
	fan_only: 'mode.fan_only'
} as const satisfies Record<Schemas['Mode'], MessageKey>;

export const REASON_KEYS = {
	mode_off: 'reason.mode_off',
	mode_fan_only: 'reason.mode_fan_only',
	run_ended: 'reason.run_ended',
	no_print: 'reason.no_print',
	no_target: 'reason.no_target',
	no_printer_target: 'reason.no_printer_target',
	printer_offline: 'reason.printer_offline',
	source_not_configured: 'reason.source_not_configured',
	target_below_follow_min: 'reason.target_below_follow_min',
	target_above_follow_max: 'reason.target_above_follow_max',
	klipper_helper_owns_heat: 'reason.klipper_helper_owns_heat',
	fault_latched: 'reason.fault_latched',
	inhibited: 'reason.inhibited'
} as const satisfies Record<Schemas['HeatReason'], MessageKey>;

/** The source of a target, under its value. `none` has no target. */
export const TARGET_KEYS = {
	manual: 'target.manual',
	drying: 'target.drying',
	filament_zone: 'target.filament_zone',
	printer_chamber: 'target.printer_chamber',
	bed_preheat: 'target.bed_preheat'
} as const satisfies Record<Exclude<Schemas['TargetSource'], 'none'>, MessageKey>;

/** Why a sensor has no reading. */
export const SENSOR_KEYS = {
	open: 'sensor.open',
	short: 'sensor.short',
	uninit: 'sensor.uninit'
} as const satisfies Record<Exclude<Schemas['SensorStatus'], 'ok'>, MessageKey>;

/** The follow range result of a printer chamber target (C4). `none` has no text. */
export const FOLLOW_KEYS = {
	no_target: 'follow.no_target',
	in_range: 'follow.in_range',
	below_min: 'follow.below_min',
	above_max_clamped: 'follow.above_max_clamped',
	above_max_ignored: 'follow.above_max_ignored'
} as const satisfies Record<Exclude<Schemas['FollowStatus'], 'none'>, MessageKey>;

/** The cause of the last restart (C6), after "The heater restarted at TIME after …". */
export const RESET_REASON_KEYS = {
	unknown: 'reset.unknown',
	poweron: 'reset.poweron',
	ext: 'reset.ext',
	sw: 'reset.sw',
	panic: 'reset.panic',
	int_wdt: 'reset.wdt',
	task_wdt: 'reset.wdt',
	wdt: 'reset.wdt',
	deepsleep: 'reset.deepsleep',
	brownout: 'reset.brownout',
	sdio: 'reset.ext',
	usb: 'reset.ext',
	jtag: 'reset.ext',
	efuse: 'reset.efuse',
	pwr_glitch: 'reset.pwr_glitch',
	cpu_lockup: 'reset.panic'
} as const satisfies Record<Schemas['ResetReason'], MessageKey>;

/** What the boot mode did at this boot (C6). */
export const BOOT_RESULT_KEYS = {
	off: 'boot.off',
	auto_armed: 'boot.auto_armed',
	auto_blocked_fault: 'boot.auto_blocked_fault',
	auto_blocked_inhibited: 'boot.auto_blocked_inhibited',
	auto_skipped_unclean_reset: 'boot.auto_skipped_unclean_reset'
} as const satisfies Record<Schemas['BootModeResult'], MessageKey>;

/** The result of the first-heat check that the device stored (C7). */
export const FIRST_HEAT_STORED_KEYS = {
	unknown: 'sensors.stored_unknown',
	pass: 'sensors.stored_pass',
	wrong_roles: 'sensors.stored_wrong_roles',
	no_rise: 'sensors.stored_no_rise'
} as const satisfies Record<Schemas['FirstHeatStored'], MessageKey>;

/** The advice of the first-heat check. */
export const ADVICE_KEYS = {
	check_plugs_then_swap: 'sensors.advice'
} as const satisfies Record<Schemas['AdviceCode'], MessageKey>;
