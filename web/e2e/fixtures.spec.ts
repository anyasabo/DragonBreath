import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { expect, openFixture, test } from './fixtures';

test('the fault fixture shows the action Fault', async ({ page, network }) => {
	await openFixture(page, network, 'fault');
	await expect(page.getByRole('definition')).toHaveText('Fault');
});

test('the offline fixture shows the error', async ({ page, network }) => {
	await openFixture(page, network, 'offline');
	await expect(page.getByRole('alert')).toContainText('did not send its state');
});

test('a request to another host fails the test', async ({ page, foreignRequests }) => {
	await page.goto('/');
	await page.evaluate(async () => {
		await fetch('https://example.invalid/x').catch(() => undefined);
	});
	expect(foreignRequests).toEqual(['https://example.invalid/x']);
	foreignRequests.length = 0;
});

test('the built file has no mock', () => {
	const html = readFileSync(join(import.meta.dirname, '..', 'dist', 'index.html'), 'utf8');
	expect(html).not.toContain('msw');
	expect(html).not.toContain('mockServiceWorker');
});
