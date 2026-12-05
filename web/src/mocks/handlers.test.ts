import { readdirSync } from 'node:fs';
import { join } from 'node:path';
import { getResponse } from 'msw';
import { describe, expect, test, vi } from 'vitest';
import type { Schemas } from '../api/client';
import { STATES } from './fixtures';
import { createHandlers, FIXTURE_NAMES } from './handlers';

const BASE = 'http://127.0.0.1:5173';

async function call(
	handlers: ReturnType<typeof createHandlers>,
	method: string,
	path: string,
	body?: unknown
): Promise<Response> {
	const init: RequestInit = { method };
	if (body !== undefined) {
		init.body = JSON.stringify(body);
		init.headers = { 'Content-Type': 'application/json' };
	}
	const r = await getResponse(handlers, new Request(BASE + path, init), { baseUrl: BASE });
	if (r === undefined) throw new Error(`no handler for ${method} ${path}`);
	return r;
}

function command(name: 'off' | 'clear_fault', revision?: number): Schemas['CommandRequest'] {
	return {
		request_id: 'r1',
		actor: { kind: 'web', id: 'test' },
		command: { name },
		...(revision === undefined ? {} : { expected_revision: revision })
	};
}

describe('the mock handlers', () => {
	test('each state fixture of api/fixtures/ is a fixture name', () => {
		const dir = join(import.meta.dirname, '..', '..', '..', 'api', 'fixtures', 'state');
		const files = readdirSync(dir).map((f) => f.replace(/\.json$/, ''));
		expect(Object.keys(STATES).sort()).toEqual(files.sort());
		expect(FIXTURE_NAMES).toEqual(expect.arrayContaining([...files, 'offline', 'stream_stopped']));
	});

	test('a command changes the state and its revision', async () => {
		const handlers = createHandlers('fault', 'batch');
		const before = (await (
			await call(handlers, 'GET', '/api/v3/state')
		).json()) as Schemas['State'];
		const r = await call(
			handlers,
			'POST',
			'/api/v3/command',
			command('clear_fault', before.revision)
		);
		expect(r.status).toBe(200);
		const after = (await (await call(handlers, 'GET', '/api/v3/state')).json()) as Schemas['State'];
		expect(after.revision).toBe(before.revision + 1);
		expect(after.safety.fault_latched).toBe(false);
	});

	test('a stale revision gives 409 revision_conflict, but off always works', async () => {
		const handlers = createHandlers('manual', 'batch');
		const stale = await call(handlers, 'POST', '/api/v3/command', command('clear_fault', 0));
		expect(stale.status).toBe(409);
		expect(await stale.json()).toMatchObject({ error: 'revision_conflict' });
		const off = await call(handlers, 'POST', '/api/v3/command', command('off'));
		expect(((await off.json()) as Schemas['CommandResponse']).state.mode).toBe('off');
	});

	test('the batch stream sends state, telemetry and retry', async () => {
		const r = await call(createHandlers('off', 'batch'), 'GET', '/api/v3/events');
		expect(r.headers.get('Content-Type')).toBe('text/event-stream');
		const text = await r.text();
		expect(text).toMatch(/^event: state\nid: \d+\ndata: \{.*\}\n\nevent: telemetry\ndata: /);
		expect(text.endsWith('retry: 2000\n\n')).toBe(true);
	});

	test('a body that is not JSON gives 400 invalid_command, as the device does', async () => {
		const r = await getResponse(
			createHandlers('off', 'batch'),
			new Request(`${BASE}/api/v3/command`, { method: 'POST', body: '{"command":' }),
			{ baseUrl: BASE }
		);
		expect(r?.status).toBe(400);
		expect(await r?.json()).toEqual({ error: 'invalid_command' });
	});

	test('the live stream sends state, then telemetry each 2 s', async () => {
		vi.useFakeTimers();
		try {
			const r = await call(createHandlers('manual', 'live'), 'GET', '/api/v3/events');
			const reader = r.body?.getReader();
			if (reader === undefined) throw new Error('no body');
			const text = async (): Promise<string> =>
				new TextDecoder().decode((await reader.read()).value);
			expect(await text()).toMatch(/^event: state\nid: \d+\ndata: /);
			await vi.advanceTimersByTimeAsync(2000);
			expect(await text()).toMatch(/^event: telemetry\ndata: /);
			await vi.advanceTimersByTimeAsync(2000);
			expect(await text()).toMatch(/^event: telemetry\n/);
			await reader.cancel();
		} finally {
			vi.useRealTimers();
		}
	});

	test('stream_stopped fails the poll of the state with a network error', async () => {
		const r = await call(createHandlers('stream_stopped', 'batch'), 'GET', '/api/v3/state');
		expect(r.type).toBe('error');
	});

	test('offline fails each request', async () => {
		const r = await call(createHandlers('offline', 'batch'), 'GET', '/api/v3/state');
		expect(r.status).toBe(500);
	});

	test('an unknown API path gives 404 not_found', async () => {
		const r = await call(createHandlers('off', 'batch'), 'GET', '/api/v3/nothing');
		expect(r.status).toBe(404);
	});
});
