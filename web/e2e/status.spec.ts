// The status card (roadmap S3, review 4.1): the chamber, the target with its source and the
// heater element together at the top, then Mode, Action and Reason, by label. A value that
// repeats "Off" or tells nothing is not shown: with the mode Off, only the mode tells it, and
// "Reason" shows only when something stops the heat.
import type { FixtureName } from '../src/mocks/handlers';
import { expect, expectAccessible, openFixture, statusRow, test } from './fixtures';

test('Off while the printer prints', async ({ page, network }) => {
	await openFixture(page, network, 'off_printing');
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
	await expect(statusRow(page, 'Reason')).toHaveCount(0);
});

/** The text of each row, or null: the card has no such row. */
interface Expected {
	/** The regulation temperature and its source. */
	chamber: string;
	/** The chamber sensor of the heater, when the heater regulates on the printer value. */
	sensor?: string;
	target: string | null;
	ptc: string;
	mode: string;
	action: string | null;
	reason: string | null;
}

const CASES: [FixtureName, Expected][] = [
	[
		'off',
		{
			chamber: '24.3°C Chamber (heater)',
			target: null,
			ptc: '25°C',
			mode: 'Off',
			action: null,
			reason: null
		}
	],
	[
		'auto_armed',
		{
			chamber: '24.3°C Chamber (heater)',
			target: 'No target',
			ptc: '25°C',
			mode: 'AUTO',
			action: 'Waiting',
			reason: 'The printer does not print.'
		}
	],
	[
		'auto_heating',
		{
			chamber: '41.5°C Chamber (heater)',
			target: '60°C From the chamber target of the printer',
			ptc: '92.4°C',
			mode: 'AUTO',
			action: 'Heating',
			reason: null
		}
	],
	[
		// The device case: AUTO regulates on the printer chamber value at the target, and the
		// relay is off. The chamber sensor of the heater reads less.
		'auto_holding',
		{
			chamber: '56.1°C Chamber (printer)',
			sensor: '51°C',
			target: '55°C From the chamber target of the printer',
			ptc: '64.2°C',
			mode: 'AUTO',
			action: 'At target, heater off',
			reason: null
		}
	],
	[
		'manual',
		{
			chamber: '24.3°C Chamber (heater)',
			target: '50°C Set in Manual',
			ptc: '25°C',
			mode: 'Manual',
			action: 'Heating',
			reason: null
		}
	],
	[
		'dry',
		{
			chamber: '24.3°C Chamber (heater)',
			target: '55°C Set in Dry',
			ptc: '25°C',
			mode: 'Dry',
			action: 'Drying',
			reason: null
		}
	],
	[
		'fan_only',
		{
			chamber: '24.3°C Chamber (heater)',
			target: null,
			ptc: '62°C',
			mode: 'Fan only',
			action: 'Cooling down',
			reason: null
		}
	],
	[
		'fault',
		{
			chamber: '24.3°C Chamber (heater)',
			target: null,
			ptc: '106°C',
			mode: 'Off',
			action: 'Fault',
			reason: 'A fault stopped the heater.'
		}
	],
	[
		'inhibited',
		{
			chamber: '24.3°C Chamber (heater)',
			target: null,
			ptc: '25°C',
			mode: 'Off',
			action: 'Fault',
			reason: 'Heat is blocked until the heater restarts.'
		}
	],
	[
		'setup_ap',
		{
			chamber: 'No reading: the sensor is not connected. Chamber (heater)',
			target: null,
			ptc: '25°C',
			mode: 'Off',
			action: null,
			reason: null
		}
	]
];

for (const [fixture, e] of CASES) {
	test(`the status card of ${fixture}`, async ({ page, network }) => {
		await openFixture(page, network, fixture);
		await expect(statusRow(page, 'Chamber')).toHaveText(e.chamber);
		if (e.sensor === undefined) await expect(statusRow(page, 'Chamber (heater)')).toHaveCount(0);
		else await expect(statusRow(page, 'Chamber (heater)')).toHaveText(e.sensor);
		await expect(statusRow(page, 'Heater element')).toHaveText(e.ptc);
		await expect(statusRow(page, 'Mode')).toHaveText(e.mode);
		for (const [label, text] of [
			['Target', e.target],
			['Action', e.action],
			['Reason', e.reason]
		] as const) {
			if (text === null) await expect(statusRow(page, label)).toHaveCount(0);
			else await expect(statusRow(page, label)).toHaveText(text);
		}
		// "Off" once, not four times (review 4.1).
		const card = page.getByRole('region', { name: 'Status' });
		if (e.mode === 'Off' && e.action === null) {
			await expect(card.locator('dl').getByText('Off', { exact: true })).toHaveCount(1);
		}
		await expect(card).not.toContainText('Nothing stops the heat');
		await expectAccessible(page);
	});
}

test('the action is a live region, also while its row is hidden', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const card = page.getByRole('region', { name: 'Status' });
	await expect(card.getByRole('status').filter({ hasText: 'Off' })).toHaveCount(1);
	await page.getByRole('tab', { name: 'Fan only' }).click();
	await page.getByRole('button', { name: 'Start fan only' }).click();
	await expect(statusRow(page, 'Action')).toHaveText('Fan only');
	await expect(card.getByRole('status').filter({ hasText: 'Fan only' })).toHaveCount(1);
	// A screen reader reads the action once, not in the live region and again in the row. The
	// other "Fan only" is the mode.
	const tree = await card.ariaSnapshot();
	expect(tree.match(/Fan only/g)).toHaveLength(2);
	expect(tree).toContain('Mode');
	expect(tree).toContain('Action: Fan only');
});

test('a timed run shows its end as a clock time and the time left', async ({ page, network }) => {
	await page.clock.install({ time: new Date(2026, 11, 5, 21, 30) });
	await openFixture(page, network, 'manual');
	await expect(statusRow(page, 'Run ends')).toHaveText('11:30 PM (2 hr, 0 min left)');
	await expectAccessible(page);
});
