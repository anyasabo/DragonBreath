// The size of the page and its main parts after gzip (D39): `mise run size:ui` runs
// `npm run size`. It builds the page, then prints the gzip size of the page, of the message
// catalog, of the largest modules and of each npm package in the page.
// A module size is the gzip size of the module alone, before minification. Thus it is an
// estimate of its part of the page: gzip finds less repeated text in one module than in the
// page, and the minifier makes the code smaller. Use it to compare modules, not to add them.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import type { Plugin } from 'vite';
import { gzipPage } from './gzip.ts';

export interface SizedModule {
	id: string;
	/** The rendered code, or null for a module with no output. */
	code: string | null;
}

export interface Row {
	name: string;
	bytes: number;
	gzip: number;
}

export interface SizeReport {
	page: Row;
	/** The message catalog (src/lib/i18n/en.ts), or null if the page has none. */
	catalog: Row | null;
	/** The largest modules by gzip size, at most `top`. */
	modules: Row[];
	/** The modules of each npm package, together. */
	packages: Row[];
}

const CATALOG = 'src/lib/i18n/en.ts';
const NODE_MODULES = 'node_modules/';

function row(name: string, text: string): Row {
	return { name, bytes: Buffer.byteLength(text, 'utf8'), gzip: gzipPage(text).length };
}

/** The package of a path in node_modules: "svelte" or "@scope/name". */
function packageOf(name: string): string | null {
	const i = name.lastIndexOf(NODE_MODULES);
	if (i < 0) return null;
	const parts = name.slice(i + NODE_MODULES.length).split('/');
	return parts[0]?.startsWith('@') === true ? parts.slice(0, 2).join('/') : (parts[0] ?? null);
}

export function sizeReport(input: {
	root: string;
	page: string;
	modules: SizedModule[];
	top: number;
}): SizeReport {
	const rows: Row[] = [];
	const packageCode = new Map<string, string>();
	for (const m of input.modules) {
		if (m.code === null || m.code === '') continue;
		const path = m.id.split('?')[0] ?? m.id;
		const name = path.startsWith(`${input.root}/`) ? path.slice(input.root.length + 1) : path;
		rows.push(row(name, m.code));
		const pkg = packageOf(name);
		if (pkg !== null) packageCode.set(pkg, (packageCode.get(pkg) ?? '') + m.code);
	}
	const byGzip = (a: Row, b: Row): number => b.gzip - a.gzip || a.name.localeCompare(b.name);
	return {
		page: row('Page (index.html.gz)', input.page),
		catalog: rows.find((r) => r.name === CATALOG) ?? null,
		modules: rows.sort(byGzip).slice(0, input.top),
		packages: [...packageCode].map(([name, code]) => row(name, code)).sort(byGzip)
	};
}

function line(r: Row): string {
	return `${r.name.padEnd(64)} ${String(r.gzip).padStart(7)} ${String(r.bytes).padStart(8)}`;
}

export function formatReport(r: SizeReport): string {
	const out = [
		`${line(r.page)}  (gzip, raw bytes)`,
		'',
		'Message catalog (gzip alone, before minification):',
		r.catalog === null ? '  none' : `  ${line(r.catalog)}`,
		'',
		`The ${String(r.modules.length)} largest modules (gzip alone, before minification):`,
		...r.modules.map((m) => `  ${line(m)}`),
		'',
		'npm packages in the page (gzip alone, before minification):',
		...r.packages.map((p) => `  ${line(p)}`)
	];
	return out.join('\n');
}

/** Build the page with Vite and keep the rendered code of each module. */
async function buildAndMeasure(root: string): Promise<SizeReport> {
	const { build } = await import('vite');
	const modules: SizedModule[] = [];
	const capture: Plugin = {
		name: 'dragonbreath-size',
		apply: 'build',
		// The normal order: vite-plugin-singlefile removes the chunks in its post hook.
		generateBundle(_options, bundle) {
			for (const file of Object.values(bundle)) {
				if (file.type !== 'chunk') continue;
				for (const [id, info] of Object.entries(file.modules)) {
					modules.push({ id, code: info.code });
				}
			}
		}
	};
	await build({ root, logLevel: 'warn', plugins: [capture] });
	const page = readFileSync(join(root, 'dist', 'index.html'), 'utf8');
	return sizeReport({ root, page, modules, top: 15 });
}

if (import.meta.main) {
	const root = join(import.meta.dirname, '..');
	console.log(formatReport(await buildAndMeasure(root)));
}
