// runCommand() of roadmap S4: one runner for each control. It disables the control and shows
// "Sending…", then the result or the error next to the control. A 403 `auth_failed` opens the
// one sign-in dialog of the page (src/lib/session.svelte.ts). After the sign-in, the runner
// sends the same request once more: the same request_id and the same expected_revision. If the
// state changed, the device answers 409 and the page shows the new state.
import { newRequestId, send, type Schemas } from '../api/client';
import { t, type MessageKey, type PlainKey } from './i18n';
import type { LiveState } from './live';
import { tick } from 'svelte';
import { askSignIn, loadSession } from './session.svelte';

export type Command = Schemas['CommandRequest']['command'];
type CommandRequest = Schemas['CommandRequest'];
type ErrorCode = Schemas['ErrorCode'];

/** The actor ID of this page (at most 31 characters). The device keeps a replay cache for it. */
const ACTOR_ID = `web-${newRequestId().slice(0, 16)}`;

export type Outcome =
	| { kind: 'idle' }
	| { kind: 'sending' }
	/** `boot_id` and `revision`: the state after the command. A later state hides the result. */
	| { kind: 'done'; text: string; boot_id: string | null; revision: number | null }
	/** `boot_id` and `revision`: the state when the error came. A later state hides the error. */
	| { kind: 'error'; text: string; boot_id: string | null; revision: number | null }
	/** The device needs the control token: the request waits for the sign-in dialog. */
	| { kind: 'sign_in' };

/** The text of each error code that a command or a sign-in can get. */
export const ERROR_KEYS = {
	internal: 'error.internal',
	not_found: 'error.not_found',
	token_required: 'error.token_required',
	auth_locked: 'error.auth_locked',
	invalid_command: 'error.invalid_command',
	revision_conflict: 'error.revision_conflict',
	fault_latched: 'error.fault_latched',
	inhibited: 'error.inhibited',
	busy: 'error.busy',
	persist_failed: 'error.persist_failed',
	invalid_setting: 'error.invalid_setting',
	no_wrong_roles_result: 'error.no_wrong_roles_result',
	heater_active: 'error.heater_active',
	empty_slot: 'error.empty_slot',
	confirmation_required: 'error.confirmation_required'
} as const satisfies Partial<Record<ErrorCode, MessageKey>>;

/** The text of a failed request: the code of the device, else the HTTP status. */
export function errorText(status: number, code: ErrorCode | null): string {
	if (status === 0) return t('error.network');
	if (code !== null && code in ERROR_KEYS) return t(ERROR_KEYS[code as keyof typeof ERROR_KEYS]);
	return t('error.http', { status });
}

type State = Schemas['State'];

/** The result of a request of the API, with the error document of v3. */
export type RequestResult<T> =
	{ ok: true; data: T } | { ok: false; status: number; error: Schemas['Error'] | null };

interface Pending<T> {
	request: () => Promise<RequestResult<T>>;
	/** The control that sent the request: the focus goes back to it after the sign-in. */
	opener: Opener | null;
	/** The text of the result, or a function of the response, for a text that tells the new state. */
	done: string | ((data: T) => string);
}

/** What CommandStatus shows of a runner. */
export interface RunnerView {
	readonly outcome: Outcome;
}

/**
 * The runner of one control that sends a request: a command, a save of settings or a device
 * action. It shows "Sending…", then the result or the error. A 403 `auth_failed` opens the
 * sign-in dialog, and after the sign-in the runner sends the same request once more.
 */
export class RequestRunner<T> implements RunnerView {
	outcome: Outcome = $state({ kind: 'idle' });
	#live: LiveState;
	#stateOf: (data: T) => State | undefined;
	#onResult: (r: RequestResult<T>) => void;
	#errorText: (status: number, code: ErrorCode | null) => string;
	/** A command: its result and its error go away after a later state. */
	#tracksState: boolean;
	/** The number of the last send. The outcome of an older send is ignored (D32). */
	#seq = 0;

	/**
	 * `stateOf`: the state document of a response, which the page applies (a command). Then a
	 * later state hides the result. `onResult`: the result of each send that is the newest,
	 * also after a sign-in. `errorText`: the text of a failed request (default: the text of
	 * the v3 error code).
	 */
	constructor(
		live: LiveState,
		options: {
			stateOf?: (data: T) => State | undefined;
			onResult?: (r: RequestResult<T>) => void;
			errorText?: (status: number, code: ErrorCode | null) => string;
		} = {}
	) {
		this.#live = live;
		this.#stateOf = options.stateOf ?? (() => undefined);
		this.#tracksState = options.stateOf !== undefined;
		this.#onResult = options.onResult ?? (() => undefined);
		this.#errorText = options.errorText ?? errorText;
	}

	get busy(): boolean {
		return this.outcome.kind === 'sending';
	}

