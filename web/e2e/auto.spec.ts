// AUTO (roadmap S7): the text depends on the chamber target of the printer. A printer with no
// chamber target gets the bed preheat. "Arm AUTO" sends `auto`. The Klipper helper blocks it.
import { commandBodies, expect, expectAccessible, openFixture, test } from './fixtures';

test('a printer with a chamber target: "Arm AUTO" and no bed preheat', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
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
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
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
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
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
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeDisabled();
	await expect(
		page.getByText('The Klipper helper controls the heat, so AUTO cannot heat.')
	).toBeVisible();
	await expectAccessible(page);
});

test('AUTO armed: the follow status, and no second "Arm AUTO"', async ({ page, network }) => {
	await openFixture(page, network, 'auto_armed');
	await expect(page.getByRole('radio', { name: 'AUTO (active)' })).toBeChecked();
	await expect(page.getByText('AUTO is armed.')).toBeVisible();
	await expect(page.getByText('The printer sends no chamber target now.')).toBeVisible();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toHaveCount(0);
});
