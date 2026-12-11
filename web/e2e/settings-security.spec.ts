// The group "Security" (roadmap F7): the control token, the sign-in and the sign-out, and the
// setting that the reads also need the token.
import {
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	requestBodies,
	test
} from './fixtures';

test('no token: "Set the token" asks first, then the page asks for the sign-in', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v3/token');
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	await expect(group).toContainText(
		'No control token is set. Each device on the network can control the heater.'
	);
	await expect(
		group.getByRole('checkbox', { name: /^The reads also need the token/ })
	).toBeDisabled();
	await expectAccessible(page);
	await group.getByLabel('New control token', { exact: true }).fill('secret-1');
	await group.getByRole('button', { name: 'Set the token' }).click();
	const dialog = page.getByRole('dialog', { name: 'Set the control token?' });
	await expect(dialog).toContainText('All sessions end');
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(bodies).toEqual([]);
	await group.getByRole('button', { name: 'Set the token' }).click();
	await dialog.getByRole('button', { name: 'Set the token' }).click();
	await expect(group.getByText('The token is set. Sign in with the new token.')).toBeVisible();
	expect(bodies).toEqual([{ token: 'secret-1' }]);
	await expect(group).toContainText('A control token is set. This browser is not signed in.');
	await group.getByRole('button', { name: 'Sign in' }).click();
	await page.getByRole('dialog').getByLabel('Control token', { exact: true }).fill('secret-1');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(group).toContainText('A control token is set. This browser is signed in.');
});

test('a token with a space shows its error and sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v3/token');
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	await group.getByLabel('New control token', { exact: true }).fill('two words');
	await group.getByRole('button', { name: 'Set the token' }).click();
	await expect(
		group.getByText('Use 1 to 64 letters, digits or symbols, with no space.')
	).toBeVisible();
	expect(bodies).toEqual([]);
});

test('"Sign out" ends the session of this browser', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'abc' });
	const ends: string[] = [];
	page.on('request', (r) => {
		if (r.method() === 'DELETE' && r.url().endsWith('/api/v3/session')) ends.push(r.url());
	});
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	await group.getByRole('button', { name: 'Sign in' }).click();
	await page.getByRole('dialog').getByLabel('Control token', { exact: true }).fill('abc');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await group.getByRole('button', { name: 'Sign out' }).click();
	await expect(group).toContainText('A control token is set. This browser is not signed in.');
	expect(ends).toHaveLength(1);
});

test('"Remove the token" asks first', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'abc' });
	const bodies = requestBodies(page, 'POST', '/api/v3/token');
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	await group.getByRole('button', { name: 'Sign in' }).click();
	await page.getByRole('dialog').getByLabel('Control token', { exact: true }).fill('abc');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await group.getByRole('button', { name: 'Remove the token' }).click();
	const dialog = page.getByRole('dialog', { name: 'Remove the control token?' });
	await expect(dialog).toContainText('Each device on the network can then control the heater');
	await dialog.getByRole('button', { name: 'Remove the token' }).click();
	await expect(group).toContainText('No control token is set.');
	expect(bodies).toEqual([{ token: null }]);
});
