// The MSW handlers of the API (D17): stateful, typed from the generated types, with the
// documents of api/fixtures/. The dev server runs them in a service worker (src/mocks/dev.ts),
// and Playwright runs them in Node through @msw/playwright (e2e/fixtures.ts).
//
// The device logic is simplified: a command sets the mode, the action and the reason, and
// increments the revision. Each test that needs a precise state uses a fixture.
import { http, HttpResponse } from 'msw';
import type { Schemas } from '../api/client';
import { INFOS, LOGS, SETTINGS, STATES, ZONES, type StateFixture } from './fixtures';

/** The scenarios that are not a state document. */
export const SCENARIOS = ['stream_stopped', 'offline'] as const;
export type FixtureName = StateFixture | (typeof SCENARIOS)[number];

export const FIXTURE_NAMES: readonly FixtureName[] = [
	...(Object.keys(STATES) as StateFixture[]),
	...SCENARIOS
];

export function isFixtureName(name: string): name is FixtureName {
	return (FIXTURE_NAMES as readonly string[]).includes(name);
}

/**
 * live: the event stream stays open, with a `telemetry` event each 2 s (the dev server).
 * batch: each connection gets a `state` and a `telemetry` event, then the stream ends with
 * `retry: 2000`, and the EventSource connects again 2 s later. @msw/playwright answers through
 * page.route(), which sends a response only when its body is complete.
 */
export type StreamMode = 'live' | 'batch';

const TELEMETRY_MS = 2000;

type State = Schemas['State'];
type CommandRequest = Schemas['CommandRequest'];
type ErrorCode = Schemas['ErrorCode'];

/** A header of each mock error. e2e/fixtures.spec.ts checks that the built file has no such text. */
export const MOCK_MARKER = 'X-DragonBreath-Mock';

function error(status: number, code: ErrorCode, extra: Record<string, unknown> = {}): Response {
	return HttpResponse.json({ error: code, ...extra }, { status, headers: { [MOCK_MARKER]: '1' } });
}

/** One event of the event stream (Server-Sent Events). */
function event(name: 'state' | 'telemetry', data: State, id?: string): string {
	return `event: ${name}\n${id === undefined ? '' : `id: ${id}\n`}data: ${JSON.stringify(data)}\n\n`;
}

/** The mode, the action and the reason after a command (simplified). */
function applyCommand(state: State, command: CommandRequest['command']): State {
	const next = structuredClone(state);
	switch (command.name) {
		case 'off':
			next.mode = 'off';
			next.status = { ...next.status, action: 'off', reason: 'mode_off' };
			next.run = { remaining_s: null };
			break;
		case 'auto':
			next.mode = 'auto';
			next.status = { ...next.status, action: 'waiting', reason: 'no_print' };
			break;
		case 'heat':
			next.mode = 'heat';
			next.status = { ...next.status, action: 'heating', reason: null };
			next.run = { remaining_s: command.hours * 3600 };
			break;
		case 'dry':
			next.mode = 'dry';
			next.status = { ...next.status, action: 'drying', reason: null };
			next.run = { remaining_s: command.hours * 3600 };
			break;
		case 'filter':
			break;
		case 'clear_fault':
			next.safety = { ...next.safety, fault_latched: false, code: 'none' };
			if (next.status.action === 'fault') {
				next.status = { ...next.status, action: 'off', reason: 'mode_off' };
			}
			break;
	}
	next.revision = state.revision + 1;
	return next;
}

/**
 * The handlers of one fixture. Each call has its own state. `origin` makes the paths absolute:
 * @msw/playwright resolves a relative path against the Referer header, and the page sends
 * none (Referrer-Policy: no-referrer, B5).
 */
export function createHandlers(fixture: FixtureName, stream: StreamMode, origin = '') {
	if (fixture === 'offline') {
		return [http.all(`${origin}/api/*`, () => error(500, 'internal'))];
	}
	let state = structuredClone(STATES[fixture === 'stream_stopped' ? 'off' : fixture]);
	const info = INFOS[fixture === 'setup_ap' ? 'setup_ap' : 'station'];
	let streams = 0;

	return [
		http.get(`${origin}/api/v3/info`, () => HttpResponse.json(info)),
		// stream_stopped: the device does not answer. Only the first stream had an event.
		http.get(`${origin}/api/v3/state`, () =>
			fixture === 'stream_stopped' ? HttpResponse.error() : HttpResponse.json(state)
		),
		http.get(`${origin}/api/v3/settings`, () => HttpResponse.json(SETTINGS)),
		http.get(`${origin}/api/v3/zones`, () => HttpResponse.json(ZONES)),
		http.get(`${origin}/api/v3/logs`, () => HttpResponse.json(LOGS)),

		http.post(`${origin}/api/v3/command`, async ({ request }) => {
			let body: CommandRequest;
			try {
				body = (await request.json()) as CommandRequest;
			} catch {
				return error(400, 'invalid_command');
			}
			const { name } = body.command;
			const needsRevision = name !== 'off' && name !== 'filter';
			if (needsRevision && body.expected_revision !== state.revision) {
				return error(409, 'revision_conflict', { request_id: body.request_id, state });
			}
			state = applyCommand(state, body.command);
			return HttpResponse.json({ request_id: body.request_id, state });
		}),

		// stream_stopped: the first connection gets one state event and ends. The next
		// connection stays open with no event.
		http.get(`${origin}/api/v3/events`, ({ request }) => {
			streams += 1;
			const headers = { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store' };
			if (fixture === 'stream_stopped' && streams > 1) {
				return new HttpResponse(new ReadableStream(), { headers });
			}
			const first = event('state', state, String(state.revision));
			if (fixture === 'stream_stopped') {
				return new HttpResponse(first + `retry: ${String(TELEMETRY_MS)}\n\n`, { headers });
			}
			if (stream === 'batch') {
				const body = first + event('telemetry', state) + `retry: ${String(TELEMETRY_MS)}\n\n`;
				return new HttpResponse(body, { headers });
			}
			const encoder = new TextEncoder();
			let timer: ReturnType<typeof setInterval> | undefined;
			const body = new ReadableStream<Uint8Array>({
				start(controller) {
					controller.enqueue(encoder.encode(first));
					timer = setInterval(() => {
						controller.enqueue(encoder.encode(event('telemetry', state)));
					}, TELEMETRY_MS);
					request.signal.addEventListener('abort', () => {
						clearInterval(timer);
					});
				},
				cancel() {
					clearInterval(timer);
				}
			});
			return new HttpResponse(body, { headers });
		}),

		http.all(`${origin}/api/*`, () => error(404, 'not_found'))
	];
}
