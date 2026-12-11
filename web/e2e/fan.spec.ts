// Fan only (roadmap S9, review 1.2, 1.3 and 3.7): the fan runs with no heat. The button tells
// its action ("Start fan only", "Stop fan only"). The card tells the true state of the fan and
// why it runs. "Turn off" also stops fan only, and its result tells if the fan still runs.
import {
	commandBodies,
	expect,
	expectAccessible,
	failCommands,
	openFixture,
	test
} from './fixtures';

test('the button tells its action, and the card tells the state of the fan', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	const card = page.getByRole('region', { name: 'Fan only' });
	await expect(card).toContainText('Fan: Off');
	await card.getByRole('button', { name: 'Start fan only' }).click();
	await expect(card.getByText('Fan only started.')).toBeVisible();
	await expect(card).toContainText('Fan: On, fan only');
	const stop = card.getByRole('button', { name: 'Stop fan only' });
	await expect(stop).not.toHaveAttribute('aria-pressed');
	await expectAccessible(page);
	await stop.click();
	await expect(card.getByText('Fan only stopped.')).toBeVisible();
	await expect(card).toContainText('Fan: Off');
	expect(bodies.map((b) => b.command)).toEqual([
		{ name: 'filter', on: true },
		{ name: 'filter', on: false }
	]);
});

test('the card tells why the fan runs', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	await expect(page.getByRole('region', { name: 'Fan only' })).toContainText(
		'Fan: On, with the heat'
	);
});

test('"Turn off" also stops fan only', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('button', { name: 'Start fan only' }).click();
	await expect(page.getByRole('button', { name: 'Stop fan only' })).toBeVisible();
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByText('Turned off.', { exact: true })).toBeVisible();
	await expect(page.getByRole('region', { name: 'Fan only' })).toContainText('Fan: Off');
	await expect(page.getByRole('button', { name: 'Start fan only' })).toBeVisible();
	expect(bodies.map((b) => b.command)).toEqual([
		{ name: 'filter', on: true },
		{ name: 'off' },
		{ name: 'filter', on: false }
	]);
});

test('"Turn off" tells that the fan still runs, and why', async ({ page, network }) => {
	// The fan band of a warm bed runs in each mode (pb_policy_tick): `off` does not stop it.
	await openFixture(page, network, 'manual', {
		edit: (s) => {
			s.fan = { on: true, percent: 100, filter: false, reason: 'auto_filter' };
		}
	});
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(
		page.getByText('Turned off. Fan: On, fan only for the bed target of the printer.')
	).toBeVisible();
});

test('409 busy tells that fan only starts only while the heater is idle', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'auto_armed');
	failCommands(network, 409, { error: 'busy' });
	await page.getByRole('button', { name: 'Start fan only' }).click();
	await expect(page.getByRole('region', { name: 'Fan only' }).getByRole('alert')).toContainText(
		'Fan only can start only while the heater is idle.'
	);
	await expectAccessible(page);
});

test('the user text has one name for the fan', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await expect(page.locator('main')).not.toContainText(/filter:|blower|filtration|Run the filter/i);
});
