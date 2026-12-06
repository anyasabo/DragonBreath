// The settings groups (roadmap F1): each group is a form with one Save. Save is active only
// after a change, and it sends one PATCH /api/v3/settings. The form shows the values of the
// response. A field error of the device shows next to its field.
import { http, HttpResponse } from 'msw';
import type { Page } from '@playwright/test';
import { expect, expectAccessible, openFixture, test } from './fixtures';

/** The PATCH bodies of /api/v3/settings that the page sends. */
function patches(page: Page): unknown[] {
	const bodies: unknown[] = [];
	page.on('request', (r) => {
		if (r.method() === 'PATCH' && new URL(r.url()).pathname === '/api/v3/settings') {
			bodies.push(r.postDataJSON());
		}
	});
	return bodies;
}

async function openSettings(page: Page): Promise<void> {
	await page.getByRole('link', { name: 'Settings' }).click();
	await expect(page.getByRole('heading', { name: 'Settings', exact: true })).toBeFocused();
}

test('a change sends nothing before Save, and Save shows the value of the device', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const bodies = patches(page);
	await openSettings(page);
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
	const bodies = patches(page);
	await openSettings(page);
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
	await openSettings(page);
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
	const bodies = patches(page);
	await openSettings(page);
	const group = page.getByRole('region', { name: 'Safety' });
	await group.getByLabel('Maximum target', { exact: true }).fill('60');
	await group.getByRole('button', { name: 'Save' }).click();
	await group.getByLabel('Control token').fill('secret');
	await group.getByRole('button', { name: 'Sign in' }).click();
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
	await openSettings(page);
	await expect(page.getByRole('alert')).toContainText('internal error');
	await expect(page.getByRole('button', { name: 'Try again' })).toBeVisible();
	await expectAccessible(page);
});
