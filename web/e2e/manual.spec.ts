// Manual (roadmap S6): a target and hours. A preset only fills the target (D13). "Start Manual
// heat" sends `heat`. If AUTO is armed, the dialog tells that AUTO starts again after the run.
import { commandBodies, expect, expectAccessible, openFixture, statusRow, test } from './fixtures';

test('AUTO armed: the dialog tells that AUTO starts again', async ({ page, network }) => {
	await openFixture(page, network, 'auto_armed');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	const dialog = page.getByRole('dialog', { name: 'Start Manual heat?' });
	await expect(dialog).toContainText(
		'AUTO waits until the Manual run ends. Then AUTO starts again.'
	);
	await page.keyboard.press('Escape');
	expect(bodies).toEqual([]);
});

test('the command has the target and the hours', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	await page.getByLabel('Target', { exact: true }).fill('55');
	await page.getByLabel('Hours', { exact: true }).fill('3');
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	await expect(page.getByText('Manual heat started.')).toBeVisible();
	expect(bodies).toHaveLength(1);
	expect(bodies[0]?.command).toEqual({ name: 'heat', target_c: 55, hours: 3 });
	await expect(statusRow(page, 'Target')).toHaveText('55°C, set in Manual');
});

test('a preset fills the target and sends no request', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	const presets = page.getByRole('group', { name: 'Fill in the target' });
	await presets.getByRole('button', { name: '60°C' }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveValue('60');
	await presets.getByRole('button', { name: '50°C' }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveValue('50');
	expect(bodies).toEqual([]);
	await expectAccessible(page);
});

test('a target out of range shows its error and sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	await page.getByLabel('Target', { exact: true }).fill('25');
	await page.getByLabel('Hours', { exact: true }).fill('');
	await page.getByRole('button', { name: 'Start Manual heat' }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveAttribute('aria-invalid', 'true');
	await expect(page.getByText('Enter a value from 30°C to 70°C.')).toBeVisible();
	await expect(page.getByText('Enter a value from 1 to 24.')).toBeVisible();
	await expect(page.getByLabel('Target', { exact: true })).toBeFocused();
	expect(bodies).toEqual([]);
	await expectAccessible(page);
});

test('a Manual run over AUTO shows that AUTO starts again after it', async ({ page, network }) => {
	await openFixture(page, network, 'manual_over_auto');
	await expect(statusRow(page, 'After the run')).toHaveText('AUTO starts again');
	await openFixture(page, network, 'manual');
	await expect(statusRow(page, 'After the run')).toHaveText('Off');
	await openFixture(page, network, 'off');
	await expect(statusRow(page, 'After the run')).toHaveCount(0);
});

test('a preset above the maximum target is not shown', async ({ page, network }) => {
	await openFixture(page, network, 'off', {
		edit: (s) => {
			s.target.maximum_c = 60;
		}
	});
	await page.getByRole('radio', { name: 'Manual', exact: true }).check();
	const presets = page.getByRole('group', { name: 'Fill in the target' });
	await expect(presets.getByRole('button')).toHaveText(['50°C', '55°C', '60°C']);
	await expect(page.getByText('30°C to 60°C')).toBeVisible();
});
