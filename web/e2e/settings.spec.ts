// The settings groups (roadmap F1): each group is a form with one Save. Save is active only
// after a change, and it sends one PATCH /api/v3/settings. The form shows the values of the
// response. A field error of the device shows next to its field.
import { http, HttpResponse } from 'msw';
import {
	expect,
	expectAccessible,
	openFixture,
	openSettings,
	requestBodies,
	test
} from './fixtures';

test('a change sends nothing before Save, and Save shows the value of the device', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	const max = group.getByLabel('Maximum target', { exact: true });
	await expect(max).toHaveValue('70');
	const save = group.getByRole('button', { name: 'Save' });
	await expect(save).toBeDisabled();
	await max.fill('65');
	await expect(save).toBeEnabled();
	expect(bodies).toEqual([]);
	await expectAccessible(page);

	// The device stores its own value: the form shows it.
	network.use(
		http.patch(`${test.info().project.use.baseURL ?? ''}/api/v3/settings`, async ({ request }) => {
			const body = (await request.json()) as { max_target_c: number };
			const { SETTINGS } = await import('../src/mocks/fixtures');
			const next = structuredClone(SETTINGS);
			next.max_target_c.value = body.max_target_c - 1;
			return HttpResponse.json(next);
		})
	);
	await save.click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ max_target_c: 65 }]);
	await expect(max).toHaveValue('64');
	await expect(save).toBeDisabled();
});

test('a value out of range shows its error and sends nothing', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	const max = group.getByLabel('Maximum target', { exact: true });
	await max.fill('99');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Enter a value from 30°C to 70°C.')).toBeVisible();
	await expect(max).toHaveAttribute('aria-invalid', 'true');
	await expect(max).toBeFocused();
	expect(bodies).toEqual([]);
});

test('a field error of the device shows next to its field', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Heating');
	network.use(
		http.patch(`${test.info().project.use.baseURL ?? ''}/api/v3/settings`, () =>
			HttpResponse.json(
				{ error: 'invalid_setting', field: 'max_target_c', constraint: 'maximum', limit: 66 },
				{ status: 400 }
			)
		)
	);
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByLabel('Maximum target', { exact: true }).fill('68');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('The heater accepts at most 66°C.')).toBeVisible();
	await expect(group.getByRole('alert')).toContainText('did not accept');
	await expectAccessible(page);
});

test('a 403 shows the sign-in, and the save goes once after it', async ({ page, network }) => {
	await openFixture(page, network, 'off', { token: 'secret' });
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByLabel('Maximum target', { exact: true }).fill('60');
	await group.getByRole('button', { name: 'Save' }).click();
	await page.getByRole('dialog').getByLabel('Control token').fill('secret');
	await page.getByRole('dialog').getByRole('button', { name: 'Sign in' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ max_target_c: 60 }, { max_target_c: 60 }]);
});

test('the settings do not load: the error and "Try again"', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	network.use(
		http.get(`${test.info().project.use.baseURL ?? ''}/api/v3/settings`, () =>
			HttpResponse.json({ error: 'internal' }, { status: 500 })
		)
	);
	await openSettings(page, 'Heating');
	await expect(page.getByRole('alert')).toContainText('internal error');
	await expect(page.getByRole('button', { name: 'Try again' })).toBeVisible();
	await expectAccessible(page);
});

test('each safety field has a label, the bounds of the device and a unit', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	const field = (label: string) => group.getByLabel(label, { exact: true });
	await expect(field('Maximum target')).toHaveValue('70');
	await expect(field('Maximum target')).toHaveAccessibleDescription('30°C to 70°C');
	await expect(field('Communication watchdog')).toHaveValue('300');
	await expect(field('Communication watchdog')).toHaveAccessibleDescription(
		/^10 sec to 300 sec\. While the heater heats/
	);
	await expect(field('Cooldown release')).toHaveValue('40');
	await expect(field('Cooldown release')).toHaveAccessibleDescription(/^30°C to 65°C\./);
	await expect(
		group.getByRole('checkbox', { name: 'Use the value of the board (100°C)' })
	).toBeChecked();
	await expect(field('Foldback cut')).toBeDisabled();
	await expect(field('Foldback cut')).toHaveAccessibleDescription(/^90°C to 104°C\./);
	await expect(group.getByRole('radio', { name: 'On and off (bang-bang)' })).toBeChecked();
	await expect(
		group.getByText(
			'The heater latches off above 105°C at the heater element and above 85°C in the chamber. These cutoffs are fixed.'
		)
	).toBeVisible();
	await expectAccessible(page);
});

test('a change of the foldback cut asks first in a dialog', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByRole('checkbox', { name: /^Use the value of the board/ }).uncheck();
	await group.getByLabel('Foldback cut', { exact: true }).fill('98');
	await group.getByRole('button', { name: 'Save' }).click();
	const dialog = page.getByRole('dialog', { name: 'Change the foldback cut?' });
	await expect(dialog).toContainText('latches off with a fault');
	await expectAccessible(page);
	await dialog.getByRole('button', { name: 'Cancel' }).click();
	expect(bodies).toEqual([]);

	await group.getByRole('button', { name: 'Save' }).click();
	await dialog.getByRole('button', { name: 'Save the foldback cut' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ foldback_cut_c: 98 }]);

	// Back to the value of the board: null.
	await group.getByRole('checkbox', { name: /^Use the value of the board/ }).check();
	await group.getByRole('button', { name: 'Save' }).click();
	await dialog.getByRole('button', { name: 'Save the foldback cut' }).click();
	await expect.poll(() => bodies.length).toBe(2);
	expect(bodies[1]).toEqual({ foldback_cut_c: null });
});

test('the heater method and the watchdog go in one save', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const bodies = requestBodies(page, 'PATCH', '/api/v3/settings');
	await openSettings(page, 'Heating');
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByRole('radio', { name: 'PID (experimental)' }).check();
	await group.getByLabel('Communication watchdog', { exact: true }).fill('60');
	await group.getByRole('button', { name: 'Save' }).click();
	await expect(group.getByText('Saved.')).toBeVisible();
	expect(bodies).toEqual([{ comms_timeout_s: 60, heater_method: 'pid' }]);
	await expect(group.getByRole('radio', { name: 'PID (experimental)' })).toBeChecked();
});
