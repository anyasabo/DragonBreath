// The browser side of the live state (src/lib/live.ts): an EventSource for
// GET /api/v3/events and fetch for the poll.
import { get, type Schemas } from '../api/client';
import type { LiveDeps, PollResult } from './live';

/** A poll that has no answer after this time fails, so that the back-off goes on. */
const POLL_TIMEOUT_MS = 5_000;

/** A light check of an event document. The host tests check the documents of the device. */
function isState(v: unknown): v is Schemas['State'] {
	if (typeof v !== 'object' || v === null) return false;
	const d = v as Partial<Record<keyof Schemas['State'], unknown>>;
	return d.api_version === 3 && typeof d.revision === 'number' && typeof d.boot_id === 'string';
}

export function browserDeps(): LiveDeps {
	return {
		openStream({ onDoc, onClosed }) {
			const es = new EventSource('/api/v3/events');
			const onEvent = (e: MessageEvent<string>): void => {
				let data: unknown;
				try {
					data = JSON.parse(e.data);
				} catch {
					return;
				}
				if (isState(data)) onDoc(data);
			};
			es.addEventListener('state', onEvent);
			es.addEventListener('telemetry', onEvent);
			// CONNECTING: the browser connects again by itself, and the watchdog of the store
			// covers a stream with no event. CLOSED: an HTTP error, the browser stops.
			es.addEventListener('error', () => {
				if (es.readyState === EventSource.CLOSED) onClosed();
			});
			return {
				close() {
					es.close();
				}
			};
		},
		async poll(): Promise<PollResult> {
			const r = await get('/api/v3/state', AbortSignal.timeout(POLL_TIMEOUT_MS));
			if (r.ok) return { ok: true, doc: r.data };
			return { ok: false, status: r.status, error: r.error?.error ?? null };
		},
		now: () => Date.now()
	};
}
