// The live state of the heater (roadmap S2): one store, fed by the `state` and `telemetry`
// events of GET /api/v3/events, by the responses of the commands and by the poll.
//
// Rules (CLAUDE.md, priority 1: a stale or wrong state is the worst defect):
// - A document with a lower revision of the same boot is old: the store drops it. A command
//   response can come before a telemetry event of the old revision.
// - A new boot_id is a restart of the device: the store takes the document and clears the
//   samples of the chart.
// - After STALE_MS with no document, the values are "Last known". The store closes the stream
//   and polls GET /api/v3/state with a back-off. A poll that works opens the stream again.
// The store has no framework code, so that the unit tests run it with fake timers.
import type { Schemas } from '../api/client';
import { addSample, type Sample } from './chart';
import type { Connection } from './connection';

type State = Schemas['State'];

export const STALE_MS = 10_000;
/** The delays of the next poll after 1, 2, 3, ... failed polls. */
export const POLL_BACKOFF_MS = [2_000, 4_000, 8_000, 16_000, 30_000] as const;
/** The longest wait before the stream opens again after a failed stream. Below STALE_MS. */
export const STREAM_RETRY_MAX_MS = 8_000;

/** The result of one poll of GET /api/v3/state. */
export type PollResult =
	{ ok: true; doc: State } | { ok: false; status: number; error: Schemas['ErrorCode'] | null };

export interface StreamHandlers {
	onDoc: (doc: State) => void;
	/** The stream failed and does not connect again (for example HTTP 403 or 503). */
	onClosed: () => void;
}

export interface LiveDeps {
	openStream(handlers: StreamHandlers): { close(): void };
	poll(): Promise<PollResult>;
	now(): number;
}

export interface LiveSnapshot {
	readonly doc: State | null;
	/** The time when the page received `doc`. The run end and the restart time use it. */
	readonly receivedAt: number | null;
	readonly connection: Connection;
	/** The error code of the last failed poll, for example `auth_failed`. */
	readonly pollError: Schemas['ErrorCode'] | null;
	/** The samples of the chart (S11), of this boot only. */
	readonly samples: readonly Sample[];
}

export class LiveState {
	#deps: LiveDeps;
	#listener: (s: LiveSnapshot) => void;
	#snap: LiveSnapshot = {
		doc: null,
		receivedAt: null,
		connection: { kind: 'connecting' },
		pollError: null,
		samples: []
	};
	#stream: { close(): void } | null = null;
	#watchdog: ReturnType<typeof setTimeout> | undefined;
	#pollTimer: ReturnType<typeof setTimeout> | undefined;
	#failedPolls = 0;
	#polling = false;
	#stopped = true;
	#streamId = 0;
	/** Streams in a row that closed before their first document. */
	#streamFailures = 0;
	#streamTimer: ReturnType<typeof setTimeout> | undefined;

	constructor(deps: LiveDeps, listener: (s: LiveSnapshot) => void) {
		this.#deps = deps;
		this.#listener = listener;
	}

	get snapshot(): LiveSnapshot {
		return this.#snap;
	}

	start(): void {
		this.#stopped = false;
		this.#openStream();
	}

	stop(): void {
		this.#stopped = true;
		this.#closeStream();
		clearTimeout(this.#watchdog);
		clearTimeout(this.#pollTimer);
	}

	/**
	 * Take a document of the device. It returns false for an old document: a lower revision of
	 * the same boot.
	 */
	apply(doc: State): boolean {
		const cur = this.#snap.doc;
		if (cur !== null && cur.boot_id === doc.boot_id && doc.revision < cur.revision) {
			return false;
		}
		const now = this.#deps.now();
		this.#set({
			doc,
			receivedAt: now,
			connection: { kind: 'online' },
			pollError: null,
			samples: addSample(this.#snap.samples, doc, now)
		});
		this.#armWatchdog();
		return true;
	}

	/** Poll now, for example after a sign-in or a tap on "Try again". */
	retryNow(): void {
		if (this.#stopped) return;
		this.#closeStream();
		clearTimeout(this.#pollTimer);
		void this.#poll();
	}

	#set(next: LiveSnapshot): void {
		this.#snap = next;
		this.#listener(next);
	}

	#armWatchdog(): void {
		clearTimeout(this.#watchdog);
		this.#watchdog = setTimeout(() => {
			this.#onSilence();
		}, STALE_MS);
	}

	#openStream(): void {
		this.#closeStream();
		const id = ++this.#streamId;
		this.#stream = this.#deps.openStream({
			onDoc: (doc) => {
				if (id !== this.#streamId) return;
				this.#streamFailures = 0;
				this.apply(doc);
			},
			onClosed: () => {
				// Only the current stream counts: an old stream can report after a new one opened.
				if (id !== this.#streamId) return;
				this.#stream = null;
				this.#streamFailures += 1;
				this.retryNow();
			}
		});
		this.#armWatchdog();
	}

	#closeStream(): void {
		clearTimeout(this.#streamTimer);
		this.#streamId += 1;
		this.#stream?.close();
		this.#stream = null;
	}

	/**
	 * Open the stream again after a poll that worked. A stream that closed before its first
	 * document (for example 503 busy: all stream slots are in use) waits first, else the stream
	 * and the poll loop with no delay. The delay is shorter than STALE_MS, so the stream opens
	 * before the watchdog polls again.
	 */
	#reopenStream(): void {
		if (this.#streamFailures === 0) {
			this.#openStream();
			return;
		}
		const delay = Math.min(
			POLL_BACKOFF_MS[this.#streamFailures - 1] ?? STREAM_RETRY_MAX_MS,
			STREAM_RETRY_MAX_MS
		);
		clearTimeout(this.#streamTimer);
		this.#streamTimer = setTimeout(() => {
			this.#openStream();
		}, delay);
	}

	/** STALE_MS with no document: the values are the last known. */
	#onSilence(): void {
		const since = this.#snap.receivedAt;
		if (since !== null && this.#snap.connection.kind === 'online') {
			this.#set({ ...this.#snap, connection: { kind: 'stale', since } });
		}
		this.retryNow();
	}

	async #poll(): Promise<void> {
		if (this.#polling) return;
		this.#polling = true;
		clearTimeout(this.#watchdog);
		let r: PollResult;
		try {
			r = await this.#deps.poll();
		} catch {
			// A bug, not the device: count it as a failed poll, so that the polls go on.
			r = { ok: false, status: 0, error: null };
		} finally {
			this.#polling = false;
		}
		if (this.#stopped) return;
		if (r.ok) {
			this.#failedPolls = 0;
			this.apply(r.doc);
			this.#reopenStream();
			return;
		}
		const auth = r.error === 'auth_failed' || r.error === 'auth_locked';
		this.#set({
			...this.#snap,
			connection: { kind: auth ? 'sign_in' : 'offline', since: this.#snap.receivedAt },
			pollError: r.error
		});
		const delay =
			POLL_BACKOFF_MS[Math.min(this.#failedPolls, POLL_BACKOFF_MS.length - 1)] ?? STALE_MS;
		this.#failedPolls += 1;
		this.#pollTimer = setTimeout(() => {
			void this.#poll();
		}, delay);
	}
}
