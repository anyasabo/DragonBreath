// Fan only (roadmap S9, review 1.2, 1.3 and 3.7): a mode of the mode card, as the fan_only mode
// of a Home Assistant climate entity. The fan runs with no heat. "Turn off" sends one command and
// stops fan only. Its result tells when the fan still cools the heater after heat.
import { commandBodies, expect, expectAccessible, openFixture, statusRow, test } from './fixtures';

test('fan only is a mode: its tab starts it, and "Turn off" stops it with one command', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	const card = page.getByRole('region', { name: 'Mode' });
	await card.getByRole('tab', { name: 'Fan only' }).click();
	await expect(card).toContainText('Fan: Off');
	await card.getByRole('button', { name: 'Start fan only' }).click();
	await expect(card.getByText('Fan only started.')).toBeVisible();
	await expect(statusRow(page, 'Mode')).toHaveText('Fan only');
	await expect(statusRow(page, 'Action')).toHaveText('Fan only');
	await expect(card).toContainText('Fan: On, fan only');
	// The mode runs: no start button, the tab is marked active.
	await expect(card.getByRole('button', { name: 'Start fan only' })).toHaveCount(0);
	await expect(card.getByRole('tab', { name: 'Fan only (active)' })).toBeVisible();
	await expectAccessible(page);
	await card.getByRole('button', { name: 'Turn off' }).click();
	await expect(card.getByText('Turned off.', { exact: true })).toBeVisible();
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'fan_only' }, { name: 'off' }]);
});

test('fan only replaces a heat mode after a question, and the fan cools the heater', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	const card = page.getByRole('region', { name: 'Mode' });
	await card.getByRole('tab', { name: 'Fan only' }).click();
	await card.getByRole('button', { name: 'Start fan only' }).click();
	const dialog = page.getByRole('dialog', { name: 'Start fan only?' });
	await expect(dialog).toContainText('This ends Manual.');
	await dialog.getByRole('button', { name: 'Start fan only' }).click();
	await expect(statusRow(page, 'Mode')).toHaveText('Fan only');
	await expect(statusRow(page, 'Action')).toHaveText('Cooling down');
	await expect(card).toContainText('Fan: On, it cools the heater');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'fan_only' }]);
});

test('"Turn off" tells that the fan still cools the heater', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByText('Turned off. Fan: On, it cools the heater.')).toBeVisible();
	await expect(statusRow(page, 'Action')).toHaveText('Cooling down');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'off' }]);
});

test('"Turn off" tells that the fan still runs, and why', async ({ page, network }) => {
	// The fan band of a warm bed runs in each mode (pb_policy_tick): `off` does not stop it.
	await openFixture(page, network, 'auto_armed', {
		edit: (s) => {
			s.fan = { on: true, percent: 100, reason: 'auto_filter' };
		}
	});
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(
		page.getByText('Turned off. Fan: On, fan only for the bed target of the printer.')
	).toBeVisible();
});

test('the user text has one name for the fan', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await page.getByRole('tab', { name: 'Fan only' }).click();
	await expect(page.locator('main')).not.toContainText(/filter:|blower|filtration|Run the filter/i);
});
