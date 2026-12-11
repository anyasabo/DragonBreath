// The sign-in state of this browser (review 4.2 and 1.4): one store and one sign-in for the
// page. The page reads GET /api/v3/session at the start, after a restart of the heater (a new
// boot_id: the sessions are in RAM) and after each 403 `auth_failed`. The header, the Security
// group and the sign-in dialog show this store, so they always agree.
import { get, onAuthFailed, send, type Schemas } from '../api/client';

export const session: {
	/** The last state of GET /api/v3/session. null: not loaded yet. */
	doc: Schemas['SessionState'] | null;
	/** The last GET failed: its HTTP status and error code. */
	error: { status: number; code: Schemas['ErrorCode'] | null } | null;
	/** The sign-in dialog is open. */
	asking: boolean;
} = $state({ doc: null, error: null, asking: false });

/** A request that waits for the sign-in: it sends again after it, or stops after Cancel. */
export interface Waiting {
	retry(): void;
	cancel(): void;
}

let waiting: Waiting | null = null;
let loading: Promise<void> | null = null;

/** Read the session state again. Calls at the same time share one request. */
export function loadSession(): Promise<void> {
	loading ??= get('/api/v3/session')
		.then((r) => {
			if (r.ok) {
				session.doc = r.data;
				session.error = null;
			} else {
				session.error = { status: r.status, code: r.error?.error ?? null };
			}
		})
		.finally(() => {
			loading = null;
		});
	return loading;
}

// A 403 `auth_failed` of any request: the session ended (a restart of the heater, a token
// change, or the fifth session of pb_auth.c). The header must tell it.
onAuthFailed(() => void loadSession());

/** A token is set, and this browser has no session. */
export function signedOut(): boolean {
	return session.doc?.token_set === true && !session.doc.signed_in;
}

/**
 * Open the sign-in dialog. `w`: the request that waits for it, or null (the header). Only one
 * request waits: an older waiting request stops, so that one sign-in never sends two commands.
 */
export function askSignIn(w: Waiting | null): void {
	if (waiting !== null && waiting !== w) waiting.cancel();
	waiting = w;
	session.asking = true;
}

/** Close the dialog with no sign-in: the waiting request stops. */
export function cancelSignIn(): void {
	session.asking = false;
	const w = waiting;
	waiting = null;
	w?.cancel();
}

export type SignInResult =
	{ ok: true } | { ok: false; status: number; code: Schemas['ErrorCode'] | null };

/** Start a session with the control token. Then the waiting request sends again. */
export async function signIn(token: string): Promise<SignInResult> {
	const r = await send('post', '/api/v3/session', { token });
	if (!r.ok) return { ok: false, status: r.status, code: r.error?.error ?? null };
	await loadSession();
	session.asking = false;
	const w = waiting;
	waiting = null;
	w?.retry();
	return { ok: true };
}
