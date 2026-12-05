import { svelte } from '@sveltejs/vite-plugin-svelte';
import { defineConfig } from 'vitest/config';
import { viteSingleFile } from 'vite-plugin-singlefile';

// One HTML file with the script and the style inline (D2). The firmware serves it gzipped.
export default defineConfig({
	plugins: [svelte(), viteSingleFile()],
	build: {
		// The output is deterministic: no file name hashes in a single file, no source map.
		sourcemap: false,
		reportCompressedSize: false
	},
	server: { host: '127.0.0.1', strictPort: true },
	preview: { host: '127.0.0.1', strictPort: true },
	test: {
		include: ['src/**/*.test.ts', 'scripts/**/*.test.ts']
	}
});
