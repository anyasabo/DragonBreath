// The MSW handlers of the API (D17): stateful, typed from the generated types, with the
// documents of api/fixtures/. The dev server runs them in a service worker (src/mocks/dev.ts),
// and Playwright runs them in Node through @msw/playwright (e2e/fixtures.ts).
//
// The device logic is simplified: a command sets the mode, the action and the reason, and
// increments the revision. Each test that needs a precise state uses a fixture.
import { http, HttpResponse } from 'msw';
import { AUTH_HEADER, type Schemas } from '../api/client';
import type { ProductDoc } from '../lib/provisioning';
import { provisioning, wifiPasswordValid } from './provisioning';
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

/** A v1 portal error: an English message, no code (dc_portal.c json_error()). */
function v1Error(status: number, message: string): Response {
	return HttpResponse.json({ ok: false, error: message }, { status });
}

function error(status: number, code: ErrorCode, extra: Record<string, unknown> = {}): Response {
	return HttpResponse.json({ error: code, ...extra }, { status, headers: { [MOCK_MARKER]: '1' } });
}

/** One event of the event stream (Server-Sent Events). */
function event(name: 'state' | 'telemetry', data: State, id?: string): string {
	return `event: ${name}\n${id === undefined ? '' : `id: ${id}\n`}data: ${JSON.stringify(data)}\n\n`;
}

/**
 * The dev server only (live mode): the chamber and the PTC move a little toward their values,
 * so that the chart shows a line. The tests (batch mode) keep the fixture values.
 */
function warm(state: State): State {
	const next = structuredClone(state);
	const step = (s: Schemas['Sensor'], to: number, rate: number): void => {
		if (s.temperature_c !== null) {
			s.temperature_c = Math.round((s.temperature_c + (to - s.temperature_c) * rate) * 10) / 10;
		}
	};
	const target = next.target.effective_c ?? 0;
	const heats = next.heater.demand && target > 0;
	step(next.sensors.chamber, heats ? target : 24.3, 0.05);
	step(next.sensors.ptc, heats ? 95 : 30, 0.2);
	// The heater sensor regulates: the regulation value follows it. A fixture with the printer
	// value (auto_holding) keeps its value.
	if (next.heater.regulation.source === 'chamber_sensor') {
		next.heater.regulation.temperature_c = next.sensors.chamber.temperature_c;
	}
	return next;
}

type Settings = Schemas['Settings'];

/**
 * A PATCH of the settings (simplified): each field must exist and be in the range of the
 * device, else nothing changes (C8). A lower `max_target_c` lowers the follow range.
 */
export function patchSettings(
	cur: Settings,
	body: Record<string, unknown>
): { ok: true; next: Settings } | { ok: false; error: Record<string, unknown> } {
	const next = structuredClone(cur);
	const fields = next as unknown as Record<string, { value: unknown; min?: number; max?: number }>;
	const bad = (field: string, constraint: string, limit: number | null = null) => ({
		ok: false as const,
		error: { error: 'invalid_setting', field, constraint, limit }
	});
	// The follow range as pb_v3_settings_patch(): fit the stored range under the new maximum
	// target, then check each given value against floor(maximum), then the order.
	const FOLLOW = ['follow_min_c', 'follow_max_c'];
	for (const [key, value] of Object.entries(body)) {
		if (key === 'ui') {
			const ui = (value ?? {}) as Record<string, unknown>;
			for (const [k, v] of Object.entries(ui)) {
				const f = (next.ui as unknown as Record<string, { value: unknown } | undefined>)[k];
				if (f === undefined) return bad(`ui.${k}`, 'unknown_field');
				f.value = v;
			}
			continue;
		}
		const f = fields[key];
		if (f === undefined || key === 'api_version' || key === 'cutoffs') {
			return bad(key, 'unknown_field');
		}
		if (FOLLOW.includes(key)) continue;
		if (typeof value === 'number' && f.min !== undefined && f.max !== undefined) {
			if (value < f.min) return bad(key, 'minimum', f.min);
			if (value > f.max) return bad(key, 'maximum', f.max);
		}
		f.value = value;
	}
	const ceiling = Math.floor(next.max_target_c.value);
	next.follow_max_c.value = Math.min(next.follow_max_c.value, ceiling);
	next.follow_min_c.value = Math.min(next.follow_min_c.value, next.follow_max_c.value);
	for (const key of FOLLOW) {
		const value = body[key];
		if (typeof value !== 'number') continue;
		const lowest = next.follow_min_c.min;
		if (value < lowest) return bad(key, 'minimum', lowest);
		if (value > ceiling) return bad(key, 'maximum', ceiling);
		(fields[key] as { value: unknown }).value = value;
	}
	if (next.follow_min_c.value > next.follow_max_c.value) {
		const min = typeof body.follow_min_c === 'number';
		return bad(
			min ? 'follow_min_c' : 'follow_max_c',
			'follow_order',
			min ? next.follow_max_c.value : next.follow_min_c.value
		);
	}
	next.follow_min_c.max = ceiling;
	next.follow_max_c.max = ceiling;
	return { ok: true, next };
}

