// T2: numbers, units and times in the locale of the browser (navigator.languages). The text
// stays English: the catalog has one language (D14). The unit °C or °F is a device setting.
import { expect, openFixture, test } from './fixtures';

test.describe('a browser in German', () => {
	test.use({ locale: 'de-DE', timezoneId: 'Europe/Berlin' });

	test('the temperature has a decimal comma, the clock has 24 hours', async ({ page, network }) => {
		await page.clock.setFixedTime(new Date('2026-12-06T14:05:00Z'));
		await openFixture(page, network, 'auto_heating', {
			edit: (s) => {
				s.sensors.chamber.temperature_c = 48.9;
			}
		});
		const status = page.getByRole('region', { name: 'Status' });
		await expect(status.getByText('48,9 °C', { exact: true })).toBeVisible();
		await expect(page.getByText(/^Since 15:0\d: /)).toBeVisible();
	});
});

test.use({ locale: 'en-US', timezoneId: 'America/New_York' });

test('a browser in US English: a decimal point and a 12-hour clock', async ({ page, network }) => {
	await page.clock.setFixedTime(new Date('2026-12-06T14:05:00Z'));
	await openFixture(page, network, 'auto_heating', {
		edit: (s) => {
			s.sensors.chamber.temperature_c = 48.9;
		}
	});
	const status = page.getByRole('region', { name: 'Status' });
	await expect(status.getByText('48.9°C', { exact: true })).toBeVisible();
	await expect(page.getByText(/^Since 9:0\d AM: /)).toBeVisible();
});
