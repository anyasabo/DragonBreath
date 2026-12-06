import { describe, expect, it } from 'vitest';
import type { Schemas } from '../api/client';
import { entryTimes } from './logs';
import noClock from '../../../api/fixtures/logs/no_clock.json' with { type: 'json' };
import clockSet from '../../../api/fixtures/logs/clock_set.json' with { type: 'json' };

describe('entryTimes', () => {
	it('gives an entry with only uptime_ms a clock time: the response time minus its age', () => {
		const log = noClock as Schemas['Logs'];
		const at = Date.UTC(2026, 11, 6, 12, 0, 0);
		const times = entryTimes(log, at);
		// The document has uptime_ms 100000. The first entry is 98.5 s old.
		expect(times[0]?.toISOString()).toBe('2026-12-06T11:58:21.500Z');
		expect(times[2]?.toISOString()).toBe('2026-12-06T11:59:22.000Z');
	});

	it('uses @timestamp when the device has a clock', () => {
		const times = entryTimes(clockSet as Schemas['Logs'], 0);
		expect(times[0]?.toISOString()).toBe('2026-12-05T19:58:21.500Z');
	});
});

describe('entryTimes after the uptime wraps', () => {
	it('gives an entry from before the wrap a time in the past', () => {
		const log = {
			api_version: 3,
			uptime_ms: 1000,
			entries: [
				{
					'@timestamp': null,
					'log.level': 'info',
					message: 'before the wrap',
					'event.action': null,
					'event.code': null,
					uptime_ms: 4294966296
				}
			]
		} as Schemas['Logs'];
		expect(entryTimes(log, 10_000)[0]?.getTime()).toBe(10_000 - 2000);
	});
});
