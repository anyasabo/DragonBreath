import { defineConfig, devices } from '@playwright/test';

// The tests open only the local preview server of the built file. Playwright runs its own
// Chromium with --no-sandbox (the default when chromiumSandbox is false): the devspace host
// blocks unprivileged user namespaces. In the devspace, PLAYWRIGHT_BROWSERS_PATH is in
// $DEVSPACE_DEPS (tools/ui.sh), so the browser survives a reset.
const port = 4173;
// The pseudo build (T1, dist-pseudo/): only e2e/pseudo.spec.ts runs against it.
const pseudoPort = 4175;

export default defineConfig({
	testDir: './e2e',
	forbidOnly: !!process.env['CI'],
	retries: 0,
	reporter: process.env['CI'] ? [['github'], ['list']] : 'list',
	use: {
		baseURL: `http://127.0.0.1:${String(port)}`,
		trace: 'retain-on-failure'
	},
	projects: [
		{ name: 'chromium', use: { ...devices['Desktop Chrome'] }, testIgnore: 'pseudo.spec.ts' },
		{
			name: 'pseudo',
			use: { ...devices['Desktop Chrome'], baseURL: `http://127.0.0.1:${String(pseudoPort)}` },
			testMatch: 'pseudo.spec.ts'
		}
	],
	webServer: [
		{
			command: `npx vite preview --port ${String(port)}`,
			url: `http://127.0.0.1:${String(port)}/`,
			reuseExistingServer: false
		},
		{
			command: `npx vite preview --mode pseudo --port ${String(pseudoPort)} --outDir dist-pseudo`,
			url: `http://127.0.0.1:${String(pseudoPort)}/`,
			reuseExistingServer: false
		}
	]
});
