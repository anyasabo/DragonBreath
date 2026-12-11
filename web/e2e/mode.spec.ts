// The mode card (S5, review 1.1). The device mode is the strong state at the top of the card,
// with "Turn off" next to it. The tabs AUTO, Manual and Dry only show the panel of a mode and
// send nothing. The start button of a panel starts the mode. A start that replaces a different
// active mode asks first, in a <dialog>.
import { commandBodies, expect, expectAccessible, openFixture, statusRow, test } from './fixtures';

test('the active mode is the strong state, with "Turn off" next to it', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const card = page.getByRole('region', { name: 'Mode' });
	const active = card.getByRole('group', { name: 'Active mode' });
	await expect(active).toContainText('Manual');
	await expect(active.getByRole('button', { name: 'Turn off' })).toBeVisible();
	// The tabs select a panel. They are not a mode selector: no radio, no tab "Off".
	await expect(card.getByRole('radio')).toHaveCount(0);
	const tabs = card.getByRole('tablist', { name: 'Start a mode' });
	await expect(tabs.getByRole('tab')).toHaveText(['AUTO', 'Manual (active)', 'Dry', 'Fan only']);
	await expect(tabs.getByRole('tab', { name: 'Manual (active)' })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await expect(card.getByRole('tabpanel', { name: 'Manual (active)' })).toBeVisible();
	await expectAccessible(page);
});

test('with the mode Off, the card tells Off, and the AUTO tab shows', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const card = page.getByRole('region', { name: 'Mode' });
	await expect(card.getByRole('group', { name: 'Active mode' })).toContainText('Off');
	// Nothing to stop: no "Turn off".
	await expect(page.getByRole('button', { name: 'Turn off' })).toHaveCount(0);
	await expect(card.getByRole('tab', { name: 'AUTO', exact: true })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeVisible();
});

test('selecting a tab sends no request', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	const card = page.getByRole('region', { name: 'Mode' });
	await card.getByRole('tab', { name: 'Manual', exact: true }).click();
	await expect(page.getByRole('button', { name: 'Start Manual heat' })).toBeVisible();
	await card.getByRole('tab', { name: 'Dry', exact: true }).click();
	await expect(page.getByRole('button', { name: 'Start drying' })).toBeVisible();
	// The arrow keys move between the tabs: also no request.
	await page.keyboard.press('ArrowLeft');
	await expect(card.getByRole('tab', { name: 'Manual', exact: true })).toBeFocused();
	await expect(card.getByRole('tab', { name: 'Manual', exact: true })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await page.keyboard.press('End');
	await expect(card.getByRole('tab', { name: 'Fan only', exact: true })).toBeFocused();
	await page.keyboard.press('Home');
	await expect(card.getByRole('tab', { name: 'AUTO', exact: true })).toBeFocused();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeVisible();
	// The active mode stays Off.
	await expect(card.getByRole('group', { name: 'Active mode' })).toContainText('Off');
	expect(bodies).toEqual([]);
	await expectAccessible(page);
});

test('"Turn off" stops the mode, and the focus goes to its result', async ({ page, network }) => {
	await openFixture(page, network, 'dry');
	const bodies = commandBodies(page);
	const card = page.getByRole('region', { name: 'Mode' });
	await card.getByRole('button', { name: 'Turn off' }).click();
	await expect(card.getByText('Turned off.')).toBeVisible();
	await expect(card.getByRole('group', { name: 'Active mode' })).toContainText('Off');
	// The button goes away with the mode. The focus does not go to <body>.
	await expect(card.getByRole('button', { name: 'Turn off' })).toHaveCount(0);
	expect(await page.evaluate(() => document.activeElement === document.body)).toBe(false);
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'off' }]);
});

test('a start that replaces Manual asks first: Escape and Cancel send nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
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
	await expect(page.getByRole('group', { name: 'Active mode' })).toContainText('AUTO');
	expect(bodies).toHaveLength(1);
	expect(bodies[0]).toMatchObject({ command: { name: 'auto' }, expected_revision: 7 });
});

test('a start from Off does not ask', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	await expect(page.getByRole('dialog')).toHaveCount(0);
	expect(bodies).toHaveLength(1);
});
