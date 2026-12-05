// The Playwright test of this project: the API mocks of src/mocks/ run in Node through
// @msw/playwright (D17). A request to a host other than the preview server fails the test,
// and the request does not leave the machine.
import { defineNetworkFixture, type NetworkFixture } from '@msw/playwright';
import { test as base, expect, type Page } from '@playwright/test';
import { createHandlers, type FixtureName } from '../src/mocks/handlers';

const LOCAL_HOST = '127.0.0.1';

interface Fixtures {
	network: NetworkFixture;
	foreignRequests: string[];
}

export const test = base.extend<Fixtures>({
	foreignRequests: [
		async ({ context }, use) => {
			const foreign: string[] = [];
			await context.route(
				(url) => url.hostname !== LOCAL_HOST && url.protocol !== 'data:',
				async (route) => {
					foreign.push(route.request().url());
					await route.abort('blockedbyclient');
				}
			);
			await use(foreign);
			expect(foreign, 'requests to another host').toEqual([]);
		},
		{ auto: true }
	],
	network: [
		async ({ context }, use) => {
			const network = defineNetworkFixture({ context, handlers: createHandlers('off', 'batch') });
			await network.enable();
			await use(network);
			await network.disable();
		},
		{ auto: true }
	]
});

export { expect };

/** Open the page with the handlers of a fixture, as `npm run dev` does with ?fixture=NAME. */
export async function openFixture(
	page: Page,
	network: NetworkFixture,
	fixture: FixtureName
): Promise<void> {
	network.resetHandlers(...createHandlers(fixture, 'batch'));
	await page.goto(`/?fixture=${fixture}`);
}
