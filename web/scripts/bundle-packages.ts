// The npm packages in the built page (roadmap B8). `npm sbom --omit dev` cannot give this list,
// because svelte is a dev dependency: Vite copies its runtime into the page. The plugin reads the
// modules of the output chunk and maps each node_modules path to its entry in package-lock.json.
// It writes dist/bundle-packages.json and the license texts in dist/bundle-licenses.txt.
// B9 turns the list into esp-idf-sbom manifests, and tools/sbom/sbom.sh adds the texts to
// licenses.txt.
import { readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import type { Plugin } from 'vite';

export const BUNDLE_PACKAGES_FILE = 'bundle-packages.json';
export const BUNDLE_LICENSES_FILE = 'bundle-licenses.txt';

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
	/** The esp-idf-sbom form: "Person: NAME" or "Organization: NAME". */
	supplier: string;
}

/** Reads the files of a package directory. */
export interface PackageReader {
	/** The parsed package.json. */
	manifest: (dir: string) => unknown;
	/** The text of the license file, or null if the package has none. */
	licenseText: (dir: string) => string | null;
}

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

interface Manifest {
	homepage?: unknown;
	repository?: unknown;
	author?: unknown;
}

/** The repository as an https URL, or null. */
function repositoryUrl(m: Manifest): string | null {
	const repo =
		typeof m.repository === 'string'
			? m.repository
			: (m.repository as { url?: unknown } | undefined)?.url;
	if (typeof repo !== 'string') return null;
	// The shorthands of npm: "user/repo" and "github:user/repo" are on GitHub.
	const short = /^(?:(github|gitlab|bitbucket):)?([\w.-]+\/[\w.-]+)$/.exec(repo);
	if (short?.[2] !== undefined) {
		const host = { github: 'github.com', gitlab: 'gitlab.com', bitbucket: 'bitbucket.org' };
		return `https://${host[(short[1] ?? 'github') as keyof typeof host]}/${short[2]}`;
	}
	return repo
		.replace(/^git\+/, '')
		.replace(/^git:\/\//, 'https://')
		.replace(/\.git$/, '');
}

/** The URL of the project: the homepage, else the repository, else the npm page. */
function projectUrl(m: Manifest, name: string): string {
	const url =
		typeof m.homepage === 'string'
			? m.homepage
			: (repositoryUrl(m) ?? `https://www.npmjs.com/package/${name}`);
	// esp-idf-sbom refuses a url that is not a URL (B9): fail here, before the firmware build.
	if (!/^https:\/\/[^\s/]+/.test(url)) {
		throw new Error(`${name}: the project URL "${url}" does not start with https://`);
	}
	return url;
}

/** The author as a person, else the owner of the GitHub repository, else the npm package. */
function supplier(m: Manifest, name: string): string {
	const author =
		typeof m.author === 'string' ? m.author : (m.author as { name?: unknown } | null)?.name;
	if (typeof author === 'string' && author.trim() !== '') {
		return `Person: ${author.replace(/\s*[<(].*$/, '').trim()}`;
	}
	const owner = /^https:\/\/github\.com\/([^/]+)\//.exec(repositoryUrl(m) ?? '')?.[1];
	return `Organization: ${owner ?? `npm package ${name}`}`;
}

/**
 * The lock keys of the packages of the module IDs. A module of the app (src/) is our code. A
 * module that is neither ours nor in node_modules (a virtual module of a plugin) throws: its
 * code would be in the page with no SBOM entry.
 */
function packageKeys(moduleIds: Iterable<string>, root: string): Set<string> {
	const keys = new Set<string>();
	for (const id of moduleIds) {
		const key = lockKey(id, root);
		if (key !== null) keys.add(key);
		else if (!(id.split('?')[0] ?? '').startsWith(`${root}/src/`)) {
			throw new Error(`${id}: code in the page from no package of the lock`);
		}
	}
	return keys;
}

/**
 * The packages of the module IDs, sorted by name. It throws if a module is in no lock entry,
 * or if an entry has no version or no license: the license check of B9 needs each one.
 */
export function bundlePackages(
	moduleIds: Iterable<string>,
	root: string,
	lock: PackageLock,
	read: PackageReader
): BundlePackage[] {
	const list: BundlePackage[] = [];
	for (const key of packageKeys(moduleIds, root)) {
		const entry = lock.packages[key];
		const name = packageName(key);
		if (entry === undefined) throw new Error(`${key}: not in package-lock.json`);
		if (entry.version === undefined) throw new Error(`${name}: no version in package-lock.json`);
		if (entry.license === undefined || entry.license === '') {
			throw new Error(`${name}: no license in package-lock.json`);
		}
		if (list.some((p) => p.name === name)) {
			throw new Error(`${name}: two versions in the page`);
		}
		const manifest = (read.manifest(join(root, key)) ?? {}) as Manifest;
		list.push({
			name,
			version: entry.version,
			license: entry.license,
			purl: purl(name, entry.version),
			url: projectUrl(manifest, name),
			supplier: supplier(manifest, name)
		});
	}
	return list.sort((a, b) => a.name.localeCompare(b.name));
}

/** The license texts of the packages, each with a heading. It throws if a package has no license file. */
export function licenseTexts(
	packages: readonly { name: string; version: string; key: string }[],
	root: string,
	read: PackageReader
): string {
	return packages
		.map(({ name, version, key }) => {
			const text = read.licenseText(join(root, key));
			if (text === null) throw new Error(`${name}: no license file in ${key}`);
			return `==== ${name} ${version} (npm) ====\n\n${text.trim()}\n`;
		})
		.join('\n');
}

/** The files of a package directory on disk. */
const diskReader: PackageReader = {
	manifest: (dir) => JSON.parse(readFileSync(join(dir, 'package.json'), 'utf8')) as unknown,
	licenseText: (dir) => {
		const file = readdirSync(dir)
			.sort()
			.find((f) => /^licen[cs]e(\.(md|txt))?$/i.test(f));
		return file === undefined ? null : readFileSync(join(dir, file), 'utf8');
	}
};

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
			const list = bundlePackages(ids, root, lock, diskReader);
			const keys = new Map([...packageKeys(ids, root)].map((k) => [packageName(k), k]));
			const withKeys = list.map((p) => ({ ...p, key: keys.get(p.name) ?? '' }));
			this.emitFile({
				type: 'asset',
				fileName: BUNDLE_PACKAGES_FILE,
				source: JSON.stringify(list, null, '\t') + '\n'
			});
			this.emitFile({
				type: 'asset',
				fileName: BUNDLE_LICENSES_FILE,
				source: licenseTexts(withKeys, root, diskReader)
			});
		}
	};
}
