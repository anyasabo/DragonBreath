// The npm packages in the built page (roadmap B8). `npm sbom --omit dev` cannot give this list,
// because svelte is a dev dependency: Vite copies its runtime into the page. The plugin reads the
// modules of the output chunk and maps each node_modules path to its entry in package-lock.json.
// It writes dist/bundle-packages.json. B9 turns the list into esp-idf-sbom manifests.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import type { Plugin } from 'vite';

export const BUNDLE_PACKAGES_FILE = 'bundle-packages.json';

export interface LockEntry {
	name?: string;
	version?: string;
	license?: string;
	resolved?: string;
}

export interface PackageLock {
	packages: Record<string, LockEntry>;
}

export interface BundlePackage {
	name: string;
	version: string;
	license: string;
	purl: string;
	url: string;
}

/** Reads the package.json of a package directory. */
export type ManifestReader = (dir: string) => unknown;

const NODE_MODULES = '/node_modules/';

/** The lock key of a module: node_modules/NAME, or a nested node_modules/A/node_modules/B. */
function lockKey(id: string, root: string): string | null {
	const path = id.split('?')[0] ?? '';
	if (!path.startsWith(`${root}/`) || !path.includes(NODE_MODULES)) return null;
	const rel = path.slice(root.length + 1);
	const parts = rel.split('/');
	let end = 0;
	for (let i = 0; i < parts.length; i++) {
		if (parts[i] !== 'node_modules') continue;
		end = i + 1 + (parts[i + 1]?.startsWith('@') === true ? 2 : 1);
	}
	return parts.slice(0, end).join('/');
}

function packageName(key: string): string {
	return key.slice(key.lastIndexOf('node_modules/') + 'node_modules/'.length);
}

function purl(name: string, version: string): string {
	return `pkg:npm/${name.replace(/^@/, '%40')}@${version}`;
}

/** The URL of the project: the homepage, else the repository as an https URL. */
function projectUrl(manifest: unknown, name: string): string {
	const m = (manifest ?? {}) as { homepage?: unknown; repository?: unknown };
	if (typeof m.homepage === 'string') return m.homepage;
	const repo =
		typeof m.repository === 'string'
			? m.repository
			: (m.repository as { url?: unknown } | undefined)?.url;
	if (typeof repo === 'string') {
		return repo
			.replace(/^git\+/, '')
			.replace(/^git:\/\//, 'https://')
			.replace(/\.git$/, '');
	}
	return `https://www.npmjs.com/package/${name}`;
}

/**
 * The packages of the module IDs, sorted by name. It throws if a module is in no lock entry,
 * or if an entry has no version or no license: the license check of B9 needs each one.
 */
export function bundlePackages(
	moduleIds: Iterable<string>,
	root: string,
	lock: PackageLock,
	readManifest: ManifestReader
): BundlePackage[] {
	const keys = new Set<string>();
	for (const id of moduleIds) {
		const key = lockKey(id, root);
		if (key !== null) keys.add(key);
	}
	const list: BundlePackage[] = [];
	for (const key of keys) {
		const entry = lock.packages[key];
		const name = packageName(key);
		if (entry === undefined) throw new Error(`${key}: not in package-lock.json`);
		if (entry.version === undefined) throw new Error(`${name}: no version in package-lock.json`);
		if (entry.license === undefined || entry.license === '') {
			throw new Error(`${name}: no license in package-lock.json`);
		}
		list.push({
			name,
			version: entry.version,
			license: entry.license,
			purl: purl(name, entry.version),
			url: projectUrl(readManifest(join(root, key)), name)
		});
	}
	return list.sort((a, b) => a.name.localeCompare(b.name));
}

/** Write dist/bundle-packages.json from the rendered modules of the output chunks. */
export function bundlePackagesPlugin(): Plugin {
	let root = '';
	return {
		name: 'dragonbreath-bundle-packages',
		apply: 'build',
		configResolved(config) {
			root = config.root;
		},
		// The normal order: vite-plugin-singlefile removes the chunks in its post hook.
		generateBundle(_options, bundle) {
			const ids: string[] = [];
			for (const file of Object.values(bundle)) {
				if (file.type !== 'chunk') continue;
				for (const [id, info] of Object.entries(file.modules)) {
					if (info.renderedLength > 0) ids.push(id);
				}
			}
			const lock = JSON.parse(readFileSync(join(root, 'package-lock.json'), 'utf8')) as PackageLock;
			const read: ManifestReader = (dir) =>
				JSON.parse(readFileSync(join(dir, 'package.json'), 'utf8')) as unknown;
			const list = bundlePackages(ids, root, lock, read);
			this.emitFile({
				type: 'asset',
				fileName: BUNDLE_PACKAGES_FILE,
				source: JSON.stringify(list, null, '\t') + '\n'
			});
		}
	};
}
