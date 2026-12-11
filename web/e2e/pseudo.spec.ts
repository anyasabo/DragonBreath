// T1: the pseudo build (dist-pseudo/, `npm run build:pseudo`). Each text of the catalog has
// accents, 40 % more length and the brackets ⟦ ⟧ (src/lib/i18n/pseudo.ts). A text without the
// brackets is not in the catalog. At 320 px, no text is clipped and the page does not scroll
// sideways.
import type { Page } from '@playwright/test';
import type { FixtureName, MockOptions } from '../src/mocks/handlers';
import { en, type Message } from '../src/lib/i18n/en';
import type { MessageKey } from '../src/lib/i18n/index';
import { pseudoText, rawWords } from '../src/lib/i18n/pseudo';
import { DRY_PRESETS } from '../src/lib/presets';
import { provisioning } from '../src/mocks/provisioning';
import zones from '../../api/fixtures/zones/default.json' with { type: 'json' };
import { expect, openFixture, test } from './fixtures';

/** The text of a key in the pseudo build. */
const p = (key: MessageKey): string => {
	const m = en[key] as Message;
	return pseudoText(typeof m === 'string' ? m : m.other);
};

/** The texts that Intl makes (en-US): units, the clock and the names of the months. */
const MONTHS = Array.from({ length: 12 }, (_, m) =>
	new Intl.DateTimeFormat('en-US', { month: 'short' }).format(new Date(2026, m, 1))
);
const INTL = ['°C', '°F', 'AM', 'PM', 'hr', 'min', 'sec', ...MONTHS];

/**
 * The words that are not text of the catalog: the filament names of the Dry presets (the same
 * in each language, src/lib/presets.ts) and the device data of the fixtures.
 */
const DATA = new Set<string>([
	...DRY_PRESETS.map((preset) => preset.name),
	...zones.zones.map((zone) => zone.name),
	...provisioning(false).networks.map((network) => network.ssid)
]);

/** The texts of the page that a person sees or hears. */
async function pageTexts(page: Page): Promise<string[]> {
	return page.evaluate(() => {
		const out: string[] = [];
		// An element with its own lang has text of the device in English (D37), not of the catalog.
		const skip = '[hidden], script, style, body [lang]';
		const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
		for (let n = walker.nextNode(); n !== null; n = walker.nextNode()) {
			const parent = n.parentElement;
			const text = n.textContent?.trim() ?? '';
			if (parent === null || text === '' || parent.closest(skip) !== null) continue;
			out.push(text);
		}
		for (const el of document.querySelectorAll('[aria-label], [title], [placeholder], [alt]')) {
			if (el.closest(skip) !== null) continue;
			for (const a of ['aria-label', 'title', 'placeholder', 'alt']) {
				const v = el.getAttribute(a);
				if (v !== null && v.trim() !== '') out.push(v);
			}
		}
		return out;
	});
}

/** The elements that clip their text, and the sideways scroll of the page. */
async function clipped(page: Page): Promise<string[]> {
	return page.evaluate(() => {
		const out: string[] = [];
		const root = document.documentElement;
		if (root.scrollWidth > root.clientWidth) {
			out.push(`page scrolls ${String(root.scrollWidth - root.clientWidth)} px sideways`);
		}
		for (const el of document.querySelectorAll<HTMLElement>('body *')) {
			if (el.closest('[hidden], svg') !== null || el.matches('input, select, textarea')) continue;
			if (el.classList.contains('visually-hidden')) continue;
			// Clipped: a hidden overflow, or a sideways scroll in a box. A box that scrolls up and
			// down (a long dialog on a small phone) keeps its text reachable.
			const style = getComputedStyle(el);
			const hidden = (v: string): boolean => v === 'hidden' || v === 'clip';
			const wide = el.scrollWidth > el.clientWidth + 1;
			const tall = el.scrollHeight > el.clientHeight + 1;
			const cut = (wide && style.overflowX !== 'visible') || (tall && hidden(style.overflowY));
			if (cut && el.clientWidth > 0) {
				out.push(`${el.tagName} "${el.textContent.trim().slice(0, 40)}"`);
			}
		}
		return out;
	});
}

async function checkPage(page: Page, name: string): Promise<void> {
	await test.step(name, async () => {
		const raw = (await pageTexts(page)).flatMap((text) =>
			rawWords(text, DATA, INTL).map((w) => `${w} (in "${text.slice(0, 60)}")`)
		);
		expect(raw, `text that is not in the catalog: ${name}`).toEqual([]);
		expect(await clipped(page), `clipped text at 320 px: ${name}`).toEqual([]);
	});
}

const FIXTURES: { fixture: FixtureName; options?: MockOptions }[] = [
	{ fixture: 'off' },
	{ fixture: 'off_klipper' },
	{ fixture: 'off_printing' },
	{ fixture: 'auto_armed' },
	{ fixture: 'auto_heating' },
	{ fixture: 'manual' },
	{ fixture: 'manual_over_auto' },
	{ fixture: 'dry' },
	{ fixture: 'fault' },
	{ fixture: 'inhibited' },
	{ fixture: 'first_heat_wrong_roles' },
	{ fixture: 'restarted' },
	{ fixture: 'setup_ap' },
	{ fixture: 'off', options: { token: 'secret' } }
];

test.use({ viewport: { width: 320, height: 640 } });

test('the dashboard of each fixture', async ({ page, network }) => {
	test.slow();
	for (const { fixture, options } of FIXTURES) {
		await openFixture(page, network, fixture, options);
		await expect(page.getByRole('heading', { level: 1 })).toHaveText(p('app.title'));
		await checkPage(page, fixture);
	}
});

test('the panels of the modes, the dialogs and the sign-in of a command', async ({
	page,
	network
}) => {
	await openFixture(page, network, 'manual', { token: 'secret' });
	for (const mode of ['mode.auto', 'mode.dry', 'mode.heat'] as const) {
		await page.getByRole('tab', { name: new RegExp(`^${p(mode)}`) }).click();
		await checkPage(page, mode);
	}
	await page.getByRole('button', { name: p('manual.start') }).click();
	const start = page.getByRole('dialog');
	await expect(start).toBeVisible();
	await checkPage(page, 'the start dialog');
	await start.getByRole('button', { name: p('manual.start') }).click();
	await expect(page.locator('input[type=password]').first()).toBeVisible();
	await checkPage(page, 'the sign-in of a command');

	await page.goto('/#/settings/device');
	await page.getByRole('button', { name: p('device.factory_reset') }).click();
	const reset = page.getByRole('dialog');
	await reset.getByRole('button', { name: p('device.factory_reset') }).click();
	const wordError = p('confirm.word_error').split('{word}')[0] ?? '';
	await expect(reset.getByText(wordError)).toBeVisible();
	await checkPage(page, 'the factory reset dialog with an error');
});

test('the list of Settings and each section', async ({ page, network }) => {
	test.slow();
	await openFixture(page, network, 'off_klipper');
	for (const hash of ['', 'heating', 'sensors', 'network', 'security', 'device', 'log']) {
		await page.goto(`/#/settings${hash === '' ? '' : `/${hash}`}`);
		await expect(page.getByRole('heading', { level: 2 }).first()).toBeVisible();
		await expect(page.getByText(p('settings.loading'))).toHaveCount(0);
		if (hash === 'log') {
			await page.getByRole('button', { name: p('log.show') }).click();
			await expect(page.getByRole('table')).toBeVisible();
		}
		await checkPage(page, `settings ${hash}`);
	}
});
