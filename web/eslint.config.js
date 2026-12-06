import js from '@eslint/js';
import { defineConfig } from 'eslint/config';
import svelte from 'eslint-plugin-svelte';
import globals from 'globals';
import ts from 'typescript-eslint';
import svelteConfig from './svelte.config.js';

// A dialog of the browser is not accessible and blocks the page (CLAUDE.md).
const DIALOGS = [
	{ name: 'prompt', message: 'Use a <dialog> with a labelled field.' },
	{ name: 'confirm', message: 'Use a <dialog>.' },
	{ name: 'alert', message: 'Show the text next to its control.' }
];

export default defineConfig(
	{
		ignores: ['dist/', 'dist-pseudo/', 'playwright-report/', 'test-results/', 'src/api/schema.d.ts']
	},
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
			'no-restricted-globals': ['error', ...DIALOGS],
			'no-restricted-properties': [
				'error',
				{ object: 'window', property: 'prompt', message: 'Use a <dialog> with a labelled field.' },
				{ object: 'window', property: 'confirm', message: 'Use a <dialog>.' },
				{ object: 'window', property: 'alert', message: 'Show the text next to its control.' }
			],
			'svelte/no-at-html-tags': 'error'
		}
	},
	{
		// The browser code: tsconfig.json has the Node types for the tests and the tools, so
		// TypeScript does not find a Node API in src/. This rule finds it.
		files: ['src/**/*.ts', 'src/**/*.svelte'],
		ignores: ['src/**/*.test.ts'],
		rules: {
			'no-restricted-imports': [
				'error',
				{ patterns: [{ group: ['node:*'], message: 'The page runs in a browser.' }] }
			],
			'no-restricted-globals': [
				'error',
				...DIALOGS,
				...['process', 'Buffer', 'global', 'require', '__dirname', '__filename'].map((name) => ({
					name,
					message: 'The page runs in a browser.'
				}))
			]
		}
	}
);
