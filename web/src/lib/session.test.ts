// The session store (review 4.2): the order of the reads, and the one waiting request.
import { afterEach, describe, expect, test, vi } from 'vitest';
import { askSignIn, cancelSignIn, loadSession, session, signIn } from './session.svelte';

type Answer = { status: number; body: unknown };

/** A fake fetch: each request waits until the test answers it. */
function fakeFetch() {
	const pending: { method: string; path: string; answer: (a: Answer) => void }[] = [];
	vi.stubGlobal(
		'fetch',
		(path: string, init: RequestInit) =>
			new Promise<Response>((resolve) => {
				pending.push({
					method: init.method ?? 'GET',
					path,
					answer: ({ status, body }) => {
						resolve(
							new Response(body === null ? null : JSON.stringify(body), {
								status,
								headers: body === null ? {} : { 'Content-Type': 'application/json' }
							})
						);
					}
				});
			})
	);
	return pending;
}

const doc = (signed_in: boolean) => ({
	api_version: 3,
	token_set: true,
	token_required: false,
	signed_in
});

/** Let the promise callbacks run. */
const settle = () => new Promise((r) => setTimeout(r, 0));

afterEach(() => {
	vi.unstubAllGlobals();
	session.doc = null;
	session.asking = false;
});

describe('the session store', () => {
	test('a sign-in reads the session again, also while an older read waits', async () => {
		const pending = fakeFetch();
		// A read starts before the sign-in (for example after a 403 of a poll).
		const old = loadSession();
		const done = signIn('secret');
		await settle();
		const post = pending.find((p) => p.method === 'POST');
		post?.answer({ status: 204, body: null });
		await settle();
		// The old read answers "not signed in", from before the sign-in.
		pending[0]?.answer({ status: 200, body: doc(false) });
		await old;
		await settle();
		const reads = pending.filter((p) => p.method === 'GET');
		expect(reads).toHaveLength(2);
		reads[1]?.answer({ status: 200, body: doc(true) });
		await done;
		expect(session.doc?.signed_in).toBe(true);
	});

	test('an older read that answers last does not replace a newer one', async () => {
		const pending = fakeFetch();
		const a = loadSession();
		const b = loadSession(true);
		await settle();
		pending[1]?.answer({ status: 200, body: doc(true) });
		pending[0]?.answer({ status: 200, body: doc(false) });
		await Promise.all([a, b]);
		expect(session.doc?.signed_in).toBe(true);
	});

	test('a second waiting request stops the first', () => {
		const first = { retry: vi.fn(), cancel: vi.fn(), action: 'A' };
		const second = { retry: vi.fn(), cancel: vi.fn(), action: 'B' };
		askSignIn(first);
		askSignIn(second);
		expect(first.cancel).toHaveBeenCalledOnce();
		expect(session.waitingAction).toBe('B');
		cancelSignIn();
		expect(second.cancel).toHaveBeenCalledOnce();
		expect(session.asking).toBe(false);
		expect(session.waitingAction).toBeNull();
	});
});
