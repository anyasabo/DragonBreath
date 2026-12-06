// Phase A1: the automatic matrix. Each screen state, dialog, banner and sign-in form, at 320,
// 390 and 1280 px, in the light and the dark theme:
// - axe with the WCAG 2.2 AA tags (expectAccessible),
// - each target is at least 24 x 24 CSS px (WCAG 2.5.8),
// - at 320 px, no horizontal scroll (WCAG 1.4.10, reflow).
// The test of focus not obscured (WCAG 2.4.11) is at the end.
import type { Page } from '@playwright/test';
import type { FixtureName, MockOptions } from '../src/mocks/handlers';
import { expect, expectAccessible, failCommands, openFixture, stopDevice, test } from './fixtures';
import type { NetworkFixture } from '@msw/playwright';

/**
 * The targets smaller than 24 x 24 CSS px. The exceptions of WCAG 2.5.8: a link in a sentence
 * (inline), and a checkbox or a radio whose label is the target (the label is measured).
 */
async function smallTargets(page: Page): Promise<string[]> {
	return page.evaluate(() => {
		const out: string[] = [];
		const all = document.querySelectorAll<HTMLElement>(
			'a[href], button, input:not([type=hidden]), select, textarea, summary'
		);
		for (const el of all) {
			if (el.closest('[hidden]') !== null) continue;
			const own = el.getBoundingClientRect();
			// Not rendered (display: none) or visually hidden.
			if (own.width <= 1 && own.height <= 1) continue;
			let box = own;
			if (el instanceof HTMLInputElement && (el.type === 'checkbox' || el.type === 'radio')) {
				const label = el.closest('label');
				if (label !== null) box = label.getBoundingClientRect();
			}
			if (el instanceof HTMLAnchorElement) {
				const parent = el.parentElement?.textContent.trim().length ?? 0;
				if (parent > el.textContent.trim().length + 1) continue;
			}
			if (box.width < 24 || box.height < 24) {
				const name = el.textContent.trim() || (el.getAttribute('aria-label') ?? el.id);
				out.push(
					`${el.tagName.toLowerCase()} "${name.slice(0, 40)}" ${String(Math.round(box.width))}x${String(Math.round(box.height))}`
				);
			}
		}
		return out;
	});
}

async function checkState(page: Page, width: number): Promise<void> {
	await expectAccessible(page);
	expect(await smallTargets(page), 'targets under 24 x 24 px').toEqual([]);
	if (width === 320) {
		const scroll = await page.evaluate(
			() => document.documentElement.scrollWidth - document.documentElement.clientWidth
		);
		expect(scroll, 'horizontal scroll at 320 px').toBeLessThanOrEqual(0);
	}
}

const WIDTHS = [320, 390, 1280];

/** The dashboard of each fixture: the status, the banners and the panel of the device mode. */
const DASHBOARD: { fixture: FixtureName; options?: MockOptions }[] = [
	{ fixture: 'off' },
	{ fixture: 'off_printing' },
	{ fixture: 'off_klipper' },
	{ fixture: 'off_klipper_helper' },
	{ fixture: 'auto_armed' },
	{ fixture: 'auto_heating' },
	{ fixture: 'manual' },
	{ fixture: 'manual_over_auto' },
	{ fixture: 'dry' },
	{ fixture: 'fault' },
	{ fixture: 'inhibited' },
	{ fixture: 'restarted' },
	{ fixture: 'first_heat_wrong_roles' },
	{ fixture: 'setup_ap' },
	{ fixture: 'offline' },
	{ fixture: 'off', options: { token: 'secret', readAuth: true } }
];

async function open(
	page: Page,
	network: NetworkFixture,
	width: number,
	fixture: FixtureName,
	options: MockOptions = {}
): Promise<void> {
	await page.setViewportSize({ width, height: 800 });
	await openFixture(page, network, fixture, options);
	await expect(page.getByText(/^Connection: /)).toBeVisible();
	await expect(page.getByText('Connection: Connecting')).toHaveCount(0);
}

