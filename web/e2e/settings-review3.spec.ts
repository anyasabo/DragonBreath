// The findings of the review after F9: a build that needs a token, the read setting with no
// token, and the release check after off and on.
import { expect, openFixture, openSection, openSettings, requestBodies, test } from './fixtures';

test('a build that needs a token: the setup steps start with the token', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'setup_ap', { tokenRequired: true });
	const steps = page.getByRole('region', { name: 'Set up the heater' });
	await expect(steps.getByRole('listitem').first()).toContainText('Set a control token');
	await steps.getByRole('link', { name: 'Set a control token' }).click();
	await expect(page.getByRole('region', { name: 'Security' })).toContainText(
		'Set the token now, before the heater joins your network.'
	);
	// The token field of the product schema is not in the form: the group Security sets it.
	await openSection(page, 'Network');
	const services = page.getByRole('region', { name: 'Printer and services' });
	await expect(services.getByLabel('Source', { exact: true })).toBeVisible();
	await expect(services.getByLabel(/Control token/)).toHaveCount(0);
	await expect(services.getByRole('group', { name: 'Security' })).toHaveCount(0);
});

test('a build that needs a token, on the LAN: a refused token tells why', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', { tokenRequired: true });
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	await expect(group).toContainText('It accepts the first token only from its setup access point.');
	await group.getByLabel('New control token', { exact: true }).fill('secret-1');
	await group.getByRole('button', { name: 'Set the token' }).click();
	await page
		.getByRole('dialog', { name: 'Set the control token?' })
		.getByRole('button', { name: 'Set the token' })
		.click();
	await expect(group.getByRole('alert')).toContainText('so the heater did not set the token');
});

test('the read setting stays on with no token: the checkbox can turn it off', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', {
		settings: (s) => {
			s.read_auth.value = true;
		}
	});
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Security');
	const group = page.getByRole('region', { name: 'Security' });
	const box = group.getByRole('checkbox', { name: /^The reads also need the token/ });
	await expect(box).toBeChecked();
	await box.uncheck();
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ read_auth: false }]);
	await expect(box).toBeDisabled();
});

test('the release check: off, then on, asks again after a failed check', async ({
	page,
	network
}) => {
	let asks = 0;
	await page.route('https://api.github.com/**', async (route) => {
		asks += 1;
		await route.abort();
	});
	await openFixture(page, network, 'off', {
		info: (i) => {
			i.build = 'release';
			i.firmware = 'v1.2.3';
		}
	});
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Firmware' });
	await expect(group).toContainText('could not get the latest release');
	const box = group.getByRole('checkbox', { name: /^Ask GitHub/ });
	await box.uncheck();
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group).toContainText('The release check is off.');
	await box.check();
	await group.getByRole('button', { name: 'Save' }).click();
	await expect.poll(() => asks).toBe(2);
});
