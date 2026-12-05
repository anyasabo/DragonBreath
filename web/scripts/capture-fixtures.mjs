#!/usr/bin/env node
// Capture API v3 documents from a heater with the phase C firmware (roadmap B3). Only Anya
// runs it, on her LAN. The tests and the agents use only api/fixtures/.
//   node scripts/capture-fixtures.mjs HOST [OUT_DIR]
// It sends only GET requests to /api/v3: info, state, settings and zones. It does not read
// /api/v3/logs: the log text can name a network. If read_auth is on, set DRAGONBREATH_TOKEN.
// It replaces device_id, boot_id and each ssid with a placeholder (scripts/redact.mjs).
// OUT_DIR (default ../captures/api-v3-DATE, ignored by git) gets KIND/captured.json. Read
// each file, then copy it to a test or a fixture by hand.
import { mkdir, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { redact } from './redact.mjs';

const PATHS = {
	info: '/api/v3/info',
	state: '/api/v3/state',
	settings: '/api/v3/settings',
	zones: '/api/v3/zones'
};

const [host, outArg] = process.argv.slice(2);
if (host === undefined || !/^[A-Za-z0-9.-]+(:\d+)?$/.test(host)) {
	console.error(
		'usage: node scripts/capture-fixtures.mjs HOST [OUT_DIR]   (HOST: a name or an IPv4 address)'
	);
	process.exit(2);
}
const out =
	outArg ??
	join(
		import.meta.dirname,
		'..',
		'..',
		'captures',
		`api-v3-${new Date().toISOString().slice(0, 10)}`
	);
/** @type {Record<string, string>} */
const headers = { Accept: 'application/json' };
const token = process.env['DRAGONBREATH_TOKEN'];
if (token !== undefined && token !== '') headers['Authorization'] = `Bearer ${token}`;

for (const [kind, path] of Object.entries(PATHS)) {
	const response = await fetch(`http://${host}${path}`, { method: 'GET', headers });
	if (!response.ok) {
		console.error(`${path}: HTTP ${String(response.status)}`);
		process.exit(1);
	}
	const doc = redact(await response.json());
	await mkdir(join(out, kind), { recursive: true });
	await writeFile(join(out, kind, 'captured.json'), JSON.stringify(doc, null, '\t') + '\n');
	console.log(`${path} -> ${join(out, kind, 'captured.json')}`);
}