for (const width of WIDTHS) {
	const px = `${String(width)} px`;

	test(`matrix ${px}: the dashboard of each fixture`, async ({ page, network }) => {
		test.slow();
		for (const { fixture, options } of DASHBOARD) {
			await open(page, network, width, fixture, options);
			await test.step(fixture, () => checkState(page, width));
		}
	});

	test(`matrix ${px}: the panels of the modes and a command error`, async ({ page, network }) => {
		await open(page, network, width, 'off_klipper');
		for (const mode of ['AUTO', 'Manual', 'Dry']) {
			await page.getByRole('radio', { name: mode, exact: true }).check();
			await test.step(mode, () => checkState(page, width));
		}
		failCommands(network, 500, { error: 'internal' });
		await page.getByRole('button', { name: 'Start drying' }).click();
		await expect(page.getByRole('alert').filter({ hasText: /internal error/ })).toBeVisible();
		await test.step('command error', () => checkState(page, width));
	});

	test(`matrix ${px}: stale data`, async ({ page, network }) => {
		await page.clock.install();
		await open(page, network, width, 'off_printing');
		stopDevice(network);
		await page.clock.runFor(11_000);
		await expect(page.getByText('Last known values')).toBeVisible();
		await checkState(page, width);
	});

	test(`matrix ${px}: the dialogs and the sign-in of a command`, async ({ page, network }) => {
		await open(page, network, width, 'manual', { token: 'secret' });
		await page.getByRole('radio', { name: /^Manual/ }).check();
		await page.getByRole('button', { name: 'Start Manual heat' }).click();
		await expect(page.getByRole('dialog', { name: 'Start Manual heat?' })).toBeVisible();
		await test.step('start dialog', () => checkState(page, width));
		await page.getByRole('dialog').getByRole('button', { name: 'Start Manual heat' }).click();
		await expect(page.getByLabel('Control token', { exact: true })).toBeVisible();
		await test.step('command sign-in', () => checkState(page, width));

		await page.goto('/#/settings/device');
		await page.getByRole('button', { name: 'Factory reset' }).click();
		const reset = page.getByRole('dialog', { name: 'Reset the heater to the factory settings?' });
		await reset.getByRole('button', { name: 'Factory reset' }).click();
		await expect(reset.getByText(/^Type the word/)).toBeVisible();
		await test.step('factory reset dialog with an error', () => checkState(page, width));
		await page.keyboard.press('Escape');

		await page.goto('/#/settings/heating');
		await page.getByRole('checkbox', { name: /^Use the value of the board/ }).uncheck();
		await page
			.getByRole('region', { name: 'Safety' })
			.getByRole('button', { name: 'Save' })
			.click();
		await expect(page.getByRole('dialog', { name: 'Change the foldback cut?' })).toBeVisible();
		await test.step('foldback dialog', () => checkState(page, width));
	});

	test(`matrix ${px}: the list and each section of Settings`, async ({ page, network }) => {
		await open(page, network, width, 'off_klipper');
		await page.goto('/#/settings');
		await expect(page.getByRole('navigation', { name: 'Settings sections' })).toBeVisible();
		await checkState(page, width);
		for (const id of ['heating', 'sensors', 'network', 'security', 'device', 'log']) {
			await page.goto(`/#/settings/${id}`);
			await expect(page.locator('#section-title')).toBeFocused();
			await expect(page.getByText('Loading the settings of the heater…')).toHaveCount(0);
			if (id === 'network')
				await expect(page.getByRole('radio', { name: /^HomeNet/ })).toBeVisible();
			if (id === 'log') await page.getByRole('button', { name: 'Show the log' }).click();
			await test.step(id, () => checkState(page, width));
		}
	});
}

test('focus not obscured: on a phone, the bottom bar never covers the focused control', async ({
	page,
	network
}) => {
	test.slow();
	await page.setViewportSize({ width: 390, height: 844 });
	for (const hash of ['', '#/settings/heating', '#/settings/network', '#/settings/device']) {
		await openFixture(page, network, 'off_klipper');
		if (hash === '') {
			// The Dry panel has the most controls of the dashboard. The walk starts at its radio.
			await page.getByRole('radio', { name: 'Dry', exact: true }).check();
		} else {
			await page.goto(`/${hash}`);
			await expect(page.locator('#section-title')).toBeFocused();
		}
		await expect(page.getByText('Loading the settings of the heater…')).toHaveCount(0);
		const covered: string[] = [];
		let walked = 0;
		for (let i = 0; i < 120; i++) {
			await page.keyboard.press('Tab');
			const result = await page.evaluate(() => {
				const el = document.activeElement;
				const bar = document.querySelector('header nav');
				if (el === null || el === document.body || bar === null) return null;
				const r = el.getBoundingClientRect();
				const b = bar.getBoundingClientRect();
				// The bar is at the bottom of the viewport: the control must start above it.
				const hidden = !bar.contains(el) && r.top >= b.top;
				return hidden ? `${el.tagName.toLowerCase()} ${el.textContent.trim().slice(0, 30)}` : '';
			});
			if (result === null) break;
			walked++;
			if (result !== '') covered.push(result);
		}
		expect(walked, `focused controls on ${hash || '#/'}`).toBeGreaterThan(5);
		expect(covered, `covered controls on ${hash || '#/'}`).toEqual([]);
	}
});
