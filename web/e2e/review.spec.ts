// The findings of the review after S5: a command with no answer, a result that is no longer
// true, the dialog of a restart, stale data and the focus after a sign-in.
import { http } from 'msw';
import {
	commandBodies,
	expect,
	expectAccessible,
	openFixture,
	statusRow,
	stopDevice,
	test
} from './fixtures';

test('a command with no answer shows a network error, and "Turn off" stays usable', async ({
	page,
	network
}) => {
	await page.clock.install();
	await openFixture(page, network, 'manual');
	const base = test.info().project.use.baseURL ?? '';
	network.use(
		http.post(`${base}/api/v3/command`, () => new Promise<never>(() => undefined), { once: true })
	);
	const status = page.getByRole('region', { name: 'Mode' });
	const off = page.getByRole('button', { name: 'Turn off' });
	await off.click();
	await expect(status.getByText('Sending…')).toBeVisible();
	await expect(off).toBeEnabled();
	await page.clock.runFor(15_000);
	await expect(status.getByRole('alert')).toContainText('did not answer');
});

test('a result goes away when the state changes after it', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByText('Turned off.')).toBeVisible();
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	await expect(page.getByText('Turned off.')).toHaveCount(0);
});

test('a start in the active mode asks first, and Enter does not confirm', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	await expect(page.getByRole('tab', { name: 'Manual (active)' })).toHaveAttribute(
		'aria-selected',
		'true'
	);
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	const dialog = page.getByRole('dialog', { name: 'Start Manual heat?' });
	await expect(dialog).toHaveAccessibleDescription(/This replaces the Manual run/);
	await expect(dialog.getByRole('button', { name: 'Cancel' })).toBeFocused();
	await page.keyboard.press('Enter');
	await expect(dialog).toBeHidden();
	expect(bodies).toEqual([]);
	await expectAccessible(page);
});

test('stale data disables the start buttons, and "Turn off" still sends', async ({
	page,
	network
}) => {
	await page.clock.install();
	await openFixture(page, network, 'manual');
	await expect(statusRow(page, 'Mode')).toHaveText('Manual');
	const bodies = commandBodies(page);
	stopDevice(network);
	await page.clock.runFor(10_000);
	await expect(page.getByText('Last known values')).toBeVisible();
	await expect(page.getByRole('status').filter({ hasText: /^Offline$/ })).toHaveCount(1);
	await expect(page.getByRole('button', { name: 'Start Manual heat' })).toBeDisabled();
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByText('Turned off.')).toBeVisible();
	expect(bodies[0]?.command).toEqual({ name: 'off' });
});

test('after a command sign-in, the focus goes back to the control', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	await page.getByRole('tab', { name: 'Fan only' }).click();
	const start = page.getByRole('button', { name: 'Start fan only' });
	await start.click();
	await page.getByRole('button', { name: 'Cancel' }).click();
	await expect(start).toBeFocused();
	await start.click();
	await page.getByLabel('Control token').fill('secret');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByText('Fan only started.')).toBeVisible();
	// The start replaced the button (the mode is Fan only): the focus goes to the result.
	await expect(page.getByRole('status').filter({ hasText: 'Fan only started.' })).toBeFocused();
});

test('the read sign-in does not take the focus, and after it the focus goes to the page', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual', { token: 'secret', readAuth: true });
	const open = page.getByRole('main').getByRole('button', { name: 'Sign in' });
	await expect(open).toBeVisible();
	await expect(open).not.toBeFocused();
	await open.click();
	await page.getByLabel('Control token').fill('secret');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(statusRow(page, 'Mode')).toHaveText('Manual');
	await expect(page.getByRole('heading', { name: 'Dashboard' })).toBeFocused();
});
