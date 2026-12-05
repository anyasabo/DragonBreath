// The findings of the review after S11: an old outcome over a newer one, an error after a later
// state, the dialogs of a run that AUTO replaced, the reason of a disabled "Arm AUTO", and the
// announcement of a new banner.
import { http, HttpResponse } from 'msw';
import { expect, openFixture, test } from './fixtures';

test('an old send that times out does not replace the result of a newer send', async ({
	page,
	network
}) => {
	await page.clock.install();
	await openFixture(page, network, 'manual');
	const base = test.info().project.use.baseURL ?? '';
	network.use(
		http.post(`${base}/api/v3/command`, () => new Promise<never>(() => undefined), { once: true })
	);
	const status = page.getByRole('region', { name: 'Status' });
	const off = status.getByRole('button', { name: 'Turn off' });
	await off.click();
	await expect(status.getByText('Sending…')).toBeVisible();
	await off.click();
	await expect(status.getByText('Turned off.')).toBeVisible();
	await page.clock.runFor(15_000);
	await expect(status.getByText('Turned off.')).toBeVisible();
	await expect(status.getByRole('alert')).toHaveCount(0);
});

test('an error goes away after a later state', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const base = test.info().project.use.baseURL ?? '';
	network.use(
		http.post(
			`${base}/api/v3/command`,
			() => HttpResponse.json({ error: 'internal' }, { status: 500 }),
			{ once: true }
		)
	);
	const status = page.getByRole('region', { name: 'Status' });
	await status.getByRole('button', { name: 'Turn off' }).click();
	await expect(status.getByRole('alert')).toBeVisible();
	// A later state: the filter command changes the revision.
	await page.getByRole('button', { name: 'Run the filter' }).click();
	await expect(page.getByText('Filter started.')).toBeVisible();
	await expect(status.getByRole('alert')).toHaveCount(0);
});

test('a run that replaced AUTO: the dialogs tell what happens to AUTO', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual_over_auto');
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	const manual = page.getByRole('dialog', { name: 'Start Manual heat?' });
	await expect(manual).toContainText('AUTO starts again when the Manual run ends.');
	await page.keyboard.press('Escape');
	await page.getByRole('radio', { name: 'Dry', exact: true }).check();
	await page.getByRole('button', { name: 'Start drying' }).click();
	const dry = page.getByRole('dialog', { name: 'Start drying?' });
	await expect(dry).toContainText('AUTO does not start again after drying.');
});

test('the dialog from AUTO does not say that it ends AUTO', async ({ page, network }) => {
	await openFixture(page, network, 'auto_armed');
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	const dialog = page.getByRole('dialog', { name: 'Start Manual heat?' });
	await expect(dialog).toContainText('AUTO waits until the Manual run ends.');
	await expect(dialog).not.toContainText('This ends AUTO.');
});

test('a disabled "Arm AUTO" tells why', async ({ page, network }) => {
	await openFixture(page, network, 'off_klipper_helper');
	await page.getByRole('radio', { name: 'AUTO', exact: true }).check();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toHaveAccessibleDescription(
		/The Klipper helper controls the heat/
	);
});

test('a new banner is announced', async ({ page, network }) => {
	await openFixture(page, network, 'off_printing');
	await expect(
		page.getByRole('status').filter({ hasText: 'The printer prints ASA, but the heater is Off.' })
	).toHaveCount(1);
});
