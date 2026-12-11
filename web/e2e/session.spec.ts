// The sign-in state of the page (review 4.2, 1.4 and 1.9): the header tells it from the start,
// the page has one sign-in dialog, the waiting command sends after the sign-in, and the
// Security group agrees with the header. A restart of the heater ends the session.
import { http, HttpResponse } from 'msw';
import {
	commandBodies,
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	test
} from './fixtures';

test('the header tells that this browser is not signed in, before an action', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual', { token: 'secret' });
	const header = page.getByRole('banner');
	await expect(header).toContainText('Not signed in');
	await header.getByRole('button', { name: 'Sign in' }).click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await expect(dialog.getByLabel('Control token')).toBeFocused();
	await expectAccessible(page);
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(dialog).toBeHidden();
	await expect(header).toContainText('Signed in');
	await expect(header.getByRole('button', { name: 'Sign in' })).toHaveCount(0);
});

test('with no control token, the header shows no sign-in', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	await expect(page.getByRole('region', { name: 'Status' })).toBeVisible();
	await expect(page.getByRole('banner')).not.toContainText(/signed in/i);
	await expect(page.getByRole('button', { name: 'Sign in' })).toHaveCount(0);
});

test('a command opens the one sign-in dialog, then it sends once more', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual', { token: 'secret' });
	const bodies = commandBodies(page);
	const off = page.getByRole('button', { name: 'Turn off' });
	await off.click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await expect(dialog).toBeVisible();
	await expect(
		page.getByText('The heater needs the control token. Sign in to send this.')
	).toBeVisible();
	// One form for the page, not one for each control.
	await expect(page.getByLabel('Control token')).toHaveCount(1);
	await dialog.getByLabel('Control token').fill('wrong');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(dialog.getByRole('alert')).toHaveText(
		'The token is wrong. Check it, then try again.'
	);
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByText('Turned off.')).toBeVisible();
	await expect(page.getByRole('banner')).toContainText('Signed in');
	expect(bodies.map((b) => b.command)).toEqual([{ name: 'off' }, { name: 'off' }]);
	expect(bodies[1]?.request_id).toBe(bodies[0]?.request_id);
});

test('Cancel stops the waiting command and tells it', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'Fan only' }).click();
	const start = page.getByRole('button', { name: 'Start fan only' });
	await start.click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	await expect(dialog).toBeHidden();
	await expect(start).toBeFocused();
	await expect(page.getByRole('region', { name: 'Mode' }).getByRole('alert')).toHaveText(
		'Not sent: the heater needs the control token. Select Sign in at the top of the page, then try again.'
	);
	// A sign-in later does not send it.
	await page.getByRole('banner').getByRole('button', { name: 'Sign in' }).click();
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByRole('banner')).toContainText('Signed in');
	expect(bodies).toHaveLength(1);
});

test('a second waiting command replaces the first: one sign-in sends one command', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	const bodies = commandBodies(page);
	await page.getByRole('tab', { name: 'Fan only' }).click();
	await page.getByRole('button', { name: 'Start fan only' }).click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await expect(dialog.getByLabel('Control token')).toBeFocused();
	await page.keyboard.press('Escape');
	await expect(dialog).toBeHidden();
	await page.getByRole('tab', { name: 'AUTO', exact: true }).click();
	await page.getByRole('button', { name: 'Arm AUTO' }).click();
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	expect(bodies.map((b) => b.command.name)).toEqual(['fan_only', 'auto', 'auto']);
});

test('the Security group and the header agree after each sign-in', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	await expect(group).toContainText('This browser is not signed in.');
	await group.getByRole('button', { name: 'Sign in' }).click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(group).toContainText('This browser is signed in.');
	await expect(page.getByRole('banner')).toContainText('Signed in');
	await group.getByRole('button', { name: 'Sign out' }).click();
	await expect(group).toContainText('This browser is not signed in.');
	await expect(page.getByRole('banner')).toContainText('Not signed in');
	// The Save of a group signs in through the same dialog, and the group follows it.
	await group.getByRole('checkbox').check();
	await group.getByRole('button', { name: 'Save' }).click();
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	await expect(group).toContainText('This browser is signed in.');
});

test('a 403 auth_failed after a restart of the heater shows "Sign in" in the header', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual', { token: 'secret' });
	await page.getByRole('banner').getByRole('button', { name: 'Sign in' }).click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByRole('banner')).toContainText('Signed in');
	// The heater restarted: the sessions in RAM are gone (pb_auth.c).
	const base = test.info().project.use.baseURL ?? '';
	network.use(
		http.get(`${base}/api/v3/session`, () =>
			HttpResponse.json({
				api_version: 3,
				token_set: true,
				token_required: false,
				signed_in: false
			})
		),
		http.post(`${base}/api/v3/command`, () =>
			HttpResponse.json({ error: 'auth_failed' }, { status: 403 })
		)
	);
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByRole('banner')).toContainText('Not signed in');
	await expect(page.getByRole('dialog', { name: 'Sign in' })).toBeVisible();
});

test('a restart of the heater ends the session, and the header tells it', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	await page.getByRole('banner').getByRole('button', { name: 'Sign in' }).click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByRole('banner')).toContainText('Signed in');
	await openSettings(page, 'Device and firmware');
	await page.getByRole('button', { name: 'Restart', exact: true }).click();
	await page
		.getByRole('dialog', { name: 'Restart the heater?' })
		.getByRole('button', { name: 'Restart' })
		.click();
	// A new boot_id comes with the next state: the page reads the session again.
	await expect(page.getByRole('banner')).toContainText('Not signed in', { timeout: 10_000 });
});

test('the dialog names the waiting command, and the focus goes back to its control', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	// "Arm AUTO" is disabled while it sends: the browser moves the focus to <body> (review M3).
	const arm = page.getByRole('button', { name: 'Arm AUTO' });
	await arm.click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await expect(dialog).toContainText('After the sign-in, the page sends this request: Arm AUTO.');
	await page.keyboard.press('Escape');
	await expect(dialog).toBeHidden();
	await expect(arm).toBeFocused();
	await arm.click();
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByText('AUTO armed.')).toBeVisible();
	// The armed panel replaces the control: the focus goes to the result, where the control was.
	await expect(page.getByRole('status').filter({ hasText: 'AUTO armed.' })).toBeFocused();
});

test('Escape while the sign-in is sent does not stop the waiting command', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	const bodies = commandBodies(page);
	const base = test.info().project.use.baseURL ?? '';
	let release = (): void => undefined;
	const held = new Promise<undefined>((r) => {
		release = () => {
			r(undefined);
		};
	});
	network.use(
		// No response: the stateful mock answers (and signs in) after the hold.
		http.post(`${base}/api/v3/session`, async () => {
			await held;
		})
	);
	await page.getByRole('tab', { name: 'Fan only' }).click();
	await page.getByRole('button', { name: 'Start fan only' }).click();
	const dialog = page.getByRole('dialog', { name: 'Sign in' });
	await dialog.getByLabel('Control token').fill('secret');
	await dialog.getByRole('button', { name: 'Sign in' }).click();
	await page.keyboard.press('Escape');
	await expect(dialog).toBeVisible();
	release();
	await expect(dialog).toBeHidden();
	await expect.poll(() => bodies.length).toBe(2);
});
