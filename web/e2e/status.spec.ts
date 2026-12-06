// The status card of roadmap S3: the chamber, then Mode, Action, Target and Reason, by label.
import type { FixtureName } from '../src/mocks/handlers';
import { expect, expectAccessible, openFixture, statusRow, test } from './fixtures';

test('Off while the printer prints', async ({ page, network }) => {
	await openFixture(page, network, 'off_printing');
	await expect(statusRow(page, 'Mode')).toHaveText('Off');
	await expect(statusRow(page, 'Reason')).toHaveText('The mode is Off.');
});

interface Expected {
	chamber: string;
	mode: string;
	action: string;
	target: string;
	reason: string;
}

const CASES: [FixtureName, Expected][] = [
	[
		'off',
		{
			chamber: '24.3°C',
			mode: 'Off',
			action: 'Off',
			target: 'No target',
			reason: 'The mode is Off.'
		}
	],
	[
		'auto_armed',
		{
			chamber: '24.3°C',
			mode: 'AUTO',
			action: 'Waiting',
			target: 'No target',
			reason: 'The printer does not print.'
		}
	],
	[
		'auto_heating',
		{
			chamber: '41.5°C',
			mode: 'AUTO',
			action: 'Heating',
			target: '60°C, from the chamber target of the printer',
			reason: 'Nothing stops the heat.'
		}
	],
	[
		'manual',
		{
			chamber: '24.3°C',
			mode: 'Manual',
			action: 'Heating',
			target: '50°C, set in Manual',
			reason: 'Nothing stops the heat.'
		}
	],
	[
		'dry',
		{
			chamber: '24.3°C',
			mode: 'Dry',
			action: 'Drying',
			target: '55°C, set in Dry',
			reason: 'Nothing stops the heat.'
		}
	],
	[
		'fault',
		{
			chamber: '24.3°C',
			mode: 'Off',
			action: 'Fault',
			target: 'No target',
			reason: 'A fault stopped the heater.'
		}
	],
	[
		'inhibited',
		{
			chamber: '24.3°C',
			mode: 'Off',
			action: 'Fault',
			target: 'No target',
			reason: 'Heat is blocked until the heater restarts.'
		}
	],
	[
		'setup_ap',
		{
			chamber: 'No reading: the sensor is not connected.',
			mode: 'Off',
			action: 'Off',
			target: 'No target',
			reason: 'The mode is Off.'
		}
	]
];

for (const [fixture, e] of CASES) {
	test(`the status card of ${fixture}`, async ({ page, network }) => {
		await openFixture(page, network, fixture);
		const card = page.getByRole('region', { name: 'Status' });
		await expect(card.getByText('Chamber', { exact: true })).toBeVisible();
		await expect(card.getByText(e.chamber, { exact: true })).toBeVisible();
		await expect(statusRow(page, 'Mode')).toHaveText(e.mode);
		await expect(statusRow(page, 'Action')).toHaveText(e.action);
		await expect(statusRow(page, 'Action').getByRole('status')).toHaveText(e.action);
		await expect(statusRow(page, 'Target')).toHaveText(e.target);
		await expect(statusRow(page, 'Reason')).toHaveText(e.reason);
		await expectAccessible(page);
	});
}

test('a timed run shows its end as a clock time and the time left', async ({ page, network }) => {
	await page.clock.install({ time: new Date(2026, 11, 5, 21, 30) });
	await openFixture(page, network, 'manual');
	await expect(statusRow(page, 'Run ends')).toHaveText('11:30 PM (2 hr, 0 min left)');
	await expectAccessible(page);
});
