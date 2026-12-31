// A hidden page holds no event stream: each stream uses RAM and one of the two slots of the heater.
import { expect, openFixture, test } from './fixtures';

test('a hidden page has no event stream, and a visible page opens it again', async ({
	page,
	network
}) => {
	await page.addInitScript(() => {
		const open = new Set<EventSource>();
		const Native = window.EventSource;
		window.EventSource = class extends Native {
			constructor(url: string | URL, init?: EventSourceInit) {
				super(url, init);
				open.add(this);
			}
			override close(): void {
				open.delete(this);
				super.close();
			}
		};
		Object.assign(window, { openStreams: () => open.size });
	});
	const openStreams = (): Promise<number> =>
		page.evaluate(() => (window as unknown as { openStreams: () => number }).openStreams());
	// Headless Chromium never hides a page, so the test sets the state and sends the event.
	const show = (state: DocumentVisibilityState): Promise<void> =>
		page.evaluate((s) => {
			Object.defineProperty(document, 'visibilityState', { value: s, configurable: true });
			document.dispatchEvent(new Event('visibilitychange'));
		}, state);

	await openFixture(page, network, 'off');
	await expect(page.getByText('Connection: Online')).toBeVisible();
	expect(await openStreams()).toBe(1);
	await show('hidden');
	expect(await openStreams()).toBe(0);
	await show('visible');
	expect(await openStreams()).toBe(1);
	await expect(page.getByText('Connection: Online')).toBeVisible();
});
