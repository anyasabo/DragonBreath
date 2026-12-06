// D40: a person leaves a section of Settings with an edit that is not saved. The page asks
// "Discard the changes in GROUP?" with "Discard" and "Stay". "Stay" keeps the section, the
// edits and the URL, and the focus goes back to the control that started the navigation.
// "Discard" leaves and drops the edits. With no edit, the page does not ask. If the tab
// closes with an edit, `beforeunload` asks.
import type { Page } from '@playwright/test';
import { expect, expectAccessible, openSettings, requestBodies, test } from './fixtures';

const ASK_SAFETY = 'Discard the changes in Safety?';
const PHONE = { width: 390, height: 844 };

async function editSafety(page: Page): Promise<void> {
	await page.goto('/#/settings/heating');
	const max = page.getByLabel('Maximum target', { exact: true });
	await expect(max).toHaveValue('70');
	await max.fill('60');
}

function leaveDialog(page: Page, name = ASK_SAFETY) {
	return page.getByRole('dialog', { name });
}

const WAYS = [
	{
		way: 'the side menu',
		link: (page: Page) =>
			page.getByRole('navigation', { name: 'Settings sections' }).getByRole('link', {
				name: /^Sensors/
			}),
		url: /#\/settings\/sensors$/
	},
	{
		// On a phone, a section has a link to the list in place of the side menu.
		way: 'the link to the list on a phone',
		phone: true,
		link: (page: Page) => page.getByRole('link', { name: 'All settings' }),
		url: /#\/settings$/
	},
	{
		way: 'the Dashboard link',
		link: (page: Page) => page.getByRole('link', { name: 'Dashboard', exact: true }),
		url: /#\/$/
	},
	{
		way: 'the Settings link of the top bar',
		link: (page: Page) => page.getByRole('link', { name: 'Settings', exact: true }),
		url: /#\/settings$/
	}
];

