// The routes of the page after R1 (docs/ui-roadmap.md). The device serves the page at "/",
// "/setup", "/next" and at each other GET path: the captive portal of the setup access point
// sends a phone to a path of its own, for example "/generate_204" (Android) or
// "/hotspot-detect.html" (Apple). The page must work at each path: it uses hash routes and
// API paths from the root. The old page is at "/classic" until R3.
import { http, HttpResponse } from 'msw';
import { provisioning } from '../src/mocks/provisioning';
import { expect, expectAccessible, openFixture, openSettings, test } from './fixtures';

for (const path of ['/generate_204', '/hotspot-detect.html', '/setup', '/next']) {
	test(`the captive portal: the page at ${path} shows the setup steps`, async ({
		page,
		network
	}) => {
		await openFixture(page, network, 'setup_ap');
		await page.goto(path);
		const steps = page.getByRole('region', { name: 'Set up the heater' });
		await expect(steps).toBeVisible();
		await steps.getByRole('link', { name: 'Join a Wi-Fi network' }).click();
		await expect(page).toHaveURL(new RegExp(`${path}#/settings/network$`));
		await expect(page.getByRole('radio', { name: /^HomeNet/ })).toBeVisible();
	});
}

test('a product schema that the page cannot read links to the classic page', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'off');
	const doc = { ...provisioning(false), product_setup: { sections: 'not a list' } };
	network.use(
		http.get(`${test.info().project.use.baseURL ?? ''}/api/v1/provisioning`, () =>
			HttpResponse.json(doc)
		)
	);
	await openSettings(page, 'Network');
	const group = page.getByRole('region', { name: 'Printer and services' });
	await expect(group.getByRole('alert')).toContainText('cannot read');
	await expect(group.getByRole('link', { name: 'Open the classic page' })).toHaveAttribute(
		'href',
		'/classic'
	);
	await expectAccessible(page);
});
