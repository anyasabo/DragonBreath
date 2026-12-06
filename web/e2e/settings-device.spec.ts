// The group "Device" (roadmap F5): the LEDs, the temperature unit, the theme, the firmware and
// the device actions. Each device action asks first in a dialog.
import {
	commandBodies,
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	requestBodies,
	statusRow,
	test
} from './fixtures';

test('a factory reset sends nothing before the typed word is correct', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v3/device/factory-reset');
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Device' });
	await group.getByRole('button', { name: 'Factory reset' }).click();
	const dialog = page.getByRole('dialog', { name: 'Reset the heater to the factory settings?' });
	await expect(dialog).toContainText('erases the Wi-Fi settings, the token and all settings');
	await expectAccessible(page);
	const word = dialog.getByLabel('Type reset to confirm', { exact: true });
	await word.fill('rest');
	await dialog.getByRole('button', { name: 'Factory reset' }).click();
	await expect(dialog.getByText('Type the word reset.')).toBeVisible();
	await expect(word).toBeFocused();
	expect(bodies).toEqual([]);
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(bodies).toEqual([]);
	await group.getByRole('button', { name: 'Factory reset' }).click();
	await expect(word).toHaveValue('');
	await word.fill('reset');
	await dialog.getByRole('button', { name: 'Factory reset' }).click();
	await expect(
		group.getByText('The heater erases its settings and restarts in setup mode.')
	).toBeVisible();
	expect(bodies).toEqual([{ confirm: 'factory-reset' }]);
});

test('"Restart" asks first, and the heater refuses it while it heats', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const bodies = requestBodies(page, 'POST', '/api/v3/device/restart');
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Device' });
	await expect(group).toContainText(
		'The heater refuses a restart, a boot of the other slot and a factory reset while a mode is on or the heater heats. Turn off the heater first.'
	);
	await group.getByRole('button', { name: 'Restart' }).click();
	const dialog = page.getByRole('dialog', { name: 'Restart the heater?' });
	await dialog.getByRole('button', { name: 'Restart' }).click();
	await expect(group.getByRole('alert')).toHaveText(
		'The heater refused, because a mode is on or the heater heats. Turn off the heater, then try again.'
	);
	expect(bodies).toHaveLength(1);
});

test('the firmware, the device ID and the other slot', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Device' });
	await expect(group).toContainText('Firmware: v1.2.3 (release build)');
	await expect(group).toContainText('Device ID: dragonbreath-a060ac');
	await expect(group).toContainText('Other slot (ota_1): panda_breath 1.0.0');
	await expect(group.getByRole('button', { name: 'Boot the other slot' })).toBeVisible();
});

test('with °F, the target 60°C shows 140°F, and the command sends target_c 60', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', {
		settings: (s) => {
			s.ui.temperature_unit.value = 'f';
		}
	});
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	await page.getByLabel('Target', { exact: true }).fill('60');
	await page.getByLabel('Hours', { exact: true }).fill('3');
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	await expect(page.getByText('Manual heat started.')).toBeVisible();
	expect(bodies[0]?.command).toEqual({ name: 'heat', target_c: 60, hours: 3 });
	await expect(statusRow(page, 'Target')).toHaveText('140°F, set in Manual');
});

test('the unit and the LEDs go in one save, and the unit applies at once', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Device' });
	await expect(group.getByRole('checkbox', { name: 'LEDs of the heater' })).toBeChecked();
	await group.getByRole('checkbox', { name: 'LEDs of the heater' }).uncheck();
	await group.getByRole('radio', { name: 'Fahrenheit (°F)' }).check();
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ leds_enabled: false, ui: { temperature_unit: 'f' } }]);
	await page.getByRole('link', { name: 'Dashboard' }).click();
	await expect(page.getByText('75.7°F').first()).toBeVisible();
});

test('the theme is a setting of this browser and sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Device and firmware');
	const theme = page.getByRole('group', { name: 'Theme of this browser' });
	await expect(theme.getByRole('radio', { name: 'As the system' })).toBeChecked();
	await theme.getByRole('radio', { name: 'Dark' }).check();
	await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');
	await page.reload();
	await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');
	expect(bodies).toEqual([]);
});
