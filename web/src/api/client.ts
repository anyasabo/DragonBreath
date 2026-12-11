// A small fetch wrapper, typed from api/openapi.yaml (src/api/schema.d.ts, `npm run gen`).
// It has no runtime dependency. It uses only relative URLs, so the page works on HTTP and
// on HTTPS behind a TLS proxy (roadmap D29).
import type { components, paths } from './schema';

export type Schemas = components['schemas'];

type Method = 'get' | 'post' | 'put' | 'patch' | 'delete';

/** The paths that have an operation for the method. */
type PathsWith<M extends Method> = {
	[P in keyof paths]: paths[P][M] extends { responses: unknown } ? P : never;
}[keyof paths];

type Operation<P extends keyof paths, M extends Method> = paths[P][M];

type JsonOf<R> = R extends { content: { 'application/json': infer B } } ? B : never;

type Responses<P extends keyof paths, M extends Method> =
	Operation<P, M> extends { responses: infer R } ? R : never;

/** The JSON body of each 2xx response. */
type SuccessBody<P extends keyof paths, M extends Method> = {
	[S in keyof Responses<P, M>]: S extends 200 | 201 | 202 | 204
		? JsonOf<Responses<P, M>[S]>
		: never;
}[keyof Responses<P, M>];

/** The JSON body of each error response. */
type ErrorBody<P extends keyof paths, M extends Method> = {
	[S in keyof Responses<P, M>]: S extends 200 | 201 | 202 | 204
		? never
		: JsonOf<Responses<P, M>[S]>;
}[keyof Responses<P, M>];

type RequestBody<P extends keyof paths, M extends Method> =
	Operation<P, M> extends { requestBody: { content: { 'application/json': infer B } } } ? B : never;

/**
 * The result of a request. `error` is the error document of the device, or null if the
 * response has no JSON body (a proxy error, for example). A 2xx with no JSON body, except
 * a 204, is not ok. A network failure gives status 0.
 */
export type ApiResult<P extends keyof paths, M extends Method> =
	| { ok: true; status: number; data: SuccessBody<P, M> }
	| { ok: false; status: number; error: ErrorBody<P, M> | null };

// The CSRF gate of the device (C9): a write with a session cookie needs this header.
export const AUTH_HEADER = 'X-DragonBreath-Auth';
export const AUTH_HEADER_VALUE = 'web';

/**
 * A request with a body (a command) stops after this time and gives status 0. Else a device that
 * takes the connection and then does not answer keeps a control at "Sending…". A timer, not
 * AbortSignal.timeout(): the Playwright clock controls a timer.
 */
export const SEND_TIMEOUT_MS = 10_000;

let authFailed: () => void = () => undefined;

/**
 * Call `fn` after each 403 `auth_failed` of a request, except of /api/v3/session (a wrong
 * token): the session of this browser ended (src/lib/session.svelte.ts).
 */
export function onAuthFailed(fn: () => void): void {
	authFailed = fn;
}

async function request<P extends keyof paths, M extends Method>(
	method: M,
	path: P,
	body?: unknown,
	signal?: AbortSignal
): Promise<ApiResult<P, M>> {
	const headers: Record<string, string> = { Accept: 'application/json' };
	const init: RequestInit = { method: method.toUpperCase(), headers, credentials: 'same-origin' };
	if (signal !== undefined) init.signal = signal;
	// The v1 portal routes check the header also on a read (dc_portal.c require_auth()).
	if (method !== 'get' || path.startsWith('/api/v1/')) {
		headers[AUTH_HEADER] = AUTH_HEADER_VALUE;
	}
	if (body !== undefined) {
		headers['Content-Type'] = 'application/json';
		init.body = JSON.stringify(body);
	}
	let response: Response;
	try {
		response = await fetch(path, init);
	} catch {
		return { ok: false, status: 0, error: null };
	}
	let json: unknown = null;
	if (response.headers.get('Content-Type')?.startsWith('application/json') === true) {
		try {
			json = await response.json();
		} catch {
			json = null;
		}
	}
	// A 2xx with no JSON document is not the device: a TLS proxy or a captive portal can
	// answer 200 with a page. Only a 204 has no body. The page never guesses a state.
	if (response.ok && json === null && response.status !== 204) {
		return { ok: false, status: response.status, error: null };
	}
	if (
		response.status === 403 &&
		path !== '/api/v3/session' &&
		(json as { error?: unknown } | null)?.error === 'auth_failed'
	) {
		authFailed();
	}
	if (response.ok) {
		// The device answers with the document of the schema. The host tests check it (C2).
		return { ok: true, status: response.status, data: json as SuccessBody<P, M> };
	}
	return { ok: false, status: response.status, error: json as ErrorBody<P, M> | null };
}

/** GET a path of the API. An aborted request gives status 0, as a network failure. */
export function get<P extends PathsWith<'get'>>(
	path: P,
	signal?: AbortSignal
): Promise<ApiResult<P, 'get'>> {
	return request('get', path, undefined, signal);
}

/**
 * Send a request (POST, PUT or PATCH). `body` is the JSON body. A route with no request body
 * (a device action) takes `undefined`.
 */
export async function send<M extends 'post' | 'put' | 'patch', P extends PathsWith<M>>(
	method: M,
	path: P,
	...[body]: [RequestBody<P, M>] extends [never] ? [] : [RequestBody<P, M>]
): Promise<ApiResult<P, M>> {
	const abort = new AbortController();
	const timer = setTimeout(() => {
		abort.abort();
	}, SEND_TIMEOUT_MS);
	try {
		return await request(method, path, body, abort.signal);
	} finally {
		clearTimeout(timer);
	}
}

/** DELETE a path of the API. */
export function del<P extends PathsWith<'delete'>>(path: P): Promise<ApiResult<P, 'delete'>> {
	return request('delete', path);
}

/**
 * A new request ID: 128 random bits as hex. `crypto.randomUUID()` needs a secure context,
 * and the heater serves plain HTTP. `crypto.getRandomValues()` works on HTTP.
 */
export function newRequestId(): string {
	const bytes = new Uint8Array(16);
	crypto.getRandomValues(bytes);
	return Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');
}
