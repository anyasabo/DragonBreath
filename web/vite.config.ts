import { svelte } from '@sveltejs/vite-plugin-svelte';
import { msw } from 'msw/vite';
import type { Plugin } from 'vite';
import { defineConfig } from 'vitest/config';
import { viteSingleFile } from 'vite-plugin-singlefile';
import { securityHeadersPlugin } from './scripts/csp.ts';
import { gzipPagePlugin } from './scripts/gzip.ts';
import { bundlePackagesPlugin } from './scripts/bundle-packages.ts';
import { pseudoCatalogPlugin } from './scripts/pseudo.ts';

// The dev server starts src/mocks/dev.ts (the MSW worker, then the app) in place of
// src/main.ts. A build never sees the mocks.
function devMocks(): Plugin {
	return {
		name: 'dragonbreath-dev-mocks',
		apply: 'serve',
		transformIndexHtml: (html) => html.replace('/src/main.ts', '/src/mocks/dev.ts')
	};
}

// One HTML file with the script and the style inline (D2). The firmware serves it gzipped.
export default defineConfig(({ command }) => ({
	plugins: [
		svelte(),
		pseudoCatalogPlugin(),
		...(command === 'serve' ? [msw(), devMocks()] : []),
		bundlePackagesPlugin(),
		viteSingleFile(),
		securityHeadersPlugin(),
		gzipPagePlugin()
	],
	build: {
		// One file has no module to preload. The polyfill is code of Vite that the SBOM does not list.
		modulePreload: { polyfill: false },
		// The output is deterministic: no file name hashes in a single file, no source map.
		sourcemap: false,
		reportCompressedSize: false
	},
	server: { host: '127.0.0.1', strictPort: true },
	preview: { host: '127.0.0.1', strictPort: true },
	test: {
		include: ['src/**/*.test.ts', 'scripts/**/*.test.ts']
	}
}));
