// The Playwright test of this project: the API mocks of src/mocks/ run in Node through
// @msw/playwright (D17). A request to a host other than the preview server fails the test,
// and the request does not leave the machine. A Content Security Policy violation fails the
// test (roadmap B5).
import AxeBuilder from '@axe-core/playwright';
import { defineNetworkFixture, type NetworkFixture } from '@msw/playwright';
import { test as base, expect, type Locator, type Page } from '@playwright/test';
import { http, HttpResponse } from 'msw';
import type { Schemas } from '../src/api/client';
import { createHandlers, type FixtureName, type MockOptions } from '../src/mocks/handlers';

const LOCAL_HOST = '127.0.0.1';

interface Fixtures {
	network: NetworkFixture;
	foreignRequests: string[];
	github: undefined;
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
	// The release check of F6 asks GitHub. By default, GitHub answers with the version of the
	// station fixture. A test that checks the release answers with page.route(), which comes
	// before this route.
	github: [
		// Playwright sets up the auto fixtures in this order, and the route of a later fixture
		// runs first. Thus this route answers before foreignRequests aborts the request.
		async ({ context }, use) => {
			await context.route('https://api.github.com/**', async (route) => {
				await route.fulfill({ json: { tag_name: 'v1.2.3', name: 'v1.2.3', body: '' } });
			});
			await use(undefined);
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
	fixture: FixtureName,
	options: MockOptions = {}
): Promise<void> {
	network.resetHandlers(
		...createHandlers(fixture, 'batch', test.info().project.use.baseURL, options)
	);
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
	return (
		page
			.getByRole('region', { name: 'Status' })
			.locator('dl > div')
			// By element, not by role: the Action row is hidden from the accessibility tree (its
			// live region has the label and the value), and the test reads the visible row.
			.filter({ has: page.locator('dt').getByText(label, { exact: true }) })
			.locator('dd')
	);
}

/** The POST bodies of /api/v3/command that the page sends. */
export function commandBodies(page: Page): Schemas['CommandRequest'][] {
	const bodies: Schemas['CommandRequest'][] = [];
	page.on('request', (r) => {
		if (r.method() === 'POST' && new URL(r.url()).pathname === '/api/v3/command') {
			bodies.push(r.postDataJSON() as Schemas['CommandRequest']);
		}
	});
	return bodies;
}

/** Each command gets this error response from now on. */
export function failCommands(
	network: NetworkFixture,
	status: number,
	body: Partial<Schemas['Error']> | null
): void {
	network.use(
		http.post(`${test.info().project.use.baseURL ?? ''}/api/v3/command`, () =>
			body === null
				? new HttpResponse('proxy error', { status })
				: HttpResponse.json(body, { status })
		)
	);
}

/** From now on, the device does not answer: the stream has no event, and each poll fails. */
export function stopDevice(network: NetworkFixture): void {
	const base = test.info().project.use.baseURL ?? '';
	network.use(
		http.get(
			`${base}/api/v3/events`,
			() =>
				new HttpResponse(new ReadableStream(), { headers: { 'Content-Type': 'text/event-stream' } })
		),
		http.get(`${base}/api/v3/state`, () => HttpResponse.error())
	);
}

/** The JSON bodies of the requests of a method to a path that the page sends. */
export function requestBodies(page: Page, method: string, path: string): unknown[] {
	const bodies: unknown[] = [];
	page.on('request', (r) => {
		if (r.method() === method && new URL(r.url()).pathname === path) {
			bodies.push(r.postDataJSON());
		}
	});
	return bodies;
}

/**
 * Open the Settings place with the link of the navigation. With `section`, open that section
 * of Settings with its link in the list (D40), for example "Heating".
 */
export async function openSettings(page: Page, section?: string): Promise<void> {
	await page.getByRole('link', { name: 'Settings', exact: true }).click();
	await expect(page.getByRole('heading', { name: 'Settings', exact: true })).toBeFocused();
	if (section !== undefined) await openSection(page, section);
}

/** Open a section of Settings with its link in the list or the side menu (D40). */
export async function openSection(page: Page, section: string): Promise<void> {
	await page
		.getByRole('navigation', { name: 'Settings sections' })
		.getByRole('link', { name: new RegExp(`^${section}`) })
		.click();
	await expect(page.getByRole('heading', { level: 2, name: section, exact: true })).toBeFocused();
}
