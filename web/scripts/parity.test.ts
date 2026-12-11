// The parity table (roadmap F9): each row that stays names a Playwright test, and the test
// exists in web/e2e/.
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, it } from 'vitest';
import { checkParity } from './parity';

const WEB = join(import.meta.dirname, '..');
const e2e = Object.fromEntries(
	readdirSync(join(WEB, 'e2e'))
		.filter((f) => f.endsWith('.spec.ts'))
		.map((f) => [f, readFileSync(join(WEB, 'e2e', f), 'utf8')])
);

describe('checkParity', () => {
	it('reports a row that names a missing test', () => {
		const table = [
			'| Feature | Old route | New UI | Test |',
			'|---|---|---|---|',
			'| Filter | `filter` | Fan only | `fan.spec.ts` › the user text has one name for the fan |',
			'| Chart | v2 `state` | S11 | `chart.spec.ts` › a test that does not exist |',
			'| Lease | v2 `heartbeat` | Removed | |'
		].join('\n');
		expect(checkParity(table, e2e)).toEqual([
			'Chart: no test "a test that does not exist" in chart.spec.ts'
		]);
	});

	it('reports a row that stays and names no test', () => {
		const table = [
			'| Feature | Old route | New UI | Test |',
			'|---|---|---|---|',
			'| LEDs | x | F5 | |'
		].join('\n');
		expect(checkParity(table, e2e)).toEqual(['LEDs: no test, and the row is not "Removed"']);
	});

	it('web/PARITY.md names only tests that exist', () => {
		const table = readFileSync(join(WEB, 'PARITY.md'), 'utf8');
		expect(checkParity(table, e2e)).toEqual([]);
	});
});
