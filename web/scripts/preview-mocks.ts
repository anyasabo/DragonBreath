// The built page with the mocks, for a measurement of the built file (roadmap A2, Lighthouse):
//   npm run build && DB_PREVIEW_FIXTURE=fault npm run preview:mocks
// vite.preview.config.ts adds this plugin: the preview then answers /api/ with the MSW handlers
// of src/mocks/, with the fixture of DB_PREVIEW_FIXTURE (default off), as ?fixture=NAME of the
// dev server. vite.config.ts does not load the mocks, so a build never sees them.
// Playwright does not use this: it routes the requests in the browser (e2e/fixtures.ts).
import { readFileSync } from 'node:fs';
import type { IncomingMessage, ServerResponse } from 'node:http';
import { join } from 'node:path';
import { getResponse, type RequestHandler } from 'msw';
import type { Plugin } from 'vite';
import { createHandlers, type FixtureName } from '../src/mocks/handlers.ts';

const VARIABLE = 'DB_PREVIEW_FIXTURE';

// The API has JSON bodies only (and the firmware upload of v1, which Lighthouse does not send).
async function body(req: IncomingMessage): Promise<string | null> {
	if (req.method === 'GET' || req.method === 'HEAD') return null;
	const chunks: Buffer[] = [];
	for await (const chunk of req) chunks.push(chunk as Buffer);
	return Buffer.concat(chunks).toString('utf8');
}

async function answer(
	handlers: RequestHandler[],
	origin: string,
	req: IncomingMessage,
	res: ServerResponse
): Promise<boolean> {
	const headers = new Headers();
	for (const [name, value] of Object.entries(req.headers)) {
		if (typeof value === 'string') headers.set(name, value);
	}
	const request = new Request(new URL(req.url ?? '/', origin), {
		method: req.method ?? 'GET',
		headers,
		body: await body(req)
	});
	const response = await getResponse(handlers, request);
	if (response === undefined) return false;
	res.statusCode = response.status;
	response.headers.forEach((value, name) => {
		res.setHeader(name, value);
	});
	if (response.body !== null) {
		for await (const chunk of response.body) res.write(chunk);
	}
	res.end();
	return true;
}

export function previewMocksPlugin(): Plugin {
	return {
		name: 'dragonbreath-preview-mocks',
		configurePreviewServer(server) {
			const fixture = process.env[VARIABLE] ?? 'off';
			let handlers: RequestHandler[] | null = null;
			// The firmware serves this file at /favicon.ico (db_portal.c, favicon_get()).
			const favicon = readFileSync(
				join(server.config.root, '..', 'components', 'db_portal', 'www', 'favicon.png')
			);
			server.middlewares.use((req, res, next) => {
				if (req.url === '/favicon.ico') {
					res.setHeader('Content-Type', 'image/png');
					res.end(favicon);
					return;
				}
				if (!(req.url ?? '').startsWith('/api/')) {
					next();
					return;
				}
				const origin = `http://${req.headers.host ?? '127.0.0.1'}`;
				// The batch stream: each connection gets a complete answer (as in Playwright).
				handlers ??= createHandlers(fixture as FixtureName, 'batch', origin);
				answer(handlers, origin, req, res).then(
					(done) => {
						if (!done) next();
					},
					(err: unknown) => {
						next(err);
					}
				);
			});
		}
	};
}
