// Stale data (roadmap S2): after 10 s with no event, the page marks the values "Last known".
import { expect, expectAccessible, openFixture, test } from './fixtures';

test('the stopped stream shows "Last known" after 10 s', async ({ page, network }) => {
	await page.clock.install();
	await openFixture(page, network, 'stream_stopped');
	await expect(page.getByText('Connection: Online')).toBeVisible();
	await expect(page.getByText('Last known')).toHaveCount(0);
	await page.clock.runFor(10_000);
	await expect(page.getByText('Last known values')).toBeVisible();
	await expect(page.getByText(/^Connection: (Offline|No data for)/)).toBeVisible();
	await expectAccessible(page);
});
