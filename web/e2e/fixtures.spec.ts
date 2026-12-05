import { expect, openFixture, statusRow, test } from './fixtures';

test('the fault fixture shows the action Fault', async ({ page, network }) => {
	await openFixture(page, network, 'fault');
	await expect(statusRow(page, 'Action')).toHaveText('Fault');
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
