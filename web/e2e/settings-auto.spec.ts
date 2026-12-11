// The group "AUTO and power loss" (roadmap F3): the follow range, fan only for a warm bed and the
// boot mode. The filament zones are a second form (PUT /api/v3/zones). They apply only to a
// printer that sends no chamber target.
import {
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	requestBodies,
	test
} from './fixtures';

test('the boot mode "off" shows "Stay off" as selected, and Save sends boot_mode', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'AUTO and power loss' });
	const boot = group.getByRole('group', { name: 'After a restart' });
	await expect(boot.getByRole('radio', { name: 'Stay off' })).toBeChecked();
	await expect(boot).toContainText(
		'Manual and Dry never start again after a restart. A latched fault keeps the heater off.'
	);
	// The three options are parallel: each tells what the heater does after a restart.
	await expect(boot.getByRole('radio')).toHaveCount(3);
	for (const name of ['Stay off', 'Arm AUTO', 'Arm AUTO if it was armed before the restart']) {
		await expect(boot.getByRole('radio', { name, exact: true })).toBeVisible();
	}
	await expectAccessible(page);
	await boot
		.getByRole('radio', { name: 'Arm AUTO if it was armed before the restart', exact: true })
		.check();
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ boot_mode: 'last' }]);
});

test('the follow range and fan only for a warm bed', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'AUTO and power loss' });
	await expect(group.getByLabel('Lowest printer target', { exact: true })).toHaveValue('40');
	await expect(group.getByLabel('Highest printer target', { exact: true })).toHaveValue('70');
	await expect(group.getByRole('radio', { name: 'Heat to the highest target' })).toBeChecked();
	await expect(group.getByLabel('Bed target for fan only', { exact: true })).toBeDisabled();
	await group.getByLabel('Lowest printer target', { exact: true }).fill('45');
	await group.getByLabel('Highest printer target', { exact: true }).fill('60');
	await group.getByRole('radio', { name: 'Do not heat' }).check();
	await group.getByRole('checkbox', { name: /^Run fan only when the bed target/ }).check();
	await group.getByLabel('Bed target for fan only', { exact: true }).fill('35');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([
		{
			follow_min_c: 45,
			follow_max_c: 60,
			follow_above: 'ignore',
			filter_auto: true,
			filter_temp_c: 35
		}
	]);
});

test('a lowest target above the highest shows its error and sends nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'AUTO and power loss' });
	await group.getByLabel('Lowest printer target', { exact: true }).fill('65');
	await group.getByLabel('Highest printer target', { exact: true }).fill('50');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(
		group.getByText('The lowest printer target must not be above the highest printer target.')
	).toBeVisible();
	expect(bodies).toEqual([]);
});

test('a printer with no chamber target: the zones, each with a label', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off_klipper');
	const bodies = requestBodies(page, 'PUT', '/api/v3/zones');
	await openSettings(page, 'Heating');
	const zones = page.getByRole('region', { name: 'Filament zones' });
	await expect(zones.getByLabel('ABS', { exact: true })).toHaveValue('50');
	await expect(zones.getByLabel('PCTG', { exact: true })).toHaveValue('40');
	await expectAccessible(page);
	await zones.getByLabel('ABS', { exact: true }).fill('55');
	await zones.getByRole('checkbox', { name: 'Remove PCTG' }).check();
	await zones.getByLabel('Name of a new zone', { exact: true }).fill('ASA');
	await zones.getByLabel('Target of the new zone', { exact: true }).fill('60');
	await zones.getByRole('button', { name: 'Save' }).click();
	await expect(zones.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([
		{
			zones: [
				{ name: 'ABS', target_c: 55 },
				{ name: 'ASA', target_c: 60 }
			],
			remove: ['PCTG']
		}
	]);
	await expect(zones.getByLabel('ASA', { exact: true })).toHaveValue('60');
	await expect(zones.getByLabel('PCTG', { exact: true })).toHaveCount(0);
});

test('a printer with a chamber target: no zones', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Heating');
	await expect(page.getByRole('region', { name: 'AUTO and power loss' })).toBeVisible();
	await expect(page.getByRole('region', { name: 'Filament zones' })).toHaveCount(0);
	await expect(
		page.getByText('The printer sends a chamber target, so AUTO does not use the filament zones.')
	).toBeVisible();
});
