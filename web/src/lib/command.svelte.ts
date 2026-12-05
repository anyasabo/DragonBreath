// runCommand() of roadmap S4: one runner for each control. It disables the control and shows
// "Sending…", then the result or the error next to the control. A 403 `auth_failed` shows the
// sign-in form. After the sign-in, the runner sends the same request once more: the same
// request_id and the same expected_revision. If the state changed, the device answers 409 and
// the page shows the new state.
import { newRequestId, send, type Schemas } from '../api/client';
import { t, type MessageKey, type PlainKey } from './i18n';
import type { LiveState } from './live';

export type Command = Schemas['CommandRequest']['command'];
type CommandRequest = Schemas['CommandRequest'];
type ErrorCode = Schemas['ErrorCode'];

/** The actor ID of this page (at most 31 characters). The device keeps a replay cache for it. */
const ACTOR_ID = `web-${newRequestId().slice(0, 16)}`;

export type Outcome =
	| { kind: 'idle' }
	| { kind: 'sending' }
	/** `boot_id` and `revision`: the state after the command. A later state hides the result. */
	| { kind: 'done'; text: string; boot_id: string; revision: number }
	/** `boot_id` and `revision`: the state when the error came. A later state hides the error. */
	| { kind: 'error'; text: string; boot_id: string | null; revision: number | null }
	/** The device needs the control token. `error` is the text of a failed sign-in. */
	| { kind: 'sign_in'; error: string | null; busy: boolean };

/** The text of each error code that a command or a sign-in can get. */
const ERROR_KEYS = {
	internal: 'error.internal',
	not_found: 'error.not_found',
	token_required: 'error.token_required',
	auth_locked: 'error.auth_locked',
	invalid_command: 'error.invalid_command',
	revision_conflict: 'error.revision_conflict',
	fault_latched: 'error.fault_latched',
	inhibited: 'error.inhibited',
	busy: 'error.busy',
	persist_failed: 'error.persist_failed'
} as const satisfies Partial<Record<ErrorCode, MessageKey>>;

/** The text of a failed request: the code of the device, else the HTTP status. */
export function errorText(status: number, code: ErrorCode | null): string {
	if (status === 0) return t('error.network');
	if (code !== null && code in ERROR_KEYS) return t(ERROR_KEYS[code as keyof typeof ERROR_KEYS]);
	return t('error.http', { status });
}

export class CommandRunner {
	outcome: Outcome = $state({ kind: 'idle' });
	#live: LiveState;
	#doneKey: (command: Command) => PlainKey;
	#pending: CommandRequest | null = null;
	/** The number of the last send. The outcome of an older send is ignored (D32). */
	#seq = 0;

	/** `doneKey` gives the text of the result, for example "Turned off." */
	constructor(live: LiveState, doneKey: (command: Command) => PlainKey) {
		this.#live = live;
		this.#doneKey = doneKey;
	}

	get busy(): boolean {
		return (
			this.outcome.kind === 'sending' || (this.outcome.kind === 'sign_in' && this.outcome.busy)
		);
	}

	/**
	 * Send a command with the revision of the state that the person saw. `revision`: the
	 * revision at the tap, if a dialog came between the tap and the send.
	 */
	async run(command: Command, revision?: number): Promise<void> {
		const rev = revision ?? this.#live.snapshot.doc?.revision;
		const body: CommandRequest = {
			request_id: newRequestId(),
			actor: { kind: 'web', id: ACTOR_ID },
			command,
			...(rev === undefined ? {} : { expected_revision: rev })
		};
		await this.#send(body);
	}

	/** Start a session with the control token. Then send the command once more. */
	async signIn(token: string): Promise<void> {
		const body = this.#pending;
		if (body === null) return;
		this.outcome = { kind: 'sign_in', error: null, busy: true };
		const r = await send('post', '/api/v3/session', { token });
		if (!r.ok) {
			const code = r.error?.error ?? null;
			const text = code === 'auth_failed' ? t('signin.wrong') : errorText(r.status, code);
			this.outcome = { kind: 'sign_in', error: text, busy: false };
			return;
		}
		// The reads can need the session too (read_auth): poll at once.
		this.#live.retryNow();
		await this.#send(body);
	}

	cancelSignIn(): void {
		this.#pending = null;
		this.outcome = { kind: 'idle' };
	}

	async #send(body: CommandRequest): Promise<void> {
		const seq = ++this.#seq;
		this.outcome = { kind: 'sending' };
		const r = await send('post', '/api/v3/command', body);
		// "Turn off" can send again while a send waits: only the newest send shows its outcome.
		if (seq !== this.#seq) {
			if (r.ok) this.#live.apply(r.data.state);
			return;
		}
		if (r.ok) {
			this.#pending = null;
			const state = r.data.state;
			this.#live.apply(state);
			this.outcome = {
				kind: 'done',
				text: t(this.#doneKey(body.command)),
				boot_id: state.boot_id,
				revision: state.revision
			};
			return;
		}
		const code = r.error?.error ?? null;
		if (r.status === 403 && code === 'auth_failed') {
			this.#pending = body;
			this.outcome = { kind: 'sign_in', error: null, busy: false };
			return;
		}
		this.#pending = null;
		const state = r.error?.state;
		if (state !== undefined) this.#live.apply(state);
		const doc = this.#live.snapshot.doc;
		this.outcome = {
			kind: 'error',
			text: errorText(r.status, code),
			boot_id: doc?.boot_id ?? null,
			revision: doc?.revision ?? null
		};
	}
}
