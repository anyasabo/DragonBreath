// Phase A1: each command works with the keyboard only. The tests move the focus with Tab,
// Shift+Tab and the arrow keys, and act with Enter and Space: no click.
import type { Locator, Page } from '@playwright/test';
import { commandBodies, expect, openFixture, requestBodies, statusRow, test } from './fixtures';

/** Press Tab until `target` has the focus. Fail after `max` presses. */
async function tabTo(page: Page, target: Locator, max = 80): Promise<void> {
	for (let i = 0; i < max; i++) {
		if (await target.evaluate((el) => el === document.activeElement)) return;
		await page.keyboard.press('Tab');
	}
	await expect(target).toBeFocused();
}

/** Replace the value of the focused field with `text`. */
async function typeOver(page: Page, text: string): Promise<void> {
	await page.keyboard.press('ControlOrMeta+a');
	await page.keyboard.type(text);
}

test('keyboard: select AUTO with the arrow keys, then "Arm AUTO"', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('tab', { name: 'AUTO', exact: true }));
	await page.keyboard.press('ArrowLeft');
	await expect(page.getByRole('tab', { name: 'Fan only', exact: true })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await page.keyboard.press('ArrowRight');
	await expect(page.getByRole('tab', { name: 'AUTO', exact: true })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	expect(bodies).toEqual([]);
	await tabTo(page, page.getByRole('button', { name: 'Arm AUTO' }));
	await page.keyboard.press('Enter');
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'auto' }]);
});

test('keyboard: "Start Manual heat" with a typed target', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('tab', { name: 'AUTO', exact: true }));
	await page.keyboard.press('ArrowRight');
	await expect(page.getByRole('tab', { name: 'Manual', exact: true })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await tabTo(page, page.getByLabel('Target', { exact: true }));
	await typeOver(page, '55');
	await tabTo(page, page.getByRole('button', { name: 'Start Manual heat' }));
	await page.keyboard.press('Enter');
	await expect(page.getByText('Manual heat started.')).toBeVisible();
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'heat', target_c: 55, hours: 2 }]);
});

test('keyboard: "Start drying" over a Manual run asks first, and Escape sends nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('tab', { name: /^Manual/ }));
	await page.keyboard.press('ArrowRight');
	await expect(page.getByRole('tab', { name: 'Dry', exact: true })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await tabTo(page, page.getByRole('button', { name: /^PETG/ }));
	await page.keyboard.press('Enter');
	const start = page.getByRole('button', { name: 'Start drying' });
	await tabTo(page, start);
	await page.keyboard.press('Enter');
	const dialog = page.getByRole('dialog', { name: 'Start drying?' });
	await expect(dialog.getByRole('button', { name: 'Cancel' })).toBeFocused();
	await page.keyboard.press('Escape');
	await expect(dialog).toBeHidden();
	await expect(start).toBeFocused();
	expect(bodies).toEqual([]);
	await page.keyboard.press('Enter');
	await expect(dialog.getByRole('button', { name: 'Cancel' })).toBeFocused();
	await page.keyboard.press('Shift+Tab');
	await expect(dialog.getByRole('button', { name: 'Start drying' })).toBeFocused();
	await page.keyboard.press('Enter');
	await expect(page.getByText('Drying started.')).toBeVisible();
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'dry', target_c: 65, hours: 4 }]);
});

test('keyboard: "Turn off"', async ({ page, network }) => {
	await openFixture(page, network, 'auto_armed');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('button', { name: 'Turn off' }));
	await page.keyboard.press('Enter');
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'off' }]);
});

test('keyboard: select Fan only with End, then "Start fan only" with Space', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('tab', { name: 'AUTO', exact: true }));
	await page.keyboard.press('End');
	await expect(page.getByRole('tab', { name: 'Fan only', exact: true })).toBeFocused();
	await tabTo(page, page.getByRole('button', { name: 'Start fan only' }));
	await page.keyboard.press('Space');
	await expect(page.getByText('Fan only started.')).toBeVisible();
	await expect(statusRow(page, 'Mode')).toHaveText('Fan only');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'fan_only' }]);
});

test('keyboard: "Clear fault"', async ({ page, network }) => {
	await openFixture(page, network, 'fault');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('button', { name: 'Clear fault' }));
	await page.keyboard.press('Enter');
	await expect(page.getByText('Fault cleared.')).toBeVisible();
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'clear_fault' }]);
});

test('keyboard: "Set up AUTO" of the print banner selects AUTO and sends nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off_printing');
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('button', { name: 'Set up AUTO' }));
	await page.keyboard.press('Enter');
	const auto = page.getByRole('tab', { name: 'AUTO', exact: true });
	await expect(auto).toHaveAttribute('aria-selected', 'true');
	await expect(auto).toBeFocused();
	expect(bodies).toEqual([]);
});

test('keyboard: the sign-in of a command, then the command goes once', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'auto_armed', { token: 'secret' });
	const bodies = commandBodies(page);
	await tabTo(page, page.getByRole('button', { name: 'Turn off' }));
	await page.keyboard.press('Enter');
	const field = page.getByLabel('Control token', { exact: true });
	await tabTo(page, field);
	await page.keyboard.type('secret');
	await page.keyboard.press('Enter');
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'off' }, { name: 'off' }]);
});

test('keyboard: the read sign-in', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'secret', readAuth: true });
	await tabTo(page, page.getByRole('main').getByRole('button', { name: 'Sign in' }));
	await page.keyboard.press('Enter');
	await expect(page.getByLabel('Control token', { exact: true })).toBeFocused();
	await page.keyboard.type('secret');
	await page.keyboard.press('Enter');
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
});

test('keyboard: open a section of Settings, change a value and save', async ({ page }) => {
	const patches = requestBodies(page, 'PATCH', '/api/v3/settings');
	await page.goto('/');
	await tabTo(page, page.getByRole('link', { name: 'Settings', exact: true }));
	await page.keyboard.press('Enter');
	await tabTo(page, page.getByRole('link', { name: /^Heating/ }));
	await page.keyboard.press('Enter');
	await expect(page.getByRole('heading', { level: 2, name: 'Heating' })).toBeFocused();
	await expect(page.getByLabel('Maximum target', { exact: true })).toBeVisible();
	await page.keyboard.press('Tab');
	await expect(page.getByLabel('Maximum target', { exact: true })).toBeFocused();
	await typeOver(page, '60');
	const safety = page.getByRole('region', { name: 'Safety' });
	await tabTo(page, safety.getByRole('button', { name: 'Save' }));
	await page.keyboard.press('Enter');
	await expect(safety.getByText('Saved.')).toBeVisible();
	expect(patches).toEqual([{ max_target_c: 60 }]);
});

test('keyboard: a device action asks first in a dialog', async ({ page }) => {
	const posts = requestBodies(page, 'POST', '/api/v3/device/restart');
	await page.goto('/#/settings/device');
	const restart = page.getByRole('region', { name: 'Device' }).getByRole('button', {
		name: 'Restart'
	});
	await tabTo(page, restart);
	await page.keyboard.press('Enter');
	const dialog = page.getByRole('dialog', { name: 'Restart the heater?' });
	await expect(dialog.getByRole('button', { name: 'Cancel' })).toBeFocused();
	await page.keyboard.press('Shift+Tab');
	await page.keyboard.press('Enter');
	await expect(dialog).toBeHidden();
	await expect.poll(() => posts.length).toBe(1);
});
