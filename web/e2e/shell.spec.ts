// The shell of roadmap S1: the heading, the two places, the connection state and axe.
import { expect, expectAccessible, openFixture, test } from './fixtures';

test('the shell has the heading and no axe violation', async ({ page }) => {
	await page.goto('/');
	await expect(page.getByRole('heading', { level: 1, name: 'DragonBreath' })).toBeVisible();
	await expectAccessible(page);
});

test('the navigation has two places and marks the current place', async ({ page }) => {
	await page.goto('/');
	const nav = page.getByRole('navigation', { name: 'Places' });
	const dashboard = nav.getByRole('link', { name: 'Dashboard' });
	const settings = nav.getByRole('link', { name: 'Settings' });
	await expect(dashboard).toHaveAttribute('aria-current', 'page');
	await expect(settings).not.toHaveAttribute('aria-current');
	await settings.click();
	await expect(settings).toHaveAttribute('aria-current', 'page');
	await expect(dashboard).not.toHaveAttribute('aria-current');
	await expect(
		page.getByRole('heading', { level: 2, name: 'Settings', exact: true })
	).toBeFocused();
	await expect(page.getByRole('link', { name: 'Open the classic page' })).toHaveAttribute(
		'href',
		'/'
	);
});

test('the connection state is text', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await expect(page.getByText('Connection: Online')).toBeVisible();
	await openFixture(page, network, 'offline');
	await expect(page.getByText('Connection: Offline')).toBeVisible();
});

for (const width of [320, 390, 1280]) {
	for (const hash of ['#/', '#/settings']) {
		test(`no axe violation at ${String(width)} px on ${hash}`, async ({ page }) => {
			await page.setViewportSize({ width, height: 800 });
			await page.goto(`/${hash}`);
			await expect(page.getByRole('heading', { level: 1 })).toBeVisible();
			await expect(page.getByText('Connection: Online')).toBeVisible();
			await expectAccessible(page);
		});
	}
}
