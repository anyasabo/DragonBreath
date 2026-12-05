import { afterEach, describe, expect, test, vi } from 'vitest';
import { del, get, newRequestId, send } from './client';

function jsonResponse(status: number, body: unknown): Response {
	return new Response(JSON.stringify(body), {
		status,
		headers: { 'Content-Type': 'application/json' }
	});
}

afterEach(() => {
	vi.unstubAllGlobals();
});

describe('client', () => {
	test('GET uses the relative path and no CSRF header', async () => {
		const fetchMock = vi.fn<typeof fetch>().mockResolvedValue(jsonResponse(200, { x: 1 }));
		vi.stubGlobal('fetch', fetchMock);
		const r = await get('/api/v3/state');
		expect(r.ok).toBe(true);
		const [url, init] = fetchMock.mock.calls[0] ?? [];
		expect(url).toBe('/api/v3/state');
		expect(init?.method).toBe('GET');
		expect(init?.headers).not.toHaveProperty('X-DragonBreath-Auth');
	});

	test('POST sends JSON with the CSRF header', async () => {
		const fetchMock = vi.fn<typeof fetch>().mockResolvedValue(jsonResponse(200, {}));
		vi.stubGlobal('fetch', fetchMock);
		await send('post', '/api/v3/command', {
			request_id: 'r1',
			actor: { kind: 'web', id: 'ui' },
			command: { name: 'off' }
		});
		const init = fetchMock.mock.calls[0]?.[1];
		expect(init?.headers).toMatchObject({
			'X-DragonBreath-Auth': 'web',
			'Content-Type': 'application/json'
		});
		expect(JSON.parse(init?.body as string)).toMatchObject({ command: { name: 'off' } });
	});

	test('an error response gives the error document', async () => {
		vi.stubGlobal(
			'fetch',
			vi.fn<typeof fetch>().mockResolvedValue(jsonResponse(403, { error: 'auth_failed' }))
		);
		const r = await get('/api/v3/state');
		expect(r).toEqual({ ok: false, status: 403, error: { error: 'auth_failed' } });
	});

	test('a 200 with no JSON body (a proxy or a captive portal page) is an error', async () => {
		vi.stubGlobal(
			'fetch',
			vi
				.fn<typeof fetch>()
				.mockResolvedValue(
					new Response('<html>sign in</html>', { headers: { 'Content-Type': 'text/html' } })
				)
		);
		expect(await get('/api/v3/state')).toEqual({ ok: false, status: 200, error: null });
	});

	test('a 200 with a broken JSON body is an error', async () => {
		vi.stubGlobal(
			'fetch',
			vi
				.fn<typeof fetch>()
				.mockResolvedValue(
					new Response('{"mode":', { headers: { 'Content-Type': 'application/json' } })
				)
		);
		expect(await get('/api/v3/state')).toEqual({ ok: false, status: 200, error: null });
	});

	test('a 204 with no body is a success', async () => {
		vi.stubGlobal(
			'fetch',
			vi.fn<typeof fetch>().mockResolvedValue(new Response(null, { status: 204 }))
		);
		expect(await del('/api/v3/session')).toEqual({ ok: true, status: 204, data: null });
	});

	test('a network failure gives status 0', async () => {
		vi.stubGlobal('fetch', vi.fn<typeof fetch>().mockRejectedValue(new TypeError('offline')));
		expect(await get('/api/v3/state')).toEqual({ ok: false, status: 0, error: null });
	});

	test('request IDs are 32 hex digits and differ', () => {
		const a = newRequestId();
		expect(a).toMatch(/^[0-9a-f]{32}$/);
		expect(newRequestId()).not.toBe(a);
	});
});
