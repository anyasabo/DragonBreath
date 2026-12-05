// The live chart (S11): the samples of the chamber, the target and the PTC, the scale of the
// chamber axis and the text summary. No framework code: the unit tests run it.
import type { Schemas } from '../api/client';

type State = Schemas['State'];

/** The chart shows this time. A telemetry event comes each 2 s: at most 900 samples. */
export const HISTORY_MS = 30 * 60 * 1000;
/** The trend compares the last value with the value of this time before. */
const TREND_MS = 5 * 60 * 1000;
/** A change below this is "steady". */
const TREND_STEADY_C = 0.5;
const AXIS_STEP_C = 5;
const AXIS_MIN_SPAN_C = 10;

export interface Sample {
	t: number;
	boot: string;
	chamber: number | null;
	/** The effective target. null: no target (the heater does not heat to a target). */
	target: number | null;
	ptc: number | null;
}

function reading(s: Schemas['Sensor']): number | null {
	return s.status === 'ok' ? s.temperature_c : null;
}

/**
 * Add the sample of a document. A new boot_id clears the samples: the old values are of an
 * earlier run of the device. Samples older than HISTORY_MS go.
 */
export function addSample(list: readonly Sample[], doc: State, now: number): Sample[] {
	const c = doc.target.effective_c;
	const sample: Sample = {
		t: now,
		boot: doc.boot_id,
		chamber: reading(doc.sensors.chamber),
		target: doc.target.source === 'none' || c === null || c <= 0 ? null : c,
		ptc: reading(doc.sensors.ptc)
	};
	const keep = list.filter((s) => s.boot === doc.boot_id && s.t > now - HISTORY_MS);
	return [...keep, sample];
}

/**
 * The chamber axis: the chamber and the target only, in steps of 5 °C, at least 10 °C high.
 * The PTC is much hotter: on the same axis it makes the chamber line flat.
 */
export function chamberAxis(list: readonly Sample[]): { min: number; max: number } {
	const values = list.flatMap((s) => [s.chamber, s.target]).filter((v) => v !== null);
	if (values.length === 0) return { min: 20, max: 30 };
	const min = Math.floor(Math.min(...values) / AXIS_STEP_C) * AXIS_STEP_C;
	let max = Math.ceil(Math.max(...values) / AXIS_STEP_C) * AXIS_STEP_C;
	// A heater heats: the room for a small range is above it.
	if (max - min < AXIS_MIN_SPAN_C) max = min + AXIS_MIN_SPAN_C;
	return { min, max };
}

export interface Summary {
	since: number;
	min: number;
	max: number;
	trend: 'rising' | 'falling' | 'steady';
}

/** The text summary of the chart: "Since 21:30: 27.1 to 48.9 °C, rising". null: no reading. */
export function summary(list: readonly Sample[]): Summary | null {
	const readings = list.filter((s): s is Sample & { chamber: number } => s.chamber !== null);
	const first = readings[0];
	const last = readings.at(-1);
	if (first === undefined || last === undefined) return null;
	const values = readings.map((s) => s.chamber);
	const before = readings.find((s) => s.t >= last.t - TREND_MS) ?? first;
	const change = last.chamber - before.chamber;
	const trend = Math.abs(change) < TREND_STEADY_C ? 'steady' : change > 0 ? 'rising' : 'falling';
	return { since: first.t, min: Math.min(...values), max: Math.max(...values), trend };
}

/** The time axis: at least 2 min wide, so that the first samples do not fill the width. */
export function timeDomain(list: readonly Sample[]): { from: number; to: number } {
	const last = list.at(-1)?.t ?? 0;
	const first = list[0]?.t ?? last;
	return { from: Math.min(first, last - 2 * 60 * 1000), to: last };
}

const TICK_STEPS_MIN = [1, 2, 5, 10, 15, 30];

/** At most 4 ticks at round clock times (each 1, 2, 5, 10, 15 or 30 min). */
export function timeTicks(from: number, to: number): number[] {
	const minute = 60 * 1000;
	const step = (TICK_STEPS_MIN.find((m) => (to - from) / (m * minute) <= 4) ?? 30) * minute;
	const ticks: number[] = [];
	for (let t = Math.ceil(from / step) * step; t <= to; t += step) ticks.push(t);
	return ticks;
}
