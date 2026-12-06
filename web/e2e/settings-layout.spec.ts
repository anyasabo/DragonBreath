// The layout of Settings (D40): a list of the sections, and one page for each section. On a
// phone, the place shows the list and a section has a link back to it. On a desktop, a side
// menu is next to the section.
import {
	expect,
	expectAccessible,
	openFixture,
	openSection,
	openSettings,
	requestBodies,
	test
} from './fixtures';

const SECTIONS = ['Heating', 'Sensors', 'Network', 'Security', 'Device and firmware', 'Log'];
const PHONE = { width: 390, height: 844 };
const DESKTOP = { width: 1280, height: 800 };

test('the Settings place shows the list of the sections and no group', async ({ page }) => {
	await page.setViewportSize(PHONE);
	await page.goto('/');
	await openSettings(page);
	const list = page.getByRole('navigation', { name: 'Settings sections' });
	const links = list.getByRole('link');
	await expect(links).toHaveCount(SECTIONS.length);
	for (const [i, name] of SECTIONS.entries()) {
		await expect(links.nth(i)).toContainText(name);
	}
	await expect(page.getByRole('region', { name: 'Safety' })).toHaveCount(0);
	await expect(page.getByRole('link', { name: 'Open the classic page' })).toBeVisible();
});

test('a section shows its groups only, and has its own URL', async ({ page, network }) => {
	await page.setViewportSize(PHONE);
	// A printer with no chamber target: the section shows the filament zones.
	await openFixture(page, network, 'off_klipper');
	await openSettings(page);
	await openSection(page, 'Heating');
	await expect(page).toHaveURL(/#\/settings\/heating$/);
	for (const name of ['Safety', 'AUTO and power loss', 'Filament zones']) {
		await expect(page.getByRole('region', { name })).toBeVisible();
	}
	await expect(page.getByRole('region', { name: 'Sensors' })).toHaveCount(0);
	await expect(page.getByRole('region', { name: 'Event log' })).toHaveCount(0);
});

test('the back button of the browser goes back to the list, and forward to the section', async ({
	page
}) => {
	await page.goto('/');
	await openSettings(page);
	await openSection(page, 'Sensors');
	await page.goBack();
	await expect(
		page.getByRole('heading', { level: 2, name: 'Settings', exact: true })
	).toBeFocused();
	await expect(page.getByRole('navigation', { name: 'Settings sections' })).toBeVisible();
	await expect(page.getByRole('region', { name: 'Sensors' })).toHaveCount(0);
	await page.goForward();
	await expect(page.getByRole('heading', { level: 2, name: 'Sensors', exact: true })).toBeFocused();
	await page.goBack();
	await page.goBack();
	await expect(page.getByRole('heading', { name: 'Dashboard' })).toBeFocused();
});

test('a link opens a section, and a link with a group puts the focus on the group', async ({
	page
}) => {
	await page.goto('/#/settings/device');
	await expect(
		page.getByRole('heading', { level: 2, name: 'Device and firmware', exact: true })
	).toBeFocused();
	await expect(page.getByRole('region', { name: 'Firmware' })).toBeVisible();
	await page.goto('/#/settings/network/services');
	await expect(
		page.getByRole('heading', { level: 3, name: 'Printer and services', exact: true })
	).toBeFocused();
	await page.goto('/#/settings/other');
	await expect(page.getByRole('navigation', { name: 'Settings sections' })).toBeVisible();
});

test('on a phone, a section has a link back to the list and no side menu', async ({ page }) => {
	await page.setViewportSize(PHONE);
	await page.goto('/#/settings/security');
	await expect(page.getByRole('heading', { level: 2, name: 'Security' })).toBeFocused();
	await expect(page.getByRole('navigation', { name: 'Settings sections' })).toBeHidden();
	await page.getByRole('link', { name: 'All settings' }).click();
	await expect(page).toHaveURL(/#\/settings$/);
	await expect(
		page.getByRole('heading', { level: 2, name: 'Settings', exact: true })
	).toBeFocused();
});

test('on a desktop, a side menu is next to the section and marks it', async ({ page }) => {
	await page.setViewportSize(DESKTOP);
	await page.goto('/#/settings/heating');
	const menu = page.getByRole('navigation', { name: 'Settings sections' });
	await expect(menu).toBeVisible();
	await expect(menu.getByRole('link', { name: /^Heating/ })).toHaveAttribute(
		'aria-current',
		'page'
	);
	await expect(menu.getByRole('link', { name: /^Log/ })).not.toHaveAttribute('aria-current');
	await expect(page.getByRole('link', { name: 'All settings' })).toBeHidden();
	// The menu is next to the section, not over it.
	const menuBox = await menu.boundingBox();
	const groupBox = await page.getByRole('region', { name: 'Safety' }).boundingBox();
	expect(menuBox !== null && groupBox !== null && menuBox.x + menuBox.width <= groupBox.x).toBe(
		true
	);
	await menu.getByRole('link', { name: /^Log/ }).click();
	await expect(page.getByRole('heading', { level: 2, name: 'Log', exact: true })).toBeFocused();
	await expect(menu.getByRole('link', { name: /^Log/ })).toHaveAttribute('aria-current', 'page');
});

test('the keyboard opens a section, and Tab goes from its heading to its first field', async ({
	page
}) => {
	await page.goto('/');
	await openSettings(page);
	const heating = page
		.getByRole('navigation', { name: 'Settings sections' })
		.getByRole('link', { name: /^Heating/ });
	// Tab from the heading of the list to the first section.
	await page.keyboard.press('Tab');
	await expect(heating).toBeFocused();
	await page.keyboard.press('Enter');
	await expect(page.getByRole('heading', { level: 2, name: 'Heating' })).toBeFocused();
	await page.keyboard.press('Tab');
	await expect(page.getByLabel('Maximum target')).toBeFocused();
});

test('an edit stays when the person opens another section, and Save sends only its group', async ({
	page
}) => {
	const patches = requestBodies(page, 'PATCH', '/api/v3/settings');
	await page.goto('/#/settings/heating');
	await page.getByLabel('Maximum target').fill('60');
	await page.goto('/#/settings/device');
	await expect(page.getByRole('region', { name: 'Device' })).toBeVisible();
	await page.goBack();
	await expect(page.getByLabel('Maximum target')).toHaveValue('60');
	await page.getByRole('region', { name: 'Safety' }).getByRole('button', { name: 'Save' }).click();
	await expect(page.getByRole('region', { name: 'Safety' }).getByText('Saved.')).toBeVisible();
	expect(patches).toEqual([{ max_target_c: 60 }]);
});

test('the first-heat banner opens the Sensors section', async ({ page, network }) => {
	await openFixture(page, network, 'first_heat_wrong_roles');
	await page.getByRole('link', { name: 'Open the sensor settings' }).click();
	await expect(page).toHaveURL(/#\/settings\/sensors$/);
	await expect(page.getByRole('heading', { level: 2, name: 'Sensors', exact: true })).toBeFocused();
	await expect(page.getByRole('button', { name: 'Apply the swap' })).toBeVisible();
});

test('in AP mode, the list has Network first', async ({ page, network }) => {
	await openFixture(page, network, 'setup_ap');
	await openSettings(page);
	await expect(
		page.getByRole('navigation', { name: 'Settings sections' }).getByRole('link').first()
	).toContainText('Network');
});

for (const viewport of [PHONE, DESKTOP]) {
	const size = `${String(viewport.width)} px`;
	test(`no axe violation on the list and on each section at ${size}`, async ({ page }) => {
		await page.setViewportSize(viewport);
		await page.goto('/#/settings');
		await expect(page.getByRole('navigation', { name: 'Settings sections' })).toBeVisible();
		await expectAccessible(page);
		for (const [id, name] of [
			['heating', 'Heating'],
			['sensors', 'Sensors'],
			['network', 'Network'],
			['security', 'Security'],
			['device', 'Device and firmware'],
			['log', 'Log']
		] as const) {
			await page.goto(`/#/settings/${id}`);
			await expect(page.getByRole('heading', { level: 2, name, exact: true })).toBeFocused();
			await expectAccessible(page);
		}
	});
}
