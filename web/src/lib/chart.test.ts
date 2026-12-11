import { describe, expect, test } from 'vitest';
import { STATES } from '../mocks/fixtures';
import {
	addSample,
	chamberAxis,
	HISTORY_MS,
	summary,
	timeDomain,
	chamberSegments,
	targetSteps,
	timeTicks,
	type Sample
} from './chart';

const T0 = 1_800_000_000_000;

function s(i: number, chamber: number | null, target: number | null = null, ptc = 40): Sample {
	return { t: T0 + i * 2000, boot: 'b', chamber, target, ptc };
}

describe('the chamber axis', () => {
	test('a PTC of 95 °C does not change the chamber axis', () => {
		const a = [s(0, 30), s(1, 35, 50)];
		const b = [s(0, 30, null, 95), s(1, 35, 50, 95)];
		expect(chamberAxis(b)).toEqual(chamberAxis(a));
		expect(chamberAxis(a).max).toBeLessThan(95);
	});

	test('the axis has the chamber and the target, in steps of 5 °C, at least 10 °C high', () => {
		expect(chamberAxis([s(0, 24.3)])).toEqual({ min: 20, max: 30 });
		expect(chamberAxis([s(0, 27.1), s(1, 48.9, 60)])).toEqual({ min: 25, max: 60 });
		expect(chamberAxis([])).toEqual({ min: 20, max: 30 });
	});
});

describe('the summary', () => {
	test('it changes with the data', () => {
		const rising = [s(0, 27.1), s(60, 35), s(150, 48.9)];
		expect(summary(rising)).toEqual({ since: T0, min: 27.1, max: 48.9, trend: 'rising' });
		const falling = [s(0, 50), s(150, 40)];
		expect(summary(falling)?.trend).toBe('falling');
		const steady = [s(0, 40), s(150, 40.3)];
		expect(summary(steady)?.trend).toBe('steady');
		expect(summary([s(0, null)])).toBeNull();
	});
});

describe('the samples', () => {
	test('a new boot clears the samples, and old samples go', () => {
		const doc = structuredClone(STATES.manual);
		let list = addSample([], doc, T0);
		list = addSample(list, doc, T0 + 2000);
		expect(list).toHaveLength(2);
		expect(list[1]).toMatchObject({ t: T0 + 2000, boot: doc.boot_id, chamber: 24.3, target: 50 });
		const rebooted = { ...doc, boot_id: 'other' };
		expect(addSample(list, rebooted, T0 + 4000)).toHaveLength(1);
		const late = addSample(list, doc, T0 + HISTORY_MS + 1000);
		expect(late.map((x) => x.t)).toEqual([T0 + 2000, T0 + HISTORY_MS + 1000]);
	});

	test('no target and a sensor with no reading give null', () => {
		const doc = structuredClone(STATES.off);
		doc.sensors.chamber.status = 'open';
		doc.sensors.chamber.temperature_c = null;
		// The device sends no regulation value then (pb_policy_regulation_c()).
		doc.heater.regulation.temperature_c = null;
		expect(addSample([], doc, T0)[0]).toMatchObject({ chamber: null, target: null });
	});
});

describe('the time axis', () => {
	test('ticks at round clock times, at most 4', () => {
		const minute = 60_000;
		const from = 10 * 60 * minute + 7 * minute;
		expect(timeTicks(from, from + 3 * minute)).toEqual([0, 1, 2, 3].map((m) => from + m * minute));
		const ticks = timeTicks(from, from + 30 * minute);
		expect(ticks.length).toBeLessThanOrEqual(4);
		expect(ticks.every((t) => t % (10 * minute) === 0)).toBe(true);
	});

	test('the time axis is at least 2 min wide', () => {
		expect(timeDomain([s(0, 20)], T0)).toEqual({ from: T0 - 120_000, to: T0 });
	});
});

describe('the chamber line', () => {
	test('a gap of more than 10 s breaks the line', () => {
		const list = [s(0, 30), s(1, 31), s(20, 40), s(21, null), s(22, 41)];
		expect(chamberSegments(list).map((seg) => seg.map((p) => p.chamber))).toEqual([
			[30, 31],
			[40],
			[41]
		]);
	});

	test('the time axis ends now, so that old data looks old', () => {
		expect(timeDomain([s(0, 20)], T0 + 600_000).to).toBe(T0 + 600_000);
	});
});

describe('the target line', () => {
	test('one sample: the target holds from the sample until now', () => {
		expect(targetSteps([s(0, 24.3, 60)], T0 + 5000)).toEqual([
			[
				{ t: T0, c: 60 },
				{ t: T0 + 5000, c: 60 }
			]
		]);
	});

	test('a step holds the old value until the next sample', () => {
		expect(targetSteps([s(0, 20, 50), s(1, 21, 60)], T0 + 3000)).toEqual([
			[
				{ t: T0, c: 50 },
				{ t: T0 + 2000, c: 50 },
				{ t: T0 + 2000, c: 60 },
				{ t: T0 + 3000, c: 60 }
			]
		]);
	});

	test('no target or a gap breaks the line, and old data does not hold until now', () => {
		const list = [s(0, 20, 50), s(1, 20, null), s(2, 20, 55), s(20, 20, 55)];
		expect(targetSteps(list, T0 + 60_000)).toEqual([
			[
				{ t: T0, c: 50 },
				{ t: T0 + 2000, c: 50 }
			],
			[{ t: T0 + 4000, c: 55 }],
			[{ t: T0 + 40_000, c: 55 }]
		]);
	});
});

test('the chamber line is the regulation temperature, the same value as the status card', () => {
	// AUTO regulates on the printer value (56.1 °C), and the heater sensor reads 51 °C.
	const [sample] = addSample([], STATES.auto_holding, T0);
	expect(sample?.chamber).toBe(56.1);
	expect(sample?.target).toBe(55);
	expect(addSample([], STATES.off, T0)[0]?.chamber).toBe(24.3);
});
