// Commands and the sign-in (roadmap S4): progress, then the result. A failed command shows its
// error next to its control. A 403 shows the sign-in form, and the command goes once more.
import { delay, http } from 'msw';
import { STATES } from '../src/mocks/fixtures';
import {
	commandBodies,
	expect,
	expectAccessible,
	failCommands,
	openFixture,
	statusRow,
	stopDevice,
	test
} from './fixtures';

test('"Clear fault" with HTTP 500 shows the error next to the control', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'fault');
	failCommands(network, 500, { error: 'internal' });
	const button = page.getByRole('region', { name: 'Fault' }).getByRole('button', {
		name: 'Clear fault'
	});
	await button.click();
	// The outcome is after the banner, because a cleared fault removes the banner.
	const error = page.getByRole('alert').filter({ hasText: 'internal error' });
	await expect(error).toHaveText(
		'The heater had an internal error. Try again. If the error stays, restart the heater.'
	);
	const [b, e] = [await button.boundingBox(), await error.boundingBox()];
	expect((e?.y ?? 0) - (b?.y ?? 0)).toBeGreaterThan(0);
	expect((e?.y ?? 0) - (b?.y ?? 0)).toBeLessThan(120);
	await expectAccessible(page);
});

test('"Turn off" with HTTP 500 shows the error next to the control', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	failCommands(network, 500, { error: 'internal' });
	const status = page.getByRole('region', { name: 'Mode' });
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(status.getByRole('alert')).toContainText('internal error');
});

test('a response with no JSON shows the HTTP status', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	failCommands(network, 502, null);
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByRole('alert')).toHaveText(
		'The heater answered with HTTP error 502. Try again.'
	);
});

test('a command shows progress, then the result and the new state', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	const bodies = commandBodies(page);
	const base = test.info().project.use.baseURL ?? '';
	network.use(
		// No response: the next handler (the stateful mock) answers after the delay.
		http.post(`${base}/api/v3/command`, async () => {
			await delay(500);
		})
	);
	await page.getByRole('button', { name: 'Turn off' }).click();
	await expect(page.getByRole('button', { name: 'Turn off' })).toBeEnabled();
	await expect(page.getByText('Sending…')).toBeVisible();
	await expect(page.getByText('Turned off.')).toBeVisible();
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
	expect(bodies).toHaveLength(1);
	expect(bodies[0]?.command).toEqual({ name: 'off' });
	expect(bodies[0]?.actor.kind).toBe('web');
	await expectAccessible(page);
});

test('"Clear fault" sends the revision and shows the result', async ({ page, network }) => {
	await openFixture(page, network, 'fault');
	const bodies = commandBodies(page);
	await page.getByRole('button', { name: 'Clear fault' }).click();
	await expect(page.getByText('Fault cleared.')).toBeVisible();
	expect(bodies[0]).toMatchObject({ command: { name: 'clear_fault' }, expected_revision: 9 });
	// The action is Off again: the card no longer shows an action row for it.
	await expect(statusRow(page, 'Action')).toHaveCount(0);
});

test('a 403 shows the sign-in, and the command goes once after it', async ({ page, network }) => {
	await openFixture(page, network, 'fault', { token: 'secret' });
	const bodies = commandBodies(page);
	await page.getByRole('button', { name: 'Clear fault' }).click();
	const token = page.getByLabel('Control token');
	await expect(token).toHaveAttribute('type', 'password');
	await expect(token).toHaveAttribute('autocomplete', 'current-password');
	await expectAccessible(page);

	await token.fill('wrong');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByRole('alert').last()).toHaveText(
		'The token is wrong. Check it, then try again.'
	);
	expect(bodies).toHaveLength(1);

	await token.fill('secret');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(page.getByText('Fault cleared.')).toBeVisible();
	await expect(token).toHaveCount(0);
	expect(bodies).toHaveLength(2);
	expect(bodies[1]).toEqual(bodies[0]);
});

test('"Cancel" closes the sign-in and sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'fault', { token: 'secret' });
	const bodies = commandBodies(page);
	await page.getByRole('button', { name: 'Clear fault' }).click();
	await page.getByRole('button', { name: 'Cancel' }).click();
	await expect(page.getByLabel('Control token')).toHaveCount(0);
	expect(bodies).toHaveLength(1);
});

test('after the sign-in, a 409 shows the new state and its error', async ({ page, network }) => {
	await openFixture(page, network, 'fault', { token: 'secret' });
	await page.getByRole('button', { name: 'Clear fault' }).click();
	const changed = structuredClone(STATES.auto_armed);
	changed.revision = 12;
	failCommands(network, 409, { error: 'revision_conflict', state: changed });
	await page.getByLabel('Control token').fill('secret');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(statusRow(page, 'Mode')).toHaveText('AUTO');
	await expect(page.getByRole('alert').last()).toHaveText(
		'The state changed before the command arrived. Check the new state, then try again.'
	);
});

for (const [status, code, text] of [
	[
		403,
		'token_required',
		'The heater needs a control token for commands. Set a token in the settings, in the group Security. Then try again.'
	],
	[429, 'auth_locked', 'Too many wrong tokens. Wait a few minutes, then try again.']
] as const) {
	test(`${String(status)} ${code} has its own text`, async ({ page, network }) => {
		await openFixture(page, network, 'manual');
		failCommands(network, status, { error: code });
		await page.getByRole('button', { name: 'Turn off' }).click();
		await expect(page.getByRole('alert')).toHaveText(text);
		await expect(page.getByLabel('Control token')).toHaveCount(0);
	});
}

test('stale data: only "Turn off" stays active', async ({ page, network }) => {
	await page.clock.install();
	await openFixture(page, network, 'fault');
	await expect(page.getByRole('button', { name: 'Clear fault' })).toBeEnabled();
	stopDevice(network);
	await page.clock.runFor(10_000);
	await expect(page.getByText('Last known values')).toBeVisible();
	await expect(page.getByRole('button', { name: 'Clear fault' })).toBeDisabled();
	await expect(page.getByRole('button', { name: 'Turn off' })).toBeEnabled();
});

test('a read with 403 shows the sign-in, and the state comes after it', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual', { token: 'secret', readAuth: true });
	await expect(page.getByText('to show its state')).toBeVisible();
	await expect(page.getByText('Connection: Sign-in needed')).toBeVisible();
	await expect(page.getByText('did not send its state')).toHaveCount(0);
	await expectAccessible(page);
	await page.getByRole('main').getByRole('button', { name: 'Sign in' }).click();
	await page.getByLabel('Control token').fill('secret');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(statusRow(page, 'Mode')).toHaveText('Manual');
	await expect(page.getByLabel('Control token')).toHaveCount(0);
});
