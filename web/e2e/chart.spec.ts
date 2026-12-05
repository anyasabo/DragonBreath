// The live chart (roadmap S11): the chamber and the target on one axis, the PTC as a number,
// clock times on the time axis and a text summary.
import { expect, expectAccessible, openFixture, test } from './fixtures';

test('the chart has a summary, the PTC as a number and clock times', async ({ page, network }) => {
	await openFixture(page, network, 'manual');
	const chart = page.getByRole('region', { name: 'Temperature' });
	await expect(chart.getByText(/^Since .+: 24\.3°C, steady\.$/)).toBeVisible();
	await expect(chart.getByText(/^Heater element: \d+(\.\d)?°C$/)).toBeVisible();
	await expect(chart.locator('svg .time-tick text').first()).toHaveText(/\d{1,2}:\d{2}/);
	await expect(chart.locator('svg .target')).toHaveCount(1);
	// One sample: the dot of the last value shows.
	await expect(chart.locator('svg circle.chamber')).toHaveCount(1);
	await expectAccessible(page);
});

test('with no target, the chart has no target line', async ({ page, network }) => {
	await openFixture(page, network, 'off');
	const chart = page.getByRole('region', { name: 'Temperature' });
	await expect(chart.getByText(/^Since /)).toBeVisible();
	await expect(chart.locator('svg .target')).toHaveCount(0);
});