for (const { way, link, url, phone = false } of WAYS) {
	test(`${way}: "Stay" keeps the section, the edit and the focus`, async ({ page }) => {
		if (phone) await page.setViewportSize(PHONE);
		const patches = requestBodies(page, 'PATCH', '/api/v3/settings');
		await editSafety(page);
		await link(page).click();
		const dialog = leaveDialog(page);
		await expect(dialog).toBeVisible();
		await expect(dialog.getByRole('button', { name: 'Stay' })).toBeFocused();
		await dialog.getByRole('button', { name: 'Stay' }).click();
		await expect(dialog).toBeHidden();
		await expect(page).toHaveURL(/#\/settings\/heating$/);
		await expect(page.getByLabel('Maximum target', { exact: true })).toHaveValue('60');
		await expect(link(page)).toBeFocused();
		expect(patches).toEqual([]);
	});

	test(`${way}: "Discard" leaves and drops the edit`, async ({ page }) => {
		if (phone) await page.setViewportSize(PHONE);
		await editSafety(page);
		await link(page).click();
		await leaveDialog(page).getByRole('button', { name: 'Discard' }).click();
		await expect(page).toHaveURL(url);
		await expect(page.getByRole('dialog', { name: ASK_SAFETY })).toBeHidden();
		await expect(page.getByLabel('Maximum target', { exact: true })).toHaveCount(0);
		await page.goto('/#/settings/heating');
		await expect(page.getByLabel('Maximum target', { exact: true })).toHaveValue('70');
	});
}

test('the back button: "Stay" keeps the section and the URL, "Discard" goes back', async ({
	page
}) => {
	await page.goto('/');
	await openSettings(page, 'Heating');
	const max = page.getByLabel('Maximum target', { exact: true });
	await max.fill('60');
	await page.goBack();
	const dialog = leaveDialog(page);
	await expect(dialog).toBeVisible();
	await dialog.getByRole('button', { name: 'Stay' }).click();
	await expect(page).toHaveURL(/#\/settings\/heating$/);
	await expect(max).toHaveValue('60');
	await expect(max).toBeFocused();

	await page.goBack();
	await leaveDialog(page).getByRole('button', { name: 'Discard' }).click();
	await expect(page).toHaveURL(/#\/settings$/);
	await expect(
		page.getByRole('heading', { level: 2, name: 'Settings', exact: true })
	).toBeFocused();
	// The history has no extra entry of the section: one more back leaves Settings.
	await page.goBack();
	await expect(page).toHaveURL(/:\d+\/$/);
});

test('the keyboard: Enter on a link asks, Escape stays, and the focus goes back to the link', async ({
	page
}) => {
	await editSafety(page);
	const sensors = page
		.getByRole('navigation', { name: 'Settings sections' })
		.getByRole('link', { name: /^Sensors/ });
	await sensors.focus();
	await page.keyboard.press('Enter');
	const dialog = leaveDialog(page);
	await expect(dialog).toBeVisible();
	await expect(dialog.getByRole('button', { name: 'Stay' })).toBeFocused();
	await page.keyboard.press('Escape');
	await expect(dialog).toBeHidden();
	await expect(sensors).toBeFocused();
	await expect(page).toHaveURL(/#\/settings\/heating$/);

	await page.keyboard.press('Enter');
	await expect(dialog).toBeVisible();
	await page.keyboard.press('Shift+Tab');
	await expect(dialog.getByRole('button', { name: 'Discard' })).toBeFocused();
	await page.keyboard.press('Enter');
	await expect(page).toHaveURL(/#\/settings\/sensors$/);
});

test('the dialog is accessible in the light and the dark theme', async ({ page }) => {
	await editSafety(page);
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	const dialog = leaveDialog(page);
	await expect(dialog).toBeVisible();
	await expect(dialog).toContainText('The changes are not saved.');
	await expectAccessible(page);
});

test('two groups with edits: the dialog names both', async ({ page }) => {
	await editSafety(page);
	await page
		.getByRole('region', { name: 'AUTO and power loss' })
		.getByRole('radio', { name: 'Arm AUTO', exact: true })
		.check();
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	await expect(
		leaveDialog(page, 'Discard the changes in Safety and AUTO and power loss?')
	).toBeVisible();
});

test('with no edit, or after Save, the page leaves and does not ask', async ({ page }) => {
	await page.goto('/#/settings/heating');
	await expect(page.getByLabel('Maximum target', { exact: true })).toHaveValue('70');
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	await expect(page).toHaveURL(/#\/settings$/);

	await editSafety(page);
	await page.getByLabel('Maximum target', { exact: true }).fill('70');
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	await expect(page).toHaveURL(/#\/settings$/);

	await editSafety(page);
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	await page.goBack();
	await expect(page.getByRole('dialog')).toHaveCount(0);
});

test('a link to a group of the same section does not ask', async ({ page }) => {
	await editSafety(page);
	await page.evaluate(() => {
		location.hash = '#/settings/heating/safety';
	});
	await expect(page.getByRole('dialog')).toHaveCount(0);
	await expect(page.getByLabel('Maximum target', { exact: true })).toHaveValue('60');
});

test('an edit in the Network section also asks', async ({ page }) => {
	await page.goto('/#/settings/network');
	const group = page.getByRole('region', { name: 'Printer and services' });
	const field = group.getByRole('textbox').first();
	await field.fill(`${await field.inputValue()}x`);
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	await expect(leaveDialog(page, 'Discard the changes in Printer and services?')).toBeVisible();
});

test('beforeunload asks only with an edit', async ({ page }) => {
	await page.goto('/#/settings/heating');
	await expect(page.getByLabel('Maximum target', { exact: true })).toHaveValue('70');
	const kinds: string[] = [];
	page.on('dialog', (d) => {
		kinds.push(d.type());
		void d.dismiss();
	});
	await page.reload();
	await expect(page.getByLabel('Maximum target', { exact: true })).toHaveValue('70');
	expect(kinds).toEqual([]);

	await page.getByLabel('Maximum target', { exact: true }).fill('60');
	await page.close({ runBeforeUnload: true });
	await expect.poll(() => kinds).toEqual(['beforeunload']);
});

test('a typed control token that is not set also asks, with the name of the group once', async ({
	page
}) => {
	await page.goto('/#/settings/security');
	await page.getByLabel('New control token', { exact: true }).fill('a-token');
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	await expect(leaveDialog(page, 'Discard the changes in Security?')).toBeVisible();
});
