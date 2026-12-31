import { afterEach, beforeEach, describe, expect, test, vi } from 'vitest';
import type { Schemas } from '../api/client';
import { STATES } from '../mocks/fixtures';
import {
	LiveState,
	POLL_BACKOFF_MS,
	STALE_MS,
	STREAM_RETRY_MAX_MS,
	type LiveSnapshot,
	type PollResult,
	type StreamHandlers
} from './live';

type State = Schemas['State'];

function doc(revision: number, boot = 'boot-a', chamber = 24.3): State {
	const d = structuredClone(STATES.off);
	d.revision = revision;
	d.boot_id = boot;
	d.sensors.chamber.temperature_c = chamber;
	d.heater.regulation.temperature_c = chamber; // the device regulates on the chamber sensor
	return d;
}

/** A store with a fake stream and a fake poll. */
function setup(pollResults: (PollResult | Promise<PollResult>)[] = []) {
	const streams: { handlers: StreamHandlers; closed: boolean }[] = [];
	const polls: number[] = [];
	const snaps: LiveSnapshot[] = [];
	const live = new LiveState(
		{
			openStream(handlers) {
				const s = { handlers, closed: false };
				streams.push(s);
				return {
					close() {
						s.closed = true;
					}
				};
			},
			poll() {
				polls.push(Date.now());
				return Promise.resolve(pollResults.shift() ?? { ok: false, status: 0, error: null });
			},
			now: () => Date.now()
		},
		(s) => snaps.push(s)
	);
	const stream = () => {
		const s = streams.at(-1);
		if (s === undefined) throw new Error('no stream');
		return s;
	};
	return { live, streams, polls, snaps, stream };
}

