// The findings of the review after F5: the settings groups keep the edits of the other
// groups, ask before a sensor swap, follow a restart, and check the limits of the device.
import { expect, openFixture, openSection, openSettings, requestBodies, test } from './fixtures';

test('the swap checkbox asks first, and Cancel sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Sensors');
	const group = page.getByRole('region', { name: 'Sensors' });
	await group.getByRole('checkbox', { name: /^Swap the chamber sensor/ }).check();
	await group.getByRole('button', { name: 'Save' }).click();
	const dialog = page.getByRole('dialog', { name: 'Swap the sensors?' });
	await expect(dialog).toContainText('Danger');
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(bodies).toEqual([]);
	await group.getByRole('button', { name: 'Save' }).click();
	await dialog.getByRole('button', { name: 'Save the swap' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ swap_thermistors: true }]);
});

test('a save in one group keeps the edits of the other groups', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Heating');
	const safety = page.getByRole('region', { name: 'Safety' });
	await safety.getByLabel('Maximum target', { exact: true }).fill('65');
	await openSection(page, 'Device and firmware');
	const device = page.getByRole('region', { name: 'Device' });
	await device.getByRole('checkbox', { name: 'LEDs of the heater' }).uncheck();
	await device.getByRole('button', { name: 'Save' }).click();
	await expect(device.getByText('Saved.')).toBeVisible();
	await openSection(page, 'Heating');
	await expect(safety.getByLabel('Maximum target', { exact: true })).toHaveValue('65');
	await expect(safety.getByRole('button', { name: 'Save' })).toBeEnabled();
});

test('after a restart, the settings load again', async ({ page, network }) => {
	await openFixture(page, network, 'off', {
		settings: (s) => {
			s.swap_thermistors.value = true;
		}
	});
	await openSettings(page, 'Sensors');
	const sensors = page.getByRole('region', { name: 'Sensors' });
	await expect(sensors.getByText(/^Restart required\./)).toBeVisible();
	await openSection(page, 'Device and firmware');
	const device = page.getByRole('region', { name: 'Device' });
	await device.getByRole('button', { name: 'Restart' }).click();
	await page
		.getByRole('dialog', { name: 'Restart the heater?' })
		.getByRole('button', { name: 'Restart' })
		.click();
	await openSection(page, 'Sensors');
	await expect(sensors.getByText(/^Restart required\./)).toHaveCount(0, { timeout: 10_000 });
});

test('the follow range stops at the whole degrees of the maximum target', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const safety = page.getByRole('region', { name: 'Safety' });
	await safety.getByLabel('Maximum target', { exact: true }).fill('60.5');
	await safety.getByRole('button', { name: 'Save' }).click();
	await expect(safety.getByText('Saved.')).toBeVisible();
	const group = page.getByRole('region', { name: 'AUTO and power loss' });
	const max = group.getByLabel('Highest printer target', { exact: true });
	await expect(max).toHaveValue('60');
	await expect(max).toHaveAccessibleDescription(/^30°C to 60°C\./);
	await max.fill('61');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Enter a value from 30°C to 60°C.')).toBeVisible();
	expect(bodies).toEqual([{ max_target_c: 60.5 }]);
});

test('Cancel in the foldback dialog sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByRole('checkbox', { name: /^Use the value of the board/ }).uncheck();
	await group.getByLabel('Foldback cut', { exact: true }).fill('98');
	await group.getByRole('button', { name: 'Save' }).click();
	await page
		.getByRole('dialog', { name: 'Change the foldback cut?' })
		.getByRole('button', { name: 'Cancel' })
		.click();
	expect(bodies).toEqual([]);
});

test('a new zone needs a name that is not in the list', async ({ page, network }) => {
	await openFixture(page, network, 'off_klipper');
	const bodies = requestBodies(page, 'PUT', '/api/v3/zones');
	await openSettings(page, 'Heating');
	const zones = page.getByRole('region', { name: 'Filament zones' });
	await zones.getByLabel('Target of the new zone', { exact: true }).fill('50');
	await zones.getByRole('button', { name: 'Save' }).click();
	await expect(zones.getByText('Type a name for the new zone.')).toBeVisible();
	await expect(zones.getByLabel('Name of a new zone', { exact: true })).toBeFocused();
	await zones.getByLabel('Name of a new zone', { exact: true }).fill('abs');
	await zones.getByRole('button', { name: 'Save' }).click();
	await expect(zones.getByText('A zone with this name is already in the list.')).toBeVisible();
	expect(bodies).toEqual([]);
});

test('"Boot the other slot" names the other firmware and asks first', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v3/device/boot-inactive');
	await openSettings(page, 'Device and firmware');
	const device = page.getByRole('region', { name: 'Device' });
	await device.getByRole('button', { name: 'Boot the other slot' }).click();
	const dialog = page.getByRole('dialog', { name: 'Boot the other slot?' });
	await expect(dialog).toContainText('panda_breath 1.0.0');
	await expect(dialog).toContainText('not DragonBreath');
	await dialog.getByRole('button', { name: 'Boot the other slot' }).click();
	await expect(
		device.getByText('The heater restarts with the firmware of the other slot.')
	).toBeVisible();
	expect(bodies).toHaveLength(1);
});
