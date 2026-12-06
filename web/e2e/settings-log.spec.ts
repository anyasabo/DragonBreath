// The group "Event log" (roadmap F8): each entry shows a clock time, and the links to the
// pages of the firmware.
import { expect, expectAccessible, openFixture, openSettings, test } from './fixtures';
import noClock from '../../api/fixtures/logs/no_clock.json' with { type: 'json' };

test('an entry with only uptime_ms shows a clock time', async ({ page, network }) => {
	await page.clock.setFixedTime(new Date('2026-12-06T12:00:00Z'));
	await openFixture(page, network, 'off');
	await page.route('**/api/v3/logs', (route) => route.fulfill({ json: noClock }));
	await openSettings(page, 'Log');
	const group = page.getByRole('region', { name: 'Event log' });
	await group.getByRole('button', { name: 'Show the log' }).click();
	const rows = group.getByRole('row');
	// The header and three entries, the newest first.
	await expect(rows).toHaveCount(4);
	await expect(rows.nth(1)).toContainText('no prefix here');
	await expect(rows.nth(1).locator('time')).toHaveAttribute('datetime', '2026-12-06T11:59:22.000Z');
	await expect(rows.nth(3).locator('time')).toHaveAttribute('datetime', '2026-12-06T11:58:21.500Z');
	for (const row of await rows.all()) {
		if ((await row.locator('time').count()) === 0) continue;
		await expect(row.locator('time')).toHaveText(/\d{1,2}:\d{2}:\d{2}/);
	}
	await expectAccessible(page);
});

test('the links to the pages of the firmware', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Log');
	const group = page.getByRole('region', { name: 'Event log' });
	for (const href of ['/console', '/diag', '/km-config', '/metrics']) {
		await expect(group.locator(`a[href="${href}"]`)).toHaveCount(1);
	}
});
