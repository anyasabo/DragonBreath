import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { MOCK_MARKER } from '../src/mocks/handlers';
import { expect, openFixture, test } from './fixtures';

test('the fault fixture shows the action Fault', async ({ page, network }) => {
	await openFixture(page, network, 'fault');
	await expect(page.getByRole('definition')).toHaveText('Fault');
});

test('the offline fixture shows the error', async ({ page, network }) => {
	const state = page.waitForResponse('**/api/v3/state');
	await openFixture(page, network, 'offline');
	expect((await state).status()).toBe(500);
	await expect(page.getByRole('alert')).toContainText('did not send its state');
});

// about:blank has no CSP: the CSP of the page blocks the request before the route sees it.
test('a request to another host fails the test', async ({ page, foreignRequests }) => {
	await page.goto('about:blank');
	await page.evaluate(async () => {
		await fetch('https://example.invalid/x').catch(() => undefined);
	});
	expect(foreignRequests).toEqual(['https://example.invalid/x']);
	foreignRequests.length = 0;
});

test('the built file has no mock', () => {
	const html = readFileSync(join(import.meta.dirname, '..', 'dist', 'index.html'), 'utf8');
	expect(html).not.toMatch(/msw|mockServiceWorker/i);
	expect(html).not.toContain(MOCK_MARKER);
});
