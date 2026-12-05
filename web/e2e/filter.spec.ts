// The filter toggle (roadmap S9): a toggle button with aria-pressed sends `filter` on or off.
// The blower runs with no heat. "Turn off" does not change the filter.
import {
	commandBodies,
	expect,
	expectAccessible,
	failCommands,
	openFixture,
	test
} from './fixtures';

test('a second tap sends on: false', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	const filter = page.getByRole('button', { name: 'Run the filter' });
	await expect(filter).toHaveAttribute('aria-pressed', 'false');
	await expect(page.getByText('Filter: off')).toBeVisible();
	await filter.click();
	await expect(filter).toHaveAttribute('aria-pressed', 'true');
	await expect(page.getByText('Filter: on')).toBeVisible();
	await expectAccessible(page);
	await filter.click();
	await expect(filter).toHaveAttribute('aria-pressed', 'false');
	expect(bodies.map((b) => b.command)).toEqual([
		{ name: 'filter', on: true },
		{ name: 'filter', on: false }
	]);
});

test('"Turn off" does not change the filter', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	const filter = page.getByRole('button', { name: 'Run the filter' });
	await filter.click();
	await expect(filter).toHaveAttribute('aria-pressed', 'true');
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByText('Turned off.')).toBeVisible();
	await expect(filter).toHaveAttribute('aria-pressed', 'true');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'filter', on: true }, { name: 'off' }]);
});

test('409 busy tells that the filter runs only while the heater is idle', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	failCommands(network, 409, { error: 'busy' });
	await page.getByRole('button', { name: 'Run the filter' }).click();
	await expect(page.getByRole('region', { name: 'Filter' }).getByRole('alert')).toContainText(
		'The filter can run only while the heater is idle.'
	);
	await expectAccessible(page);
});
