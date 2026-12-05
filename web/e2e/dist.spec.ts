// The files of dist/ that the firmware and the SBOM use (B3, B7, B8).
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import type { BundlePackage } from '../scripts/bundle-packages';
import { MOCK_MARKER } from '../src/mocks/handlers';
import { expect, test } from './fixtures';

const dist = (file: string): string =>
	readFileSync(join(import.meta.dirname, '..', 'dist', file), 'utf8');

test('the built file has no mock', () => {
	const html = dist('index.html');
	expect(html).not.toMatch(/msw|mockServiceWorker/i);
	expect(html).not.toContain(MOCK_MARKER);
});

test('the package list has the Svelte runtime and no build tool', () => {
	const names = (JSON.parse(dist('bundle-packages.json')) as BundlePackage[]).map((p) => p.name);
	expect(names).toContain('svelte');
	expect(names).not.toContain('acorn');
	expect(names).not.toContain('vite');
});
