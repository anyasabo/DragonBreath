// The Playwright test of this project: the API mocks of src/mocks/ run in Node through
// @msw/playwright (D17). A request to a host other than the preview server fails the test,
// and the request does not leave the machine. A Content Security Policy violation fails the
// test (roadmap B5).
import AxeBuilder from '@axe-core/playwright';
import { defineNetworkFixture, type NetworkFixture } from '@msw/playwright';
import { test as base, expect, type Locator, type Page } from '@playwright/test';
import { createHandlers, type FixtureName } from '../src/mocks/handlers';

const LOCAL_HOST = '127.0.0.1';

interface Fixtures {
	network: NetworkFixture;
	foreignRequests: string[];
	cspViolations: string[];
}

declare global {
	interface Window {
		reportCspViolation?: (text: string) => void;
	}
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
	cspViolations: [
		async ({ context }, use) => {
			const violations: string[] = [];
			await context.exposeFunction('reportCspViolation', (text: string) => {
				violations.push(text);
			});
			await context.addInitScript(() => {
				document.addEventListener('securitypolicyviolation', (e) => {
					window.reportCspViolation?.(`${e.effectiveDirective} ${e.blockedURI}`);
				});
			});
			await use(violations);
			expect(violations, 'Content Security Policy violations').toEqual([]);
		},
		{ auto: true }
	],
	network: [
		async ({ context, baseURL }, use) => {
			const network = defineNetworkFixture({
				context,
				handlers: createHandlers('off', 'batch', baseURL)
			});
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
	network.resetHandlers(...createHandlers(fixture, 'batch', test.info().project.use.baseURL));
	await page.goto(`/?fixture=${fixture}`);
}

// The WCAG 2.2 AA rules of axe (CLAUDE.md, priority 2). The gate is zero violations.
const WCAG_TAGS = ['wcag2a', 'wcag2aa', 'wcag21a', 'wcag21aa', 'wcag22aa'];

/** Scan the page with axe in the light and the dark theme. The page keeps the light theme. */
export async function expectAccessible(page: Page): Promise<void> {
	for (const colorScheme of ['dark', 'light'] as const) {
		await page.emulateMedia({ colorScheme });
		const results = await new AxeBuilder({ page }).withTags(WCAG_TAGS).analyze();
		expect(
			results.violations.map(
				(v) => `${colorScheme}: ${v.id}: ${v.nodes.map((n) => n.target.join(' ')).join(', ')}`
			)
		).toEqual([]);
	}
}

/** The value of a row of the status card, by its label: "Mode", "Action", "Target", "Reason". */
export function statusRow(page: Page, label: string): Locator {
	return page
		.getByRole('region', { name: 'Status' })
		.locator('dl > div')
		.filter({ has: page.getByRole('term').getByText(label, { exact: true }) })
		.getByRole('definition');
}
