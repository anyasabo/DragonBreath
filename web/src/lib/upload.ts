// The firmware upload of F6: POST /api/v1/system/update with the file as the body. fetch()
// has no upload progress, so this uses XMLHttpRequest and its upload events. The v1 route
// answers with an English message and no code (D20). The result maps the status to the v3
// codes that the page has a text for: 403 `auth_failed` (the runner then shows the sign-in)
// and 409 `heater_active` (pb_portal guard_operation: a mode is on or the heater heats).
import { AUTH_HEADER, AUTH_HEADER_VALUE, type Schemas } from '../api/client';
import type { RequestResult } from './command.svelte';

export type UpdateResponse = {
	ok: true;
	rebooting: true;
	bytes?: number;
	sha256?: string;
	project?: string;
	version?: string;
};

const CODES: Partial<Record<number, Schemas['ErrorCode']>> = {
	403: 'auth_failed',
	409: 'heater_active'
};

/** Upload the file. `progress` gets the fraction of the bytes sent, 0 to 1. */
export function uploadFirmware(
	file: Blob,
	progress: (fraction: number) => void
): Promise<RequestResult<UpdateResponse>> {
	return new Promise((resolve) => {
		const xhr = new XMLHttpRequest();
		xhr.open('POST', '/api/v1/system/update');
		xhr.setRequestHeader('Content-Type', 'application/octet-stream');
		xhr.setRequestHeader(AUTH_HEADER, AUTH_HEADER_VALUE);
		xhr.upload.onprogress = (e) => {
			if (e.lengthComputable && e.total > 0) progress(e.loaded / e.total);
		};
		xhr.onload = () => {
			let json: unknown;
			try {
				json = JSON.parse(xhr.responseText);
			} catch {
				json = null;
			}
			const ok =
				xhr.status >= 200 &&
				xhr.status < 300 &&
				typeof json === 'object' &&
				json !== null &&
				(json as { ok?: unknown }).ok === true;
			if (ok) {
				resolve({ ok: true, data: json as UpdateResponse });
				return;
			}
			const code = CODES[xhr.status];
			resolve({
				ok: false,
				status: xhr.status,
				error: code === undefined ? null : { error: code }
			});
		};
		xhr.onerror = () => {
			resolve({ ok: false, status: 0, error: null });
		};
		xhr.send(file);
	});
}
