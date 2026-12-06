// Dry (roadmap S8): a target and hours from 1 to 12. A material preset fills in both values and
// sends nothing (D13). "Start drying" sends `dry`. "Turn off" stops drying (D30).
import { commandBodies, expect, expectAccessible, openFixture, test } from './fixtures';

test('a preset fills in the values and sends no request', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Dry', exact: true }).check();
	const presets = page.getByRole('group', { name: 'Fill in the values for a filament' });
	await presets.getByRole('button', { name: 'PETG 65°C, 4 hours', exact: true }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveValue('65');
	await expect(page.getByLabel('Hours', { exact: true })).toHaveValue('4');
	await presets.getByRole('button', { name: 'Nylon 55°C, 8 hours', exact: true }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveValue('55');
	await expect(page.getByLabel('Hours', { exact: true })).toHaveValue('8');
	expect(bodies).toEqual([]);
	await expectAccessible(page);

	await page.getByRole('button', { name: 'Start drying' }).click();
	await expect(page.getByText('Drying started.')).toBeVisible();
	expect(bodies).toHaveLength(1);
	expect(bodies[0]?.command).toEqual({ name: 'dry', target_c: 55, hours: 8 });
	await expect(page.getByRole('button', { name: 'Stop drying' })).toHaveCount(0);
});

test('hours above 12 show the range', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Dry', exact: true }).check();
	await page.getByLabel('Hours', { exact: true }).fill('13');
	await page.getByRole('button', { name: 'Start drying' }).click();
	await expect(page.getByText('Enter a value from 1 to 12.')).toBeVisible();
	expect(bodies).toEqual([]);
});

test('a preset target above the maximum target becomes the maximum', async ({ page, network }) => {
	await openFixture(page, network, 'off', {
		edit: (s) => {
			s.target.maximum_c = 60;
		}
	});
	const bodies = commandBodies(page);
	await page.getByRole('radio', { name: 'Dry', exact: true }).check();
	const presets = page.getByRole('group', { name: 'Fill in the values for a filament' });
	await expect(presets.getByRole('button', { name: 'ABS 70°C, 4 hours' })).toHaveCount(0);
	await presets.getByRole('button', { name: 'ABS 60°C, 4 hours', exact: true }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveValue('60');
	await presets.getByRole('button', { name: 'PETG 60°C, 4 hours', exact: true }).click();
	await expect(page.getByLabel('Target', { exact: true })).toHaveValue('60');
	await page.getByRole('button', { name: 'Start drying' }).click();
	await expect(page.getByText('Drying started.')).toBeVisible();
	expect(bodies[0]?.command).toEqual({ name: 'dry', target_c: 60, hours: 4 });
});
