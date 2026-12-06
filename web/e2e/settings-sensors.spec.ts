// The group "Sensors" (roadmap F4): the calibration offsets, the thermistor swap and the
// first-heat check.
import {
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	requestBodies,
	test
} from './fixtures';

test('"Apply the swap" without a stored wrong_roles result shows the text of the 409', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v3/first-heat');
	await openSettings(page, 'Sensors');
	const group = page.getByRole('region', { name: 'Sensors' });
	await group.getByRole('button', { name: 'Apply the swap' }).click();
	const dialog = page.getByRole('dialog', { name: 'Apply the swap?' });
	await expect(dialog).toContainText('after the next restart');
	await dialog.getByRole('button', { name: 'Apply the swap' }).click();
	await expect(group.getByRole('alert')).toHaveText(
		'The heater has no stored result "wrong roles" of the first-heat check, so it did not apply the swap. Check the plugs of the sensors.'
	);
	expect(bodies).toEqual([{ action: 'apply_swap' }]);
});

test('the offsets show the reading of the sensor, and Save sends them', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Sensors');
	const group = page.getByRole('region', { name: 'Sensors' });
	const chamber = group.getByLabel('Chamber sensor offset', { exact: true });
	await expect(chamber).toHaveValue('0');
	await expect(chamber).toHaveAccessibleDescription(
		/^-5°C to 5°C\. The chamber reads 24\.3°C now, with the offset\./
	);
	await expect(group.getByLabel('Heater sensor offset', { exact: true })).toHaveValue('-1.5');
	await expectAccessible(page);
	await chamber.fill('1.5');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ chamber_offset_c: 1.5 }]);
});

test('a swap that is saved but not active shows "Restart required"', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Sensors');
	const group = page.getByRole('region', { name: 'Sensors' });
	await expect(group.getByText('Restart required')).toHaveCount(0);
	await group
		.getByRole('checkbox', { name: /^Swap the chamber sensor and the heater sensor/ })
		.check();
	await group.getByRole('button', { name: 'Save' }).click();
	await page
		.getByRole('dialog', { name: 'Swap the sensors?' })
		.getByRole('button', { name: 'Save the swap' })
		.click();
	await expect(group.getByText('Saved.')).toBeVisible();
	await expect(group.getByText(/^Restart required\./)).toBeVisible();
});

test('a stored wrong_roles result shows the advice, and "Run the check again" asks first', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'first_heat_wrong_roles');
	const bodies = requestBodies(page, 'POST', '/api/v3/first-heat');
	await openSettings(page, 'Sensors');
	const group = page.getByRole('region', { name: 'Sensors' });
	await expect(group).toContainText('Stored result: the sensors can be in the wrong plugs.');
	await expect(group).toContainText('Check the plugs first.');
	await expectAccessible(page);
	await group.getByRole('button', { name: 'Run the check again' }).click();
	const dialog = page.getByRole('dialog', { name: 'Run the check again?' });
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(bodies).toEqual([]);
	await group.getByRole('button', { name: 'Run the check again' }).click();
	await dialog.getByRole('button', { name: 'Run the check again' }).click();
	await expect(group.getByText('Done. The next heat runs the check again.')).toBeVisible();
	expect(bodies).toEqual([{ action: 'rerun' }]);
});
