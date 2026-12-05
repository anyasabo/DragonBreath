// The mode control of roadmap S5: a radio only shows the panel of a mode and sends nothing.
// A start that replaces a different active mode asks first, in a <dialog>.
import { commandBodies, expect, expectAccessible, openFixture, statusRow, test } from './fixtures';

test('selecting Manual sends no request', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	const mode = page.getByRole('group', { name: 'Show the settings of a mode' });
	await expect(mode.getByRole('radio', { name: /^Off/ })).toBeChecked();
	await mode.getByRole('radio', { name: /^Manual/ }).check();
	await expect(page.getByRole('button', { name: 'Start Manual heat' })).toBeVisible();
	await mode.getByRole('radio', { name: /^Off/ }).check();
	await mode.getByRole('radio', { name: /^Dry/ }).check();
	await mode.getByRole('radio', { name: /^AUTO/ }).check();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeVisible();
	// The arrow keys move the selection: also no request.
	await page.keyboard.press('ArrowLeft');
	await expect(mode.getByRole('radio', { name: /^Off/ })).toBeChecked();
	expect(bodies).toEqual([]);
	await expectAccessible(page);
});

test('the radio of the active mode is selected and marked', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	const manual = page.getByRole('radio', { name: 'Manual (active)' });
	await expect(manual).toBeChecked();
	await expect(page.getByRole('radio', { name: 'AUTO', exact: true })).not.toBeChecked();
	await expect(page.getByRole('button', { name: 'Turn off' })).toBeVisible();
});

test('a start that replaces Manual asks first: Escape and Cancel send nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
	const arm = page.getByRole('button', { name: 'Arm AUTO' });

	await arm.click();
	const dialog = page.getByRole('dialog', { name: 'Arm AUTO?' });
	await expect(dialog).toBeVisible();
	await expect(dialog).toContainText('This ends Manual.');
	await expectAccessible(page);
	await page.keyboard.press('Escape');
	await expect(dialog).toBeHidden();
	await expect(arm).toBeFocused();

	await arm.click();
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	await expect(dialog).toBeHidden();
	expect(bodies).toEqual([]);

	await arm.click();
	await dialog.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	await expect(statusRow(page, 'Mode')).toHaveText('AUTO');
	expect(bodies).toHaveLength(1);
	expect(bodies[0]).toMatchObject({ command: { name: 'auto' }, expected_revision: 7 });
});

test('a start from Off does not ask', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	await expect(page.getByRole('dialog')).toHaveCount(0);
	expect(bodies).toHaveLength(1);
});

test('the Off panel tells how to stop the active mode', async ({ page, network }) => {
	await openFixture(page, network, 'dry');
	await page.getByRole('radio', { name: 'Off', exact: true }).check();
	await expect(page.getByText('To stop Dry, select Turn off.')).toBeVisible();
});