	/** Send a request. `done` is the text of the result, for example "Saved." */
	async send(
		request: () => Promise<RequestResult<T>>,
		done: string | ((data: T) => string)
	): Promise<void> {
		await this.#send({ request, done, opener: focusedOpener() });
	}

	async #send(p: Pending<T>): Promise<void> {
		const seq = ++this.#seq;
		this.outcome = { kind: 'sending' };
		const r = await p.request();
		// A control can send again while a send waits: only the newest send shows its outcome.
		if (seq !== this.#seq) {
			const state = r.ok ? this.#stateOf(r.data) : undefined;
			if (state !== undefined) this.#live.apply(state);
			return;
		}
		if (r.ok) {
			const state = this.#stateOf(r.data);
			if (state !== undefined) this.#live.apply(state);
			this.outcome = {
				kind: 'done',
				text: typeof p.done === 'string' ? p.done : p.done(r.data),
				boot_id: state?.boot_id ?? null,
				revision: state?.revision ?? null
			};
			this.#onResult(r);
			return;
		}
		const code = r.error?.error ?? null;
		if (r.status === 403 && code === 'auth_failed') {
			// The session ended. client.ts tells the store for its requests, the upload (XHR)
			// does not go through it, so read it here too. Calls at the same time share one read.
			void loadSession();
			this.outcome = { kind: 'sign_in' };
			askSignIn({
				action: p.opener?.control.textContent.trim() || null,
				retry: () => {
					void this.#send(p).then(() => refocus(p.opener));
				},
				cancel: () => {
					// Only if this send is still the newest and still waits.
					if (seq !== this.#seq || this.outcome.kind !== 'sign_in') return;
					this.outcome = {
						kind: 'error',
						text: t('signin.not_sent'),
						boot_id: null,
						revision: null
					};
					void refocus(p.opener);
				}
			});
			return;
		}
		const state = r.error?.state;
		if (state !== undefined) this.#live.apply(state);
		// The error of a command goes away after a later state. Other errors stay.
		const doc = state ?? (this.#tracksState ? this.#live.snapshot.doc : null);
		this.outcome = {
			kind: 'error',
			text: this.#errorText(r.status, code),
			boot_id: doc?.boot_id ?? null,
			revision: doc?.revision ?? null
		};
		this.#onResult(r);
	}
}

/**
 * The body of POST /api/v3/command, with a new request ID. A send after a sign-in uses the same
 * body again: the same request ID and the same expected revision.
 */
export function commandBody(command: Command, revision?: number): CommandRequest {
	return {
		request_id: newRequestId(),
		actor: { kind: 'web', id: ACTOR_ID },
		command,
		...(revision === undefined ? {} : { expected_revision: revision })
	};
}

/** The control that sent a request, and the status line of its outcome (CommandStatus). */
interface Opener {
	control: HTMLElement;
	status: HTMLElement | null;
}

/** The focused control at a send, before the runner disables it. */
function focusedOpener(): Opener | null {
	if (typeof document === 'undefined') return null;
	const control = document.activeElement;
	if (!(control instanceof HTMLElement) || control === document.body) return null;
	// The nearest status line of an outcome around the control: it has tabindex="-1".
	let status: HTMLElement | null = null;
	for (let el = control.parentElement; el !== null && status === null; el = el.parentElement) {
		status = el.querySelector<HTMLElement>('.outcome > p[tabindex="-1"]');
	}
	return { control, status };
}

/**
 * Put the focus back on the control after the sign-in dialog. The control was disabled while it
 * sent, so the browser gave the focus to <body>, and the dialog gave it back to <body> (review
 * M3). If the result replaced the control (AUTO armed), the focus goes to the status line of
 * the outcome, next to where the control was.
 */
async function refocus(opener: Opener | null): Promise<void> {
	await tick();
	if (opener === null || document.activeElement !== document.body) return;
	if (opener.control.isConnected) opener.control.focus();
	else if (opener.status?.isConnected === true) opener.status.focus();
}

/** The runner of a command of POST /api/v3/command. */
export class CommandRunner extends RequestRunner<Schemas['CommandResponse']> {
	#live: LiveState;
	#doneKey: (command: Command) => PlainKey;

	/** `doneKey` gives the text of the result, for example "Turned off." */
	constructor(live: LiveState, doneKey: (command: Command) => PlainKey) {
		super(live, { stateOf: (data) => data.state });
		this.#live = live;
		this.#doneKey = doneKey;
	}

	/**
	 * Send a command with the revision of the state that the person saw. `revision`: the
	 * revision at the tap, if a dialog came between the tap and the send.
	 */
	async run(command: Command, revision?: number): Promise<void> {
		const body = commandBody(command, revision ?? this.#live.snapshot.doc?.revision);
		await this.send(() => send('post', '/api/v3/command', body), t(this.#doneKey(command)));
	}
}
