import js from '@eslint/js';
import { defineConfig } from 'eslint/config';
import svelte from 'eslint-plugin-svelte';
import globals from 'globals';
import ts from 'typescript-eslint';
import svelteConfig from './svelte.config.js';

export default defineConfig(
	{ ignores: ['dist/', 'playwright-report/', 'test-results/', 'src/api/schema.d.ts'] },
	js.configs.recommended,
	...ts.configs.strictTypeChecked,
	...svelte.configs.recommended,
	{
		languageOptions: {
			globals: { ...globals.browser, ...globals.node },
			parserOptions: {
				projectService: true,
				tsconfigRootDir: import.meta.dirname,
				extraFileExtensions: ['.svelte']
			}
		}
	},
	{
		files: ['**/*.svelte', '**/*.svelte.ts'],
		languageOptions: {
			parserOptions: { parser: ts.parser, svelteConfig }
		}
	},
	{
		rules: {
			'@typescript-eslint/no-explicit-any': 'error',
			'@typescript-eslint/no-floating-promises': 'error',
			'@typescript-eslint/no-empty-function': 'error',
			// A dialog of the browser is not accessible and blocks the page (CLAUDE.md).
			'no-restricted-globals': [
				'error',
				{ name: 'prompt', message: 'Use a <dialog> with a labelled field.' },
				{ name: 'confirm', message: 'Use a <dialog>.' },
				{ name: 'alert', message: 'Show the text next to its control.' }
			],
			'no-restricted-properties': [
				'error',
				{ object: 'window', property: 'prompt', message: 'Use a <dialog> with a labelled field.' },
				{ object: 'window', property: 'confirm', message: 'Use a <dialog>.' },
				{ object: 'window', property: 'alert', message: 'Show the text next to its control.' }
			],
			'svelte/no-at-html-tags': 'error'
		}
	}
);
