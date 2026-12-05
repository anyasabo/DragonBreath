// The attention banners (roadmap S10). A banner has a text and one control. It never sends a
// heat command. A state with no attention shows no banner.
import { commandBodies, expect, expectAccessible, openFixture, stopDevice, test } from './fixtures';

const banners = (page: import('@playwright/test').Page) =>
	page.getByRole('region', { name: 'Attention' }).getByRole('region');

test('Off while the printer prints: the print banner opens AUTO and sends nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off_printing');
	const bodies = commandBodies(page);
	const banner = page.getByRole('region', { name: 'The printer prints' });
	await expect(banner).toContainText('The printer prints ASA, but the heater is Off.');
	await expectAccessible(page);
	await banner.getByRole('button', { name: 'Set up AUTO' }).click();
	const auto = page.getByRole('radio', { name: 'AUTO', exact: true });
	await expect(auto).toBeChecked();
	await expect(auto).toBeFocused();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeVisible();
	expect(bodies).toEqual([]);
});

test('a state with no attention shows no banner', async ({ page, network }) => {
	for (const fixture of ['off', 'manual', 'auto_armed', 'dry'] as const) {
		await openFixture(page, network, fixture);
		await expect(page.getByRole('region', { name: 'Status' })).toBeVisible();
		await expect(banners(page)).toHaveCount(0);
	}
});

test('a restart in the last 30 min tells the time, the cause and the boot result', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'restarted');
	const banner = page.getByRole('region', { name: 'The heater restarted' });
	await expect(banner).toContainText(/The heater restarted at .+ after a low supply voltage\./);
	await expect(banner).toContainText(
		'AUTO is not armed, because the restart was not clean. To use AUTO, select Arm AUTO.'
	);
	await expectAccessible(page);
	await banner.getByRole('button', { name: 'Hide' }).click();
	await expect(banners(page)).toHaveCount(0);
});

test('stale data: the banner has "Try again", and it polls at once', async ({ page, network }) => {
	await page.clock.install();
	await openFixture(page, network, 'off');
	await expect(page.getByRole('region', { name: 'Status' })).toBeVisible();
	stopDevice(network);
	await page.clock.runFor(10_000);
	const banner = page.getByRole('region', { name: 'No new data' });
	await expect(banner).toBeVisible();
	await expectAccessible(page);
	const polls: string[] = [];
	page.on('request', (r) => {
		if (r.url().endsWith('/api/v3/state')) polls.push(r.url());
	});
	await banner.getByRole('button', { name: 'Try again' }).click();
	await expect.poll(() => polls.length).toBeGreaterThan(0);
});

test('a first-heat result that needs action links to the classic page', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'first_heat_wrong_roles');
	const banner = page.getByRole('region', { name: 'Check the sensors' });
	await expect(banner).toContainText('Check the plugs first.');
	await expect(banner.getByRole('link', { name: 'Open the classic page' })).toHaveAttribute(
		'href',
		'/'
	);
	await expectAccessible(page);
});
