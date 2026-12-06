// The group "Firmware" (roadmap F6): the upload of a firmware file with progress, and the
// release check on GitHub (D10). The tests answer GitHub with page.route(): a request to
// another host that the test does not answer fails the test (e2e/fixtures.ts).
import type { Page } from '@playwright/test';
import { expect, expectAccessible, openFixture, openSettings, test } from './fixtures';

const RELEASE = {
	tag_name: 'v1.3.0',
	name: '<img src=x onerror=alert(1)>',
	body: 'Line one.\n<b>not bold</b>',
	html_url: 'https://github.com/anyasabo/DragonBreath/releases/tag/v1.3.0'
};

/** Answer the GitHub API with the release, and count the requests. */
async function github(page: Page, release: object = RELEASE): Promise<string[]> {
	const urls: string[] = [];
	await page.route('https://api.github.com/**', async (route) => {
		urls.push(route.request().url());
		await route.fulfill({ json: release });
	});
	return urls;
}

test('a second load within a day sends no GitHub request', async ({ page, network }) => {
	const urls = await github(page);
	await openFixture(page, network, 'off');
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Firmware' });
	await expect(group).toContainText('Version v1.3.0 is available.');
	await expect(group.getByText(RELEASE.name, { exact: true })).toBeVisible();
	await expect(group.locator('img')).toHaveCount(0);
	await expect(group.getByText('<b>not bold</b>')).toBeVisible();
	expect(urls).toEqual(['https://api.github.com/repos/anyasabo/DragonBreath/releases/latest']);
	await expectAccessible(page);
	// The reload keeps the hash #/settings.
	await page.reload();
	await expect(group).toContainText('Version v1.3.0 is available.');
	expect(urls).toHaveLength(1);
});

test('with the release check off, no request goes to GitHub', async ({ page, network }) => {
	const urls = await github(page);
	await openFixture(page, network, 'off', {
		settings: (s) => {
			s.ui.update_check.value = false;
		}
	});
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Firmware' });
	await expect(
		group.getByRole('checkbox', { name: 'Ask GitHub once a day for a new release' })
	).not.toBeChecked();
	await expect(group).toContainText('The release check is off.');
	expect(urls).toEqual([]);
});

test('a development build shows "Development build. No update check."', async ({
	page,
	network
}) => {
	const urls = await github(page);
	await openFixture(page, network, 'off', {
		info: (i) => {
			i.build = 'development';
			i.firmware = '9fef603';
		}
	});
	await openSettings(page, 'Device and firmware');
	await expect(page.getByRole('region', { name: 'Firmware' })).toContainText(
		'Development build. No update check.'
	);
	expect(urls).toEqual([]);
});

test('the same version: the firmware is the latest release', async ({ page, network }) => {
	await github(page, { ...RELEASE, tag_name: 'v1.2.3', name: 'v1.2.3' });
	await openFixture(page, network, 'off');
	await openSettings(page, 'Device and firmware');
	await expect(page.getByRole('region', { name: 'Firmware' })).toContainText(
		'This firmware is the latest release (v1.2.3).'
	);
});

test('an update asks first, uploads the file and loads the page with the new firmware', async ({
	page,
	network
}) => {
	await github(page);
	await openFixture(page, network, 'off');
	const uploads: string[] = [];
	page.on('request', (r) => {
		if (r.method() === 'POST' && r.url().endsWith('/api/v1/system/update')) uploads.push(r.url());
	});
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Firmware' });
	await group.getByLabel('Firmware file (.bin)', { exact: true }).setInputFiles({
		name: 'dragonbreath.bin',
		mimeType: 'application/octet-stream',
		buffer: Buffer.alloc(4096, 1)
	});
	await group.getByRole('button', { name: 'Update the firmware' }).click();
	const dialog = page.getByRole('dialog', { name: 'Update the firmware?' });
	await expect(dialog).toContainText('dragonbreath.bin');
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(uploads).toEqual([]);
	await group.getByRole('button', { name: 'Update the firmware' }).click();
	await dialog.getByRole('button', { name: 'Update the firmware' }).click();
	await expect(page.getByText('Firmware: v1.3.0 (release build)')).toBeVisible({
		timeout: 15_000
	});
	expect(uploads).toHaveLength(1);
});

test('the heater refuses an update while a mode is on', async ({ page, network }) => {
	await github(page);
	await openFixture(page, network, 'manual');
	await openSettings(page, 'Device and firmware');
	const group = page.getByRole('region', { name: 'Firmware' });
	await group.getByLabel('Firmware file (.bin)', { exact: true }).setInputFiles({
		name: 'dragonbreath.bin',
		mimeType: 'application/octet-stream',
		buffer: Buffer.alloc(16, 1)
	});
	await group.getByRole('button', { name: 'Update the firmware' }).click();
	await page
		.getByRole('dialog', { name: 'Update the firmware?' })
		.getByRole('button', { name: 'Update the firmware' })
		.click();
	await expect(group.getByRole('alert')).toHaveText(
		'The heater refused, because a mode is on or the heater heats. Turn off the heater, then try again.'
	);
});
