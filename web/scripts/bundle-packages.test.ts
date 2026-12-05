import { describe, expect, test } from 'vitest';
import { bundlePackages, type PackageLock } from './bundle-packages.ts';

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
	'@scope/lib': { homepage: 'https://example.org/lib' },
	'@scope/lib/node_modules/inner': {}
};

const read = (dir: string): unknown => manifests[dir.replace(`${ROOT}/node_modules/`, '')];

describe('bundlePackages', () => {
	test('lists the packages of the output modules, not the build tools', () => {
		// The module graph of a build: the app, the Svelte runtime, a scoped package with a nested
		// dependency, and a Vite virtual module. acorn is a compiler package: no output module.
		const ids = [
			`${ROOT}/src/main.ts`,
			`${ROOT}/node_modules/svelte/src/internal/client/index.js`,
			`${ROOT}/node_modules/svelte/src/index-client.js?v=1`,
			`${ROOT}/node_modules/@scope/lib/index.js`,
			`${ROOT}/node_modules/@scope/lib/node_modules/inner/x.js`,
			'\0vite/modulepreload-polyfill.js'
		];
		const list = bundlePackages(ids, ROOT, lock, read);
		expect(list.map((p) => p.name)).toEqual(['@scope/lib', 'inner', 'svelte']);
		expect(list.find((p) => p.name === 'svelte')).toEqual({
			name: 'svelte',
			version: '5.60.2',
			license: 'MIT',
			purl: 'pkg:npm/svelte@5.60.2',
			url: 'https://github.com/sveltejs/svelte'
		});
		expect(list.find((p) => p.name === '@scope/lib')).toMatchObject({
			purl: 'pkg:npm/%40scope/lib@1.0.0',
			url: 'https://example.org/lib'
		});
		expect(list.map((p) => p.name)).not.toContain('acorn');
	});

	test('a package with no license in the lock fails', () => {
		const ids = [`${ROOT}/node_modules/@scope/lib/node_modules/inner/x.js`];
		const bad: PackageLock = {
			packages: { 'node_modules/@scope/lib/node_modules/inner': { version: '2.0.0' } }
		};
		expect(() => bundlePackages(ids, ROOT, bad, read)).toThrow(/inner.*license/);
	});

	test('a module that is not in the lock fails', () => {
		expect(() => bundlePackages([`${ROOT}/node_modules/ghost/a.js`], ROOT, lock, read)).toThrow(
			/ghost/
		);
	});
});
