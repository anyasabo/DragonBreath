// The attention banners (roadmap S10). A banner has a text and one control. It never sends a
// heat command. A state with no attention shows no banner.
import type { Locator } from '@playwright/test';
import { STATES } from '../src/mocks/fixtures';
import { createHandlers } from '../src/mocks/handlers';
import { commandBodies, expect, expectAccessible, openFixture, stopDevice, test } from './fixtures';

const banners = (page: import('@playwright/test').Page) =>
	page.getByRole('region', { name: 'Attention' }).getByRole('region');

test('Off while the printer prints: the print banner opens AUTO and sends nothing', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off_printing');
	const bodies = commandBodies(page);
	const banner = page.getByRole('region', { name: 'The printer prints' });
	await expect(banner).toContainText('The printer prints ASA, but the heater is Off.');
	await expectAccessible(page);
	await banner.getByRole('button', { name: 'Set up AUTO' }).click();
	const auto = page.getByRole('tab', { name: 'AUTO', exact: true });
	await expect(auto).toHaveAttribute('aria-selected', 'true');
	await expect(auto).toBeFocused();
	await expect(page.getByRole('button', { name: 'Arm AUTO' })).toBeVisible();
	expect(bodies).toEqual([]);
});

test('a state with no attention shows no banner', async ({ page, network }) => {
	for (const fixture of ['off', 'manual', 'auto_armed', 'dry'] as const) {
		await openFixture(page, network, fixture);
		await expect(page.getByRole('region', { name: 'Status' })).toBeVisible();
		await expect(banners(page)).toHaveCount(0);
	}
});

test('a restart in the last 30 min tells the time, the cause and the boot result', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'restarted');
	const banner = page.getByRole('region', { name: 'The heater restarted' });
	await expect(banner).toContainText(/The heater restarted at .+ after a low supply voltage\./);
	await expect(banner).toContainText(
		'At the start, AUTO was not armed, because the restart was not clean.'
	);
	await expectAccessible(page);
	await banner.getByRole('button', { name: 'Hide' }).click();
	await expect(banners(page)).toHaveCount(0);
	// The focus does not go to <body> (WCAG 2.4.3).
	await expect(page.getByRole('heading', { name: 'Dashboard' })).toBeFocused();
	// "Hide" lasts for this boot of the heater in this tab, also after a load (review 4.7).
	await page.reload();
	await expect(page.getByRole('region', { name: 'Status' })).toBeVisible();
	await expect(banners(page)).toHaveCount(0);
});

test('a hidden restart banner comes back after the next restart', async ({ page, network }) => {
	await openFixture(page, network, 'restarted');
	await page
		.getByRole('region', { name: 'The heater restarted' })
		.getByRole('button', { name: 'Hide' })
		.click();
	await expect(banners(page)).toHaveCount(0);
	await openFixture(page, network, 'restarted', {
		edit: (s) => {
			s.boot_id = 'fedcba9876543210fedcba9876543210';
		}
	});
	await expect(page.getByRole('region', { name: 'The heater restarted' })).toBeVisible();
});

/** The background and the left border of a banner. */
async function look(banner: Locator): Promise<string> {
	return banner.evaluate((el) => {
		const s = getComputedStyle(el);
		return `${s.backgroundColor} ${s.borderLeftColor}`;
	});
}

test('the restart banner has its own look: information after a clean restart, a notice after a crash', async ({
	page,
	network
}) => {
	// A clean restart (a power loss) while the printer prints: the restart banner is
	// information, the print banner is a notice. They do not look the same (Anya's note).
	await openFixture(page, network, 'off_printing', {
		edit: (s) => {
			s.boot = { ...s.boot, uptime_s: 60, reset_reason: 'poweron' };
		}
	});
	const restart = page.getByRole('region', { name: 'The heater restarted' });
	const print = page.getByRole('region', { name: 'The printer prints' });
	await expect(restart).toBeVisible();
	const info = await look(restart);
	expect(info).not.toBe(await look(print));
	await expectAccessible(page);
	// A restart after a low supply voltage needs attention: it looks as the other notices.
	await openFixture(page, network, 'off_printing', {
		edit: (s) => {
			s.boot = { ...s.boot, uptime_s: 60, reset_reason: 'brownout' };
		}
	});
	await expect(restart).toBeVisible();
	expect(await look(restart)).toBe(await look(print));
	expect(await look(restart)).not.toBe(info);
});