/**
 * The fan after a command (simplified fan_reason() of pb_api_v3_json.c). `cooling`: the
 * cool-down after heat runs. The mock never ends a cool-down: a test sets a new state for that.
 */
function fanOf(state: State, cooling: boolean): State['fan'] {
	const band = state.fan.reason === 'auto_filter';
	const reason = state.safety.fault_latched
		? 'fault'
		: cooling
			? 'cooling_down'
			: state.heater.demand
				? 'heater'
				: state.mode === 'fan_only'
					? 'fan_only'
					: band
						? 'auto_filter'
						: 'off';
	const on = reason !== 'off';
	return { on, percent: on ? 100 : 0, reason };
}

/**
 * The heater with the controller of a mode that is not AUTO: it regulates on its chamber sensor
 * (pb_policy_regulation_c()). The mock does not model the printer value of AUTO.
 */
function heaterOf(state: State, heat: boolean): State['heater'] {
	const chamber = state.sensors.chamber;
	return {
		demand: heat,
		output: heat,
		duty: heat ? 1 : 0,
		constraint: heat ? 'none' : 'off',
		regulation: {
			source: 'chamber_sensor',
			temperature_c: chamber.status === 'ok' ? chamber.temperature_c : null
		}
	};
}

/**
 * A mode with no heat: `off` or `fan_only` (set_no_heat_locked() of pb_policy.c). The end of
 * heat starts the cool-down, and no command stops a cool-down.
 */
function noHeat(state: State, mode: 'off' | 'fan_only'): State {
	const next = structuredClone(state);
	const cooling = state.heater.demand || state.fan.reason === 'cooling_down';
	next.mode = mode;
	next.target = { ...next.target, source: 'none', requested_c: 0, effective_c: 0 };
	next.heater = heaterOf(state, false);
	next.run = { remaining_s: null, next_mode: null };
	next.fan = fanOf(next, cooling);
	const reason = mode === 'fan_only' ? 'mode_fan_only' : 'mode_off';
	// A latched fault stays the action and the reason (pb_policy_status.c).
	next.status = next.safety.fault_latched
		? { action: 'fault', reason: 'fault_latched', follow: 'none' }
		: {
				action: cooling ? 'cooling_down' : next.fan.on ? 'filtering' : 'off',
				reason,
				follow: 'none'
			};
	return next;
}

