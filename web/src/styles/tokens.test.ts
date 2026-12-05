// The contrast of the design tokens (roadmap S1, WCAG 2.2 AA): 4.5:1 for text, 3:1 for
// borders, focus rings and other parts of a control (1.4.3, 1.4.11). axe checks only the
// colors that a test page shows. This test checks each pair of tokens in both themes.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, test } from 'vitest';

const CSS = readFileSync(join(import.meta.dirname, 'tokens.css'), 'utf8');

/** The custom properties of the first `:root { ... }` block after `start`. */
function tokens(start: number): Map<string, string> {
	const open = CSS.indexOf(':root', start);
	const body = CSS.slice(CSS.indexOf('{', open) + 1, CSS.indexOf('}', open));
	const map = new Map<string, string>();
	for (const m of body.matchAll(/(--[\w-]+):\s*([^;]+);/g)) {
		map.set(m[1] ?? '', (m[2] ?? '').trim());
	}
	return map;
}

const DARK_MEDIA = '@media (prefers-color-scheme: dark)';
const THEMES = {
	light: tokens(0),
	dark: tokens(CSS.indexOf(DARK_MEDIA))
};

function channel(hex: string): number {
	const c = parseInt(hex, 16) / 255;
	return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
}

/** The relative luminance of WCAG 2.2 for #rrggbb. */
function luminance(color: string): number {
	const m = /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(color);
	if (m === null) throw new Error(`not a #rrggbb color: ${color}`);
	const [r, g, b] = [m[1], m[2], m[3]].map((h) => channel(h ?? ''));
	return 0.2126 * (r ?? 0) + 0.7152 * (g ?? 0) + 0.0722 * (b ?? 0);
}

export function contrast(a: string, b: string): number {
	const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x);
	return ((hi ?? 0) + 0.05) / ((lo ?? 0) + 0.05);
}

const TEXT = 4.5;
const NON_TEXT = 3;

/** [foreground, background, minimum]. Each background of a text token is in the list. */
const PAIRS: [string, string, number][] = [
	['--text', '--bg', TEXT],
	['--text', '--surface', TEXT],
	['--muted', '--bg', TEXT],
	['--muted', '--surface', TEXT],
	['--accent', '--bg', TEXT],
	['--accent', '--surface', TEXT],
	['--on-accent', '--accent', TEXT],
	['--danger', '--surface', TEXT],
	['--danger', '--danger-bg', TEXT],
	['--text', '--danger-bg', TEXT],
	['--text', '--notice-bg', TEXT],
	['--muted', '--notice-bg', TEXT],
	['--border', '--bg', NON_TEXT],
	['--border', '--surface', NON_TEXT],
	['--border', '--notice-bg', NON_TEXT],
	['--border', '--danger-bg', NON_TEXT],
	['--focus', '--bg', NON_TEXT],
	['--focus', '--surface', NON_TEXT],
	['--focus', '--notice-bg', NON_TEXT],
	['--focus', '--danger-bg', NON_TEXT],
	['--chart-chamber', '--surface', NON_TEXT],
	['--chart-target', '--surface', NON_TEXT]
];

describe('the design tokens', () => {
	test('the contrast function', () => {
		expect(contrast('#000000', '#ffffff')).toBeCloseTo(21, 5);
		expect(contrast('#767676', '#ffffff')).toBeCloseTo(4.54, 2);
	});

	test('both themes define the same tokens', () => {
		expect([...THEMES.dark.keys()].sort()).toEqual([...THEMES.light.keys()].sort());
	});

	for (const [theme, map] of Object.entries(THEMES)) {
		test.each(PAIRS)(`${theme}: %s on %s is at least %d:1`, (fg, bg, min) => {
			const a = map.get(fg);
			const b = map.get(bg);
			if (a === undefined || b === undefined) throw new Error(`${theme} has no ${fg} or ${bg}`);
			expect(contrast(a, b), `${fg} ${a} on ${bg} ${b}`).toBeGreaterThanOrEqual(min);
		});
	}
});