test('stale data: the banner has "Try again", and it polls at once', async ({ page, network }) => {
	await page.clock.install();
	await openFixture(page, network, 'off');
	await expect(page.getByRole('region', { name: 'Status' })).toBeVisible();
	stopDevice(network);
	await page.clock.runFor(10_000);
	const banner = page.getByRole('region', { name: 'No new data' });
	await expect(banner).toBeVisible();
	await expectAccessible(page);
	const polls: string[] = [];
	page.on('request', (r) => {
		if (r.url().endsWith('/api/v3/state')) polls.push(r.url());
	});
	await banner.getByRole('button', { name: 'Try again' }).click();
	await expect.poll(() => polls.length).toBeGreaterThan(0);
});

test('a first-heat result that needs action links to the group Sensors', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'first_heat_wrong_roles');
	const banner = page.getByRole('region', { name: 'Check the sensors' });
	await expect(banner).toContainText('Check the plugs first.');
	await expectAccessible(page);
	await banner.getByRole('link', { name: 'Open the sensor settings' }).click();
	await expect(page.getByRole('heading', { level: 2, name: 'Sensors', exact: true })).toBeFocused();
});

test('stale data: the banners tell the last known state in the past tense', async ({
	page,
	network
}) => {
	await page.clock.install({ time: new Date(2026, 11, 5, 21, 30) });
	await openFixture(page, network, 'off_printing');
	const print = page.getByRole('region', { name: /^The printer print/ });
	await expect(print).toContainText('The printer prints ASA, but the heater is Off.');
	stopDevice(network);
	await page.clock.runFor(10_000);
	await expect(page.getByRole('region', { name: 'No new data' })).toBeVisible();
	await expect(print).toContainText('At 9:30 PM, the printer printed ASA, and the heater was Off.');
	await expect(print.getByRole('heading')).toHaveText('The printer printed');
	await expect(page.getByText('The printer prints ASA')).toHaveCount(0);
	await expectAccessible(page);
});

test('stale data: the fault banner tells the last known fault', async ({ page, network }) => {
	await page.clock.install({ time: new Date(2026, 11, 5, 21, 30) });
	await openFixture(page, network, 'fault');
	const fault = page.getByRole('region', { name: 'Fault' });
	await expect(fault).toContainText('The heater stopped:');
	stopDevice(network);
	await page.clock.runFor(10_000);
	await expect(fault).toContainText('At 9:30 PM, a fault had stopped the heater:');
	await expect(fault.getByRole('button', { name: 'Clear fault' })).toBeDisabled();
});

test('a fault that clears while the focus is on "Clear fault": the focus goes to the page', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'fault');
	const button = page.getByRole('button', { name: 'Clear fault' });
	await button.focus();
	// An other client clears the fault. The next connection of the stream has the new state.
	const cleared = structuredClone(STATES.fault);
	cleared.revision += 1;
	cleared.safety = { ...cleared.safety, fault_latched: false, code: 'none' };
	cleared.status = { ...cleared.status, action: 'off', reason: 'mode_off' };
	network.use(
		...createHandlers('off', 'batch', test.info().project.use.baseURL, {
			edit: (s) => Object.assign(s, cleared)
		})
	);
	await expect(button).toHaveCount(0);
	await expect(page.getByRole('heading', { name: 'Dashboard' })).toBeFocused();
});