/** The mode, the action and the reason after a command (simplified). */
function applyCommand(state: State, command: CommandRequest['command']): State {
	// The same mode again changes nothing (pb_policy_set_fan_only()).
	if (command.name === 'fan_only' && state.mode === 'fan_only') return state;
	let next = structuredClone(state);
	switch (command.name) {
		case 'off':
		case 'fan_only':
			next = noHeat(state, command.name);
			break;
		case 'auto':
			next.mode = 'auto';
			next.status = { action: 'waiting', reason: 'no_print', follow: 'no_target' };
			next.target = { ...next.target, source: 'none', requested_c: 0, effective_c: 0 };
			next.heater = heaterOf(state, false);
			next.run = { remaining_s: null, next_mode: null };
			if (command.bed_preheat !== undefined) next.params.auto.bed_preheat = command.bed_preheat;
			break;
		case 'heat':
			next.mode = 'heat';
			next.status = { action: 'heating', reason: null, follow: 'none' };
			next.target = {
				...next.target,
				source: 'manual',
				requested_c: command.target_c,
				effective_c: command.target_c
			};
			next.heater = heaterOf(state, true);
			next.params.heat.target_c = command.target_c;
			// A Manual run that replaces AUTO goes back to AUTO at its end.
			next.run = {
				remaining_s: command.hours * 3600,
				next_mode: state.mode === 'auto' || state.run.next_mode === 'auto' ? 'auto' : 'off'
			};
			break;
		case 'dry':
			next.mode = 'dry';
			next.status = { action: 'drying', reason: null, follow: 'none' };
			next.target = {
				...next.target,
				source: 'drying',
				requested_c: command.target_c,
				effective_c: command.target_c
			};
			next.heater = heaterOf(state, true);
			next.params.dry = { target_c: command.target_c, hours: command.hours };
			next.run = { remaining_s: command.hours * 3600, next_mode: 'off' };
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
export interface MockOptions {
	/**
	 * A control token is set (C9): a command needs a session of POST /api/v3/session with this
	 * token, else 403 `auth_failed`. The dev server reads it from `?token=`.
	 */
	token?: string;
	/**
	 * A build with CONFIG_DB_REQUIRE_CONTROL_TOKEN: with no token, the first token comes only
	 * from the setup access point (the fixture setup_ap). The product schema has the token field.
	 */
	tokenRequired?: boolean;
	/** `read_auth` is on: each read also needs the session, else 403 `auth_failed`. */
	readAuth?: boolean;
	/** Change the state of the fixture before the first request, for a test of one field. */
	edit?: (state: State) => void;
	/** Change the info of the fixture before the first request. */
	info?: (info: Schemas['Info']) => void;
	/** Change the settings of the fixture before the first request. */
	settings?: (settings: Settings) => void;
}

export function createHandlers(
	fixture: FixtureName,
	stream: StreamMode,
	origin = '',
	options: MockOptions = {}
) {
	if (fixture === 'offline') {
		return [http.all(`${origin}/api/*`, () => error(500, 'internal'))];
	}
	let state = structuredClone(STATES[fixture === 'stream_stopped' ? 'off' : fixture]);
	options.edit?.(state);
	let settings = structuredClone(SETTINGS);
	options.settings?.(settings);
	let zones = structuredClone(ZONES);
	let info = structuredClone(INFOS[fixture === 'setup_ap' ? 'setup_ap' : 'station']);
	options.info?.(info);
	let streams = 0;
	let signedIn = false;
	const prov = provisioning(fixture === 'setup_ap', options.tokenRequired === true);
	let bambuScans = 0;
	/** pb_httpd_auth_ok(): the header, and with a token, the session. */
	const authorized = (request: Request) =>
		request.headers.has(AUTH_HEADER) && (token === undefined || signedIn);
	/** dc_portal.c: the setup AP is open. */
	const portalOpen = (request: Request) => fixture === 'setup_ap' || authorized(request);
	/** The control token: POST /api/v3/token changes it. */
	let token = options.token;

	/** The reads need the session: read_auth is on and a token is set. GET /session is open. */
	const readGate = () =>
		(options.readAuth === true || settings.read_auth.value) && token !== undefined;
	/** A valid token of pb_auth_token_valid(): 1 to 64 printable ASCII characters, no space. */
	const validToken = (t: string) => /^[\x21-\x7e]{1,64}$/.test(t);
	return [
		http.get(`${origin}/api/v3/*`, ({ request }) => {
			if (new URL(request.url).pathname === '/api/v3/session') return undefined;
			if (readGate() && !signedIn) return error(403, 'auth_failed');
			return undefined;
		}),
		http.get(`${origin}/api/v3/info`, () => HttpResponse.json(info)),
		// stream_stopped: the device does not answer. Only the first stream had an event.
		http.get(`${origin}/api/v3/state`, () =>
			fixture === 'stream_stopped' ? HttpResponse.error() : HttpResponse.json(state)
		),
		http.get(`${origin}/api/v3/settings`, () => HttpResponse.json(settings)),
		http.patch(`${origin}/api/v3/settings`, async ({ request }) => {
			if (token !== undefined && !signedIn) return error(403, 'auth_failed');
			const body = (await request.json().catch(() => null)) as Record<string, unknown> | null;
			if (body === null || typeof body !== 'object') return error(400, 'invalid_setting');
			const r = patchSettings(settings, body);
			if (!r.ok) return HttpResponse.json(r.error, { status: 400 });
			settings = r.next;
			state = {
				...state,
				revision: state.revision + 1,
				target: { ...state.target, maximum_c: settings.max_target_c.value }
			};
			return HttpResponse.json(settings);
		}),
		// The device actions: pb_v3_device_check() of the firmware. The mock does not restart.
		...(['restart', 'boot-inactive', 'factory-reset'] as const).map((action) =>
			http.post(`${origin}/api/v3/device/${action}`, async ({ request }) => {
				if (token !== undefined && !signedIn) return error(403, 'auth_failed');
				if (state.mode !== 'off' || state.heater.output) return error(409, 'heater_active');
				if (action === 'boot-inactive' && info.inactive_slot === null) {
					return error(409, 'empty_slot');
				}
				if (action === 'factory-reset') {
					const body = (await request.json().catch(() => null)) as { confirm?: unknown } | null;
					if (body?.confirm !== 'factory-reset') return error(400, 'confirmation_required');
				}
				// The mock restarts at once: a new boot_id, and the saved swap is active. The
				// sessions are in RAM (pb_auth.c), so a restart ends them.
				state = { ...state, boot_id: 'fedcba9876543210fedcba9876543210', revision: 1 };
				signedIn = false;
				settings = structuredClone(settings);
				settings.swap_thermistors.active = settings.swap_thermistors.value;
				return HttpResponse.json({ action: action.replace('-', '_') }, { status: 202 });
			})
		),
		// POST /api/v1/system/update: the portal of dragon-core with the guard of db_portal.c.
		// The mock "restarts" at once with the version v1.3.0 and a new boot_id.
		http.post(`${origin}/api/v1/system/update`, async ({ request }) => {
			if (token !== undefined && !signedIn) {
				return HttpResponse.json({ ok: false, error: 'unauthorized' }, { status: 403 });
			}
			if (state.mode !== 'off' || state.heater.output) {
				return HttpResponse.json(
					{ ok: false, error: 'Turn the heater off before updating.' },
					{ status: 409 }
				);
			}
			const bytes = (await request.arrayBuffer()).byteLength;
			info = { ...info, firmware: 'v1.3.0' };
			state = { ...state, boot_id: 'fedcba9876543210fedcba9876543210', revision: 1 };
			signedIn = false;
			return HttpResponse.json({ ok: true, rebooting: true, bytes, version: 'v1.3.0' });
		}),
		// POST /api/v3/first-heat: pb_v3_post_first_heat() of the firmware.
		http.post(`${origin}/api/v3/first-heat`, async ({ request }) => {
			if (token !== undefined && !signedIn) return error(403, 'auth_failed');
			const body = (await request.json().catch(() => null)) as { action?: unknown } | null;
			if (body?.action === 'apply_swap') {
				if (state.first_heat.stored !== 'wrong_roles') return error(409, 'no_wrong_roles_result');
				settings = structuredClone(settings);
				settings.swap_thermistors.value = !settings.swap_thermistors.active;
			} else if (body?.action === 'rerun') {
				state = {
					...state,
					revision: state.revision + 1,
					first_heat: { ...state.first_heat, state: 'idle', stored: 'unknown', advice_code: null }
				};
			} else {
				return error(400, 'invalid_command');
			}
			return HttpResponse.json(settings);
		}),
		http.get(`${origin}/api/v3/zones`, () => HttpResponse.json(zones)),
		http.put(`${origin}/api/v3/zones`, async ({ request }) => {
			if (token !== undefined && !signedIn) return error(403, 'auth_failed');
			const body = (await request.json().catch(() => null)) as Schemas['ZonesPut'] | null;
			if (body === null) return error(400, 'invalid_setting');
			const next = structuredClone(zones);
			// As pb_v3_zones_put_parse(): names match with no case, a new name adds a custom zone.
			const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();
			for (const [i, name] of (body.remove ?? []).entries()) {
				const at = next.zones.findIndex((z) => same(z.name, name));
				if (at < 0 || next.zones[at]?.custom !== true) {
					return error(400, 'invalid_setting', {
						field: `remove[${String(i)}]`,
						constraint: 'not_custom'
					});
				}
				next.zones.splice(at, 1);
			}
			for (const [i, set] of (body.zones ?? []).entries()) {
				if (set.target_c > next.max_c) {
					return error(400, 'invalid_setting', {
						field: `zones[${String(i)}].target_c`,
						constraint: 'maximum',
						limit: next.max_c
					});
				}
				const z = next.zones.find((x) => same(x.name, set.name));
				if (z !== undefined) {
					z.target_c = set.target_c;
					continue;
				}
				if (next.zones.filter((x) => x.custom).length >= next.custom_max) {
					return error(400, 'invalid_setting', {
						field: `zones[${String(i)}].name`,
						constraint: 'too_many',
						limit: next.custom_max
					});
				}
				next.zones.push({ ...set, default_c: 0, custom: true });
			}
			zones = next;
			return HttpResponse.json(zones);
		}),
		http.get(`${origin}/api/v3/logs`, () => HttpResponse.json(LOGS)),

		http.post(`${origin}/api/v3/command`, async ({ request }) => {
			let body: CommandRequest;
			try {
				body = (await request.json()) as CommandRequest;
			} catch {
				return error(400, 'invalid_command');
			}
			if (token !== undefined && !signedIn) return error(403, 'auth_failed');
			const { name } = body.command;
			const needsRevision = name !== 'off' && name !== 'fan_only';
			if (needsRevision && body.expected_revision !== state.revision) {
				return error(409, 'revision_conflict', { request_id: body.request_id, state });
			}
			state = applyCommand(state, body.command);
			return HttpResponse.json({ request_id: body.request_id, state });
		}),

		http.get(`${origin}/api/v3/session`, () =>
			HttpResponse.json({
				api_version: 3,
				token_set: token !== undefined,
				token_required: options.tokenRequired === true,
				signed_in: signedIn
			})
		),
		http.post(`${origin}/api/v3/session`, async ({ request }) => {
			if (token === undefined) return error(409, 'token_required');
			const body = (await request.json().catch(() => null)) as { token?: unknown } | null;
			if (body?.token !== token) return error(403, 'auth_failed');
			signedIn = true;
			return new HttpResponse(null, { status: 204 });
		}),
		http.delete(`${origin}/api/v3/session`, () => {
			signedIn = false;
			return new HttpResponse(null, { status: 204 });
		}),
		// POST /api/v3/token: pb_v3_post_token(). A change ends all sessions.
		http.post(`${origin}/api/v3/token`, async ({ request }) => {
			if (token !== undefined && !signedIn) return error(403, 'auth_failed');
			// pb_auth_decide(): with no token, a hardened build accepts only the setup AP.
			if (token === undefined && options.tokenRequired === true && fixture !== 'setup_ap') {
				return error(403, 'token_required');
			}
			const body = (await request.json().catch(() => null)) as { token?: unknown } | null;
			const next = body?.token;
			if (next !== null && next !== '' && (typeof next !== 'string' || !validToken(next))) {
				return error(400, 'invalid_command');
			}
			token = typeof next === 'string' && next !== '' ? next : undefined;
			signedIn = false;
			return HttpResponse.json({ token_set: token !== undefined });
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
						state = warm(state);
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

		// The v1 portal routes (F7). On the setup AP they are open. Else they need the
		// header and, with a token, the session (dc_portal.c require_auth()).
		http.get(`${origin}/api/v1/provisioning`, ({ request }) => {
			if (!portalOpen(request)) return v1Error(403, 'authorization required');
			return HttpResponse.json(prov);
		}),
		http.post(`${origin}/api/v1/provisioning/scan`, ({ request }) => {
			if (!portalOpen(request)) return v1Error(403, 'authorization required');
			return HttpResponse.json({ ok: true, scanning: true });
		}),
		http.post(`${origin}/api/v1/provisioning/wifi`, async ({ request }) => {
			if (!portalOpen(request)) return v1Error(403, 'authorization required');
			const body = (await request.json().catch(() => null)) as {
				ssid?: unknown;
				password?: unknown;
			} | null;
			const ssid = body?.ssid;
			const password = body?.password ?? '';
			if (typeof ssid !== 'string' || ssid === '') return v1Error(400, 'ssid is required');
			if (new TextEncoder().encode(ssid).length > 32) {
				return v1Error(400, 'SSID must be 1-32 bytes');
			}
			if (typeof password !== 'string' || !wifiPasswordValid(password)) {
				return v1Error(400, 'Wi-Fi password must be blank, 8-63 characters, or a 64-digit hex key');
			}
			return HttpResponse.json({ ok: true, rebooting: true });
		}),
		http.post(`${origin}/api/v1/provisioning/ap`, async ({ request }) => {
			if (!authorized(request)) return v1Error(403, 'authorization required');
			const body = (await request.json().catch(() => null)) as { password?: unknown } | null;
			if (body === null) return v1Error(400, 'invalid JSON');
			const password = body.password ?? '';
			if (typeof password !== 'string' || !wifiPasswordValid(password)) {
				return v1Error(400, 'AP password must be blank, 8-63 characters, or a 64-digit hex key');
			}
			return HttpResponse.json({ ok: true, rebooting: true });
		}),
		http.post(`${origin}/api/v1/provisioning/product`, async ({ request }) => {
			if (!authorized(request)) return v1Error(403, 'authorization required');
			const body = (await request.json().catch(() => null)) as {
				values?: Record<string, unknown>;
			} | null;
			if (typeof body?.values !== 'object') return v1Error(400, 'values object is required');
			const sections = (prov.product_setup as unknown as ProductDoc).sections;
			for (const field of sections.flatMap((x) => x.fields)) {
				const v = body.values[field.key];
				if (v === undefined) continue;
				if (typeof v !== 'string') return v1Error(400, `Invalid value for ${field.key}.`);
				if (!field.secret) field.value = v;
			}
			return HttpResponse.json({ ok: true });
		}),
		http.post(`${origin}/api/v3/bambu/scan`, ({ request }) => {
			if (!authorized(request)) return error(403, 'auth_failed');
			bambuScans += 1;
			return HttpResponse.json({ scanning: true });
		}),
		http.get(`${origin}/api/v3/bambu/discovered`, () =>
			HttpResponse.json({
				scanning: false,
				printers:
					bambuScans === 0
						? []
						: [
								{
									host: '192.168.1.50',
									serial: '01S00A000000001',
									model: 'X1C',
									name: 'X1C-Garage',
									age_s: 2
								}
							]
			})
		),

		http.all(`${origin}/api/*`, () => error(404, 'not_found'))
	];
}
