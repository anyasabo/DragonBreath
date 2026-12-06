// The groups "Wi-Fi and access point" and "Printer and services" (roadmap F7). They use the v1
// portal routes. The page loads GET /api/v1/provisioning only in AP mode or when the person
// opens a group: in station mode, the scan and the product schema cost the device time.
import {
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	requestBodies,
	test
} from './fixtures';

const PROVISIONING = '/api/v1/provisioning';

test('a page load in station mode sends no request to /api/v1/provisioning', async ({
	page,
	network
}) => {
	const urls: string[] = [];
	page.on('request', (r) => {
		if (r.url().includes(PROVISIONING)) urls.push(r.url());
	});
	await openFixture(page, network, 'off');
	await openSettings(page);
	await expect(page.getByRole('region', { name: 'Wi-Fi and access point' })).toBeVisible();
	await expect(page.getByRole('heading', { name: 'Security' })).toBeVisible();
	expect(urls).toEqual([]);
	await page
		.getByRole('region', { name: 'Wi-Fi and access point' })
		.getByRole('button', { name: 'Show the network settings' })
		.click();
	await expect(page.getByRole('radio', { name: /^HomeNet/ })).toBeVisible();
	expect(urls).toHaveLength(1);
});

test('the AP fixture shows the setup steps first', async ({ page, network }) => {
	await openFixture(page, network, 'setup_ap');
	const steps = page.getByRole('region', { name: 'Set up the heater' });
	await expect(steps).toBeVisible();
	await expect(steps.getByRole('listitem')).toHaveCount(3);
	await expect(steps.getByRole('link', { name: 'Join a Wi-Fi network' })).toHaveAttribute(
		'href',
		'#/settings/network'
	);
	// The steps come before the status of the heater.
	const first = page.locator('main section').first();
	await expect(first).toHaveAccessibleName('Set up the heater');
	await expectAccessible(page);
	// In AP mode, Settings loads the network settings with no tap, and shows them first.
	await steps.getByRole('link', { name: 'Join a Wi-Fi network' }).click();
	await expect(page.getByRole('radio', { name: /^HomeNet/ })).toBeVisible();
});

test('"Join" asks first, says what happens, then sends the network', async ({ page, network }) => {
	await openFixture(page, network, 'setup_ap');
	const bodies = requestBodies(page, 'POST', '/api/v1/provisioning/wifi');
	await page.goto('/#/settings/network');
	const group = page.getByRole('region', { name: 'Wi-Fi and access point' });
	await group.getByRole('radio', { name: /^HomeNet/ }).check();
	await group.getByLabel('Wi-Fi password', { exact: true }).fill('short');
	await group.getByRole('button', { name: 'Join the network' }).click();
	await expect(
		group.getByText('Use no password, 8 to 63 characters, or a key of 64 hex digits.')
	).toBeVisible();
	expect(bodies).toEqual([]);
	await group.getByLabel('Wi-Fi password', { exact: true }).fill('long enough');
	await group.getByRole('button', { name: 'Join the network' }).click();
	const dialog = page.getByRole('dialog', { name: 'Join HomeNet?' });
	await expect(dialog).toContainText('The heater saves the network and restarts');
	await expect(dialog).toContainText('http://dragonbreath.local/next');
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(bodies).toEqual([]);
	await group.getByRole('button', { name: 'Join the network' }).click();
	await dialog.getByRole('button', { name: 'Join and restart' }).click();
	await expect(group.getByText(/The heater restarts and joins HomeNet/)).toBeVisible();
	expect(bodies).toEqual([{ ssid: 'HomeNet', password: 'long enough' }]);
});

test('a hidden network: the name field', async ({ page, network }) => {
	await openFixture(page, network, 'setup_ap');
	const bodies = requestBodies(page, 'POST', '/api/v1/provisioning/wifi');
	await page.goto('/#/settings/network');
	const group = page.getByRole('region', { name: 'Wi-Fi and access point' });
	await group.getByRole('radio', { name: 'Other network (hidden)' }).check();
	await group.getByLabel('Network name (SSID)', { exact: true }).fill('Attic');
	await group.getByRole('button', { name: 'Join the network' }).click();
	await page
		.getByRole('dialog', { name: 'Join Attic?' })
		.getByRole('button', { name: 'Join and restart' })
		.click();
	await expect(group.getByText(/The heater restarts and joins Attic/)).toBeVisible();
	expect(bodies).toEqual([{ ssid: 'Attic', password: '' }]);
});

test('the access point settings ask first, because the heater restarts', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v1/provisioning/ap');
	await openSettings(page);
	const group = page.getByRole('region', { name: 'Wi-Fi and access point' });
	await group.getByRole('button', { name: 'Show the network settings' }).click();
	await expect(group.getByLabel('Access point name', { exact: true })).toHaveValue(
		'DragonBreath-a060ac'
	);
	await group.getByLabel('Access point name', { exact: true }).fill('Dragon');
	await group.getByRole('button', { name: 'Save the access point' }).click();
	const dialog = page.getByRole('dialog', { name: 'Save the access point and restart?' });
	// The device never sends the stored password. A blank field sets the default password.
	await expect(dialog).toContainText(
		'The password of the access point becomes the default password'
	);
	await dialog.getByRole('button', { name: 'Save and restart' }).click();
	await expect(
		group.getByText('The heater restarts with the new access point settings.')
	).toBeVisible();
	expect(bodies).toEqual([{ ssid: 'Dragon', password: '', ip: '192.168.4.1', ap_mode: 'temp' }]);
});

test('the product sections: each field has a label, a source shows its section', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'POST', '/api/v1/provisioning/product');
	await openSettings(page);
	const group = page.getByRole('region', { name: 'Printer and services' });
	await group.getByRole('button', { name: 'Show the printer settings' }).click();
	await expect(group.getByLabel('Source', { exact: true })).toHaveValue('5');
	await expect(group.getByLabel('Printer host', { exact: true })).toHaveValue('core-one.local');
	await expect(group.getByRole('group', { name: 'Bambu LAN' })).toHaveCount(0);
	for (const field of await group.locator('input, select').all()) {
		await expect(field).toHaveAccessibleName(/\S/);
	}
	await expectAccessible(page);
	await group.getByLabel('Source', { exact: true }).selectOption('1');
	const bambu = group.getByRole('group', { name: 'Bambu LAN' });
	await bambu.getByRole('button', { name: 'Search for printers on the network' }).click();
	await bambu.getByRole('button', { name: /^Use X1C-Garage/ }).click();
	await expect(bambu.getByLabel('Printer host', { exact: true })).toHaveValue('192.168.1.50');
	await expect(bambu.getByLabel('Serial', { exact: true })).toHaveValue('01S00A000000001');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toHaveLength(1);
	const values = (bodies[0] as { values: Record<string, string> }).values;
	expect(values.ctl_src).toBe('1');
	expect(values.bb_host).toBe('192.168.1.50');
	// A blank secret keeps the stored secret: the page does not send it.
	expect(values).not.toHaveProperty('bb_code');
});

test('a token with no session: the network settings ask for the sign-in', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off', { token: 'abc' });
	await openSettings(page);
	const group = page.getByRole('region', { name: 'Wi-Fi and access point' });
	await group.getByRole('button', { name: 'Show the network settings' }).click();
	await expect(group.getByRole('alert')).toHaveText(
		'The heater refused the request: it needs the control token. The group Security tells the state of the token and has the sign-in.'
	);
});
