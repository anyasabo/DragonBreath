// The banners of things that need attention (S10), from the state of the device only. Each
// banner has a text and one control. A banner never sends a heat command.
import type { Schemas } from '../api/client';

type State = Schemas['State'];

/** A restart in this time shows the restart banner (C6). */
export const RESTART_BANNER_S = 30 * 60;

export type Banner = 'inhibited' | 'fault' | 'print' | 'restart' | 'first_heat';

/** The banners of a state, in their order on the page. The stale banner comes from the store. */
export function banners(doc: State): Banner[] {
	const out: Banner[] = [];
	const stopped = doc.safety.inhibited || doc.safety.fault_latched;
	if (doc.safety.inhibited) out.push('inhibited');
	else if (doc.safety.fault_latched) out.push('fault');
	const prints = doc.printer.state === 'printing' || doc.printer.state === 'paused';
	if (prints && doc.mode !== 'auto' && !stopped) out.push('print');
	if (doc.boot.uptime_s < RESTART_BANNER_S) out.push('restart');
	if (firstHeatAction(doc.first_heat) !== null) out.push('first_heat');
	return out;
}

/**
 * The restarts that need no attention: a power-on, the reset pin, a software restart, a deep
 * sleep, and a reset from USB or JTAG (a firmware flash). The restart banner is then
 * information. After a crash, a watchdog, a low voltage or an unknown cause, it is a notice, as
 * the other banners that need attention.
 */
const CLEAN_RESETS: ReadonlySet<Schemas['ResetReason']> = new Set([
	'poweron',
	'ext',
	'sw',
	'deepsleep',
	'usb',
	'jtag'
]);

export function cleanRestart(reason: Schemas['ResetReason']): boolean {
	return CLEAN_RESETS.has(reason);
}

/** The first-heat result that needs action: a result of this boot that needs action, else the stored result. */
export function firstHeatAction(fh: Schemas['FirstHeat']): 'wrong_roles' | 'no_rise' | null {
	for (const r of [fh.state, fh.stored]) {
		if (r === 'wrong_roles' || r === 'no_rise') return r;
	}
	return null;
}