describe('the live state', () => {
	beforeEach(() => {
		vi.useFakeTimers({ now: 1_000_000 });
	});
	afterEach(() => {
		vi.useRealTimers();
	});

	test('it drops a document with a lower revision of the same boot', () => {
		const { live, stream } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		stream().handlers.onDoc(doc(6, 'boot-a', 99));
		expect(live.snapshot.doc?.revision).toBe(7);
		expect(live.apply(doc(7, 'boot-a', 30))).toBe(true);
		expect(live.snapshot.doc?.sensors.chamber.temperature_c).toBe(30);
	});

	test('each new document adds a sample, and a new boot clears them', () => {
		const { live, stream } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		stream().handlers.onDoc(doc(8, 'boot-a', 25));
		stream().handlers.onDoc(doc(6, 'boot-a', 99));
		expect(live.snapshot.samples.map((x) => x.chamber)).toEqual([24.3, 25]);
		stream().handlers.onDoc(doc(0, 'boot-b', 22));
		expect(live.snapshot.samples.map((x) => x.chamber)).toEqual([22]);
	});

	test('a new boot_id takes a lower revision', () => {
		const { live, stream } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		stream().handlers.onDoc(doc(0, 'boot-b'));
		expect(live.snapshot.doc?.boot_id).toBe('boot-b');
		expect(live.snapshot.doc?.revision).toBe(0);
	});

	test('after 10 s with no event the values are stale, and it polls', async () => {
		const { live, stream, polls } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		await vi.advanceTimersByTimeAsync(STALE_MS - 1);
		expect(live.snapshot.connection.kind).toBe('online');
		expect(polls).toHaveLength(0);
		await vi.advanceTimersByTimeAsync(1);
		expect(stream().closed).toBe(true);
		expect(polls).toHaveLength(1);
		// The poll failed: offline, with the time of the last data.
		expect(live.snapshot.connection).toEqual({ kind: 'offline', since: 1_000_000 });
		expect(live.snapshot.doc?.revision).toBe(7);
	});

	test('the stale state comes before the poll result', async () => {
		const { live, stream, snaps } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		await vi.advanceTimersByTimeAsync(STALE_MS);
		expect(snaps.map((s) => s.connection.kind)).toEqual(['online', 'stale', 'offline']);
	});

	test('failed polls back off', async () => {
		const { live, polls } = setup();
		live.start();
		await vi.advanceTimersByTimeAsync(STALE_MS + 120_000);
		const gaps = polls.slice(1).map((t, i) => t - (polls[i] ?? 0));
		expect(polls[0]).toBe(1_000_000 + STALE_MS);
		expect(gaps.slice(0, 7)).toEqual([...POLL_BACKOFF_MS, 30_000, 30_000]);
		expect(live.snapshot.connection).toEqual({ kind: 'offline', since: null });
	});

	test('a poll that works applies the state and opens the stream again', async () => {
		const { live, streams, polls } = setup([
			{ ok: false, status: 500, error: 'internal' },
			{ ok: true, doc: doc(8) }
		]);
		live.start();
		streams[0]?.handlers.onDoc(doc(7));
		await vi.advanceTimersByTimeAsync(STALE_MS);
		expect(live.snapshot.pollError).toBe('internal');
		await vi.advanceTimersByTimeAsync(POLL_BACKOFF_MS[0]);
		expect(polls).toHaveLength(2);
		expect(live.snapshot.doc?.revision).toBe(8);
		expect(live.snapshot.connection.kind).toBe('online');
		expect(live.snapshot.pollError).toBeNull();
		expect(streams).toHaveLength(2);
		expect(streams[1]?.closed).toBe(false);
		// The back-off starts again after a poll that worked.
		await vi.advanceTimersByTimeAsync(STALE_MS);
		await vi.advanceTimersByTimeAsync(POLL_BACKOFF_MS[0]);
		expect(polls).toHaveLength(4);
	});

	test('a stream that fails polls at once', async () => {
		const { live, stream, polls } = setup([{ ok: false, status: 403, error: 'auth_failed' }]);
		live.start();
		stream().handlers.onClosed();
		await vi.advanceTimersByTimeAsync(0);
		expect(polls).toEqual([1_000_000]);
		expect(live.snapshot.pollError).toBe('auth_failed');
		expect(live.snapshot.connection).toEqual({ kind: 'sign_in', since: null });
	});

	test('a stream that closes at once while the poll works backs off (no request storm)', async () => {
		const { live, streams, polls } = setup(
			Array.from({ length: 50 }, () => ({ ok: true as const, doc: doc(7) }))
		);
		live.start();
		for (let i = 0; i < 5; i++) {
			streams.at(-1)?.handlers.onClosed();
			await vi.advanceTimersByTimeAsync(0);
		}
		// Each closed stream gives one poll. The stream opens again only after a delay.
		expect(polls.length).toBeLessThanOrEqual(2);
		expect(live.snapshot.connection.kind).toBe('online');
		await vi.advanceTimersByTimeAsync(STREAM_RETRY_MAX_MS);
		expect(streams.at(-1)?.closed).toBe(false);
		// A stream that sent a document resets the delay to the first step.
		streams.at(-1)?.handlers.onDoc(doc(8));
		streams.at(-1)?.handlers.onClosed();
		await vi.advanceTimersByTimeAsync(POLL_BACKOFF_MS[0] - 1);
		const count = streams.length;
		await vi.advanceTimersByTimeAsync(1);
		expect(streams).toHaveLength(count + 1);
		expect(polls.length).toBeLessThanOrEqual(3);
	});

	test('a poll that throws counts as a failed poll, and the polls go on', async () => {
		const polls: number[] = [];
		const live = new LiveState(
			{
				openStream: () => ({ close: () => undefined }),
				poll() {
					polls.push(Date.now());
					return Promise.reject(new Error('bug'));
				},
				now: () => Date.now()
			},
			() => undefined
		);
		live.start();
		live.retryNow();
		await vi.advanceTimersByTimeAsync(0);
		expect(live.snapshot.connection.kind).toBe('offline');
		await vi.advanceTimersByTimeAsync(POLL_BACKOFF_MS[0]);
		expect(polls).toHaveLength(2);
	});

	test('retryNow does not start a second poll while one runs', async () => {
		const { live, polls } = setup();
		live.start();
		live.retryNow();
		live.retryNow();
		await vi.advanceTimersByTimeAsync(0);
		expect(polls).toHaveLength(1);
	});

	test('stop ends the timers and the stream', async () => {
		const { live, stream, polls } = setup();
		live.start();
		live.stop();
		expect(stream().closed).toBe(true);
		await vi.advanceTimersByTimeAsync(STALE_MS * 10);
		expect(polls).toHaveLength(0);
	});

	test('a hidden page closes the stream, and a visible page opens it again', async () => {
		const { live, streams, stream, polls } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		live.setVisible(false);
		expect(stream().closed).toBe(true);
		await vi.advanceTimersByTimeAsync(STALE_MS * 10);
		expect(polls).toHaveLength(0);
		expect(streams).toHaveLength(1);
		live.setVisible(true);
		expect(streams).toHaveLength(2);
		expect(stream().closed).toBe(false);
	});

	test('after a long time hidden, the old values are "Last known", not online', async () => {
		const { live, stream } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		const since = Date.now();
		live.setVisible(false);
		await vi.advanceTimersByTimeAsync(STALE_MS);
		live.setVisible(true);
		expect(live.snapshot.connection).toEqual({ kind: 'stale', since });
		stream().handlers.onDoc(doc(8));
		expect(live.snapshot.connection).toEqual({ kind: 'online' });
	});

	test('after a short time hidden, the values stay online', async () => {
		const { live, stream } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		live.setVisible(false);
		await vi.advanceTimersByTimeAsync(STALE_MS - 1);
		live.setVisible(true);
		expect(live.snapshot.connection).toEqual({ kind: 'online' });
	});

	test('a page that starts hidden opens no stream until it shows', () => {
		const { live, streams } = setup();
		live.setVisible(false);
		live.start();
		expect(streams).toHaveLength(0);
		live.setVisible(true);
		expect(streams).toHaveLength(1);
	});

	test('a hidden page does not poll, also after a command or "Try again"', async () => {
		const { live, streams, stream, polls } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		live.setVisible(false);
		expect(live.apply(doc(8))).toBe(true);
		live.retryNow();
		await vi.advanceTimersByTimeAsync(STALE_MS * 3);
		expect(polls).toHaveLength(0);
		expect(streams).toHaveLength(1);
	});

	test('a poll that ends while the page is hidden opens no stream', async () => {
		const { live, streams } = setup([{ ok: true, doc: doc(7) }]);
		live.start();
		live.retryNow();
		live.setVisible(false);
		await vi.advanceTimersByTimeAsync(0);
		expect(streams).toHaveLength(1);
	});

	test('setVisible with the same value does not open a second stream', () => {
		const { live, streams } = setup();
		live.start();
		live.setVisible(true);
		expect(streams).toHaveLength(1);
	});

	test('a stopped store opens no stream when the page shows', () => {
		const { live, streams } = setup();
		live.start();
		live.setVisible(false);
		live.stop();
		live.setVisible(true);
		expect(streams).toHaveLength(1);
	});

	test('after a short time hidden, silence makes the values stale at STALE_MS, not later', async () => {
		const { live, stream } = setup();
		live.start();
		stream().handlers.onDoc(doc(7));
		live.setVisible(false);
		await vi.advanceTimersByTimeAsync(STALE_MS - 500);
		live.setVisible(true);
		await vi.advanceTimersByTimeAsync(500);
		expect(live.snapshot.connection.kind).not.toBe('online');
	});

	test.each<[string, PollResult]>([
		['failed', { ok: false, status: 0, error: null }],
		['good', { ok: true, doc: doc(7, 'boot-a', 99) }]
	])('a %s poll from before the page was hidden changes nothing', async (_name, result) => {
		let answer: (r: PollResult) => void = () => undefined;
		const old = new Promise<PollResult>((resolve) => {
			answer = resolve;
		});
		const { live, streams, stream, polls } = setup([old]);
		live.start();
		live.retryNow();
		live.setVisible(false);
		live.setVisible(true);
		stream().handlers.onDoc(doc(7));
		const open = streams.length;
		answer(result);
		await vi.advanceTimersByTimeAsync(0);
		expect(live.snapshot.connection).toEqual({ kind: 'online' });
		expect(live.snapshot.doc?.sensors.chamber.temperature_c).toBe(24.3);
		expect(streams).toHaveLength(open);
		expect(stream().closed).toBe(false);
		// The old poll does not block a new one.
		live.retryNow();
		expect(polls).toHaveLength(2);
	});
});
