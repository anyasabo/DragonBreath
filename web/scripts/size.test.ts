import { describe, expect, test } from 'vitest';
import { formatReport, sizeReport } from './size.ts';

const ROOT = '/w/web';
// Text that gzip cannot make small: the numbers 0 to 999.
const big = 'const a = "' + Array.from({ length: 1000 }, (_, i) => String(i)).join(',') + '";';

describe('sizeReport', () => {
	const report = sizeReport({
		root: ROOT,
		page: '<html>' + big + '</html>',
		modules: [
			{ id: `${ROOT}/src/lib/i18n/en.ts`, code: 'export const en = { a: "Turn off" };' },
			{ id: `${ROOT}/src/components/Big.svelte`, code: big },
			{ id: `${ROOT}/node_modules/svelte/src/internal/client/runtime.js`, code: 'let x = 1;' },
			{ id: `${ROOT}/src/empty.ts`, code: null }
		],
		top: 2
	});

	test('has the gzip size of the page', () => {
		expect(report.page.bytes).toBeGreaterThan(report.page.gzip);
		expect(report.page.gzip).toBeGreaterThan(0);
	});

	test('has the message catalog as its own row', () => {
		expect(report.catalog?.name).toBe('src/lib/i18n/en.ts');
	});

	test('lists the largest modules first, at most `top`, with paths from the root', () => {
		expect(report.modules.map((m) => m.name)).toEqual([
			'src/components/Big.svelte',
			'src/lib/i18n/en.ts'
		]);
	});

	test('sums the packages of node_modules by package', () => {
		expect(report.packages.map((p) => p.name)).toEqual(['svelte']);
	});

	test('prints a table with the page first', () => {
		const text = formatReport(report);
		expect(text.split('\n')[0]).toMatch(/^Page \(index\.html\.gz\)/);
		expect(text).toContain('src/components/Big.svelte');
	});
});
