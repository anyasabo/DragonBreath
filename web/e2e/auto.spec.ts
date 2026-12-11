// AUTO (roadmap S7): the text depends on the chamber target of the printer. A printer with no
// chamber target gets the bed preheat. "Arm AUTO" sends `auto`. The Klipper helper blocks it.
import { commandBodies, expect, expectAccessible, openFixture, test } from './fixtures';

test('a printer with a chamber target: "Arm AUTO" and no bed preheat', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await expect(
		page.getByText('AUTO heats to the chamber target of the printer during a print.')
	).toBeVisible();
	await expect(page.getByText(/bed preheat/i)).toHaveCount(0);
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	expect(bodies[0]?.command).toEqual({ name: 'auto' });
	await expectAccessible(page);
});

test('a printer with no chamber target: the bed preheat goes with "Arm AUTO"', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off_klipper');
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await expect(page.getByText('the target of the filament zone')).toBeVisible();
	const use = page.getByRole('checkbox', { name: 'Use the bed preheat' });
	await expect(use).toBeChecked();
	const target = page.getByLabel('Bed preheat target', { exact: true });
	await expect(target).toHaveValue('60');
	await expectAccessible(page);
	await target.fill('55');
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	expect(bodies[0]?.command).toEqual({
		name: 'auto',
		bed_preheat: { enabled: true, target_c: 55 }
	});
});

test('the bed preheat off still sends its target', async ({ page, network }) => {
	await openFixture(page, network, 'off_klipper');
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await page.getByRole('checkbox', { name: 'Use the bed preheat' }).uncheck();
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	expect(bodies[0]?.command).toEqual({
		name: 'auto',
		bed_preheat: { enabled: false, target_c: 60 }
	});
});

test('the Klipper helper disables "Arm AUTO" and tells why', async ({ page, network }) => {
	await openFixture(page, network, 'off_klipper_helper');
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeDisabled();
	await expect(
		page.getByText('The Klipper helper controls the heat, so AUTO cannot heat.')
	).toBeVisible();
	await expectAccessible(page);
});

test('AUTO armed: the follow status, and no second "Arm AUTO"', async ({ page, network }) => {
	await openFixture(page, network, 'auto_armed');
	await expect(page.getByRole('tab', { name: 'AUTO (active)' })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await expect(page.getByText('AUTO is armed.')).toBeVisible();
	await expect(page.getByText('The printer sends no chamber target now.')).toBeVisible();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toHaveCount(0);
});

test('a bed preheat that is off: its target field does not block "Arm AUTO"', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off_klipper');
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	const target = page.getByLabel('Bed preheat target', { exact: true });
	await target.fill('');
	await page.getByRole('checkbox', { name: 'Use the bed preheat' }).uncheck();
	await expect(target).toBeDisabled();
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	await expect(page.getByText(/^Enter a/)).toHaveCount(0);
	// The device keeps its remembered target.
	expect(bodies[0]?.command).toEqual({
		name: 'auto',
		bed_preheat: { enabled: false, target_c: 60 }
	});
});

test('a printer that is not connected: the AUTO text does not guess its chamber target', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', {
		edit: (s) => {
			s.printer = {
				...s.printer,
				state: 'offline',
				source_connected: false,
				chamber_target_available: false,
				chamber_target_c: null,
				bed_target_c: null,
				material: null
			};
		}
	});
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await expect(
		page.getByText(
			'The printer is not connected. When it prints, AUTO heats to the chamber target of the printer. If the printer sends no chamber target, AUTO uses the target of the filament zone.'
		)
	).toBeVisible();
	await expect(page.getByText('The printer sends no chamber target.')).toHaveCount(0);
	await expect(page.getByRole('checkbox', { name: 'Use the bed preheat' })).toBeVisible();
	await expectAccessible(page);
});

test('no printer source: the AUTO text tells to set one up', async ({ page, network }) => {
	await openFixture(page, network, 'off', {
		edit: (s) => {
			s.printer = {
				...s.printer,
				state: 'not_configured',
				source: 'none',
				source_connected: false,
				chamber_target_available: false,
				chamber_target_c: null,
				bed_target_c: null,
				material: null
			};
		}
	});
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await expect(
		page.getByText(
			'No printer is set up, so AUTO cannot heat. Set the printer source in Settings, Network, "Printer and services".'
		)
	).toBeVisible();
});
