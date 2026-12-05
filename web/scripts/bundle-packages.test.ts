import { describe, expect, test } from 'vitest';
import {
	bundlePackages,
	licenseTexts,
	type PackageLock,
	type PackageReader
} from './bundle-packages.ts';

const ROOT = '/repo/web';

const lock: PackageLock = {
	packages: {
		'': { name: 'dragonbreath-ui' },
		'node_modules/svelte': {
			version: '5.60.2',
			license: 'MIT',
			resolved: 'https://registry.npmjs.org/svelte/-/svelte-5.60.2.tgz'
		},
		'node_modules/acorn': { version: '8.15.0', license: 'MIT' },
		'node_modules/@scope/lib': { version: '1.0.0', license: 'Apache-2.0' },
		'node_modules/@scope/lib/node_modules/inner': { version: '2.0.0', license: 'ISC' }
	}
};

const manifests: Record<string, object> = {
	svelte: { repository: { type: 'git', url: 'git+https://github.com/sveltejs/svelte.git' } },
	'@scope/lib': { homepage: 'https://example.org/lib', author: { name: 'Ada Example' } },
	'@scope/lib/node_modules/inner': { author: 'Bo Example <bo@example.org>' }
};

const key = (dir: string): string => dir.replace(`${ROOT}/node_modules/`, '');
const read: PackageReader = {
	manifest: (dir) => manifests[key(dir)],
	licenseText: (dir) => (key(dir) === 'ghost-license' ? null : `License of ${key(dir)}`)
};

describe('bundlePackages', () => {
	test('lists the packages of the output modules, not the build tools', () => {
		// The module graph of a build: the app, the Svelte runtime, and a scoped package with a
		// nested dependency. acorn is a compiler package: no output module.
		const ids = [
			`${ROOT}/src/main.ts`,
			`${ROOT}/node_modules/svelte/src/internal/client/index.js`,
			`${ROOT}/node_modules/svelte/src/index-client.js?v=1`,
			`${ROOT}/node_modules/@scope/lib/index.js`,
			`${ROOT}/node_modules/@scope/lib/node_modules/inner/x.js`
		];
		const list = bundlePackages(ids, ROOT, lock, read);
		expect(list.map((p) => p.name)).toEqual(['@scope/lib', 'inner', 'svelte']);
		expect(list.find((p) => p.name === 'svelte')).toEqual({
			name: 'svelte',
			version: '5.60.2',
			license: 'MIT',
			purl: 'pkg:npm/svelte@5.60.2',
			url: 'https://github.com/sveltejs/svelte',
			supplier: 'Organization: sveltejs'
		});
		expect(list.find((p) => p.name === '@scope/lib')).toMatchObject({
			purl: 'pkg:npm/%40scope/lib@1.0.0',
			url: 'https://example.org/lib',
			supplier: 'Person: Ada Example'
		});
		expect(list.find((p) => p.name === 'inner')?.supplier).toBe('Person: Bo Example');
		expect(list.map((p) => p.name)).not.toContain('acorn');
	});

	test('a package with no license in the lock fails', () => {
		const ids = [`${ROOT}/node_modules/@scope/lib/node_modules/inner/x.js`];
		const bad: PackageLock = {
			packages: { 'node_modules/@scope/lib/node_modules/inner': { version: '2.0.0' } }
		};
		expect(() => bundlePackages(ids, ROOT, bad, read)).toThrow(/inner.*license/);
	});

	test('a virtual module with code in the page fails: it is in no package', () => {
		expect(() => bundlePackages(['\0vite/modulepreload-polyfill.js'], ROOT, lock, read)).toThrow(
			/modulepreload-polyfill/
		);
	});

	test('a module that is not in the lock fails', () => {
		expect(() => bundlePackages([`${ROOT}/node_modules/ghost/a.js`], ROOT, lock, read)).toThrow(
			/ghost/
		);
	});

	test('the license texts have a heading for each package', () => {
		const text = licenseTexts(
			[{ name: 'svelte', version: '5.60.2', key: 'node_modules/svelte' }],
			ROOT,
			read
		);
		expect(text).toBe('==== svelte 5.60.2 (npm) ====\n\nLicense of svelte\n');
	});

	test('a package with no license file fails', () => {
		expect(() =>
			licenseTexts(
				[{ name: 'ghost-license', version: '1.0.0', key: 'node_modules/ghost-license' }],
				ROOT,
				read
			)
		).toThrow(/ghost-license.*license file/);
	});
});
