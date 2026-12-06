// The clock time of each entry of GET /api/v3/logs (F8).
import type { Schemas } from '../api/client';

/**
 * The time of each entry. `@timestamp` when the device has a clock (SNTP). Else the time of
 * the response minus the age of the entry: `uptime_ms` of the document is the uptime when
 * the device built it. The error is the time of the request, not more.
 */
export function entryTimes(log: Schemas['Logs'], receivedAt: number): Date[] {
	return log.entries.map((e) => {
		const stamp = e['@timestamp'];
		if (stamp !== null) {
			const ms = Date.parse(stamp);
			if (!Number.isNaN(ms)) return new Date(ms);
		}
		// The uptime is a uint32_t of ms on the device: it wraps after 49.7 days. `>>> 0`
		// gives the age modulo 2^32, so an entry from before the wrap keeps a past time.
		return new Date(receivedAt - ((log.uptime_ms - e.uptime_ms) >>> 0));
	});
}
