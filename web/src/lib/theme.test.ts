import { describe, expect, it } from 'vitest';
import { applyTheme, readTheme, THEME_KEY } from './theme';

function memory(): Storage {
	const m = new Map<string, string>();
	return {
		getItem: (k) => m.get(k) ?? null,
		setItem: (k, v) => m.set(k, v),
		removeItem: (k) => m.delete(k),
		clear: () => {
			m.clear();
		},
		key: () => null,
		get length() {
			return m.size;
		}
	};
}

function root(): { attrs: Map<string, string> } & Pick<
	HTMLElement,
	'setAttribute' | 'removeAttribute'
> {
	const attrs = new Map<string, string>();
	return {
		attrs,
		setAttribute: (k: string, v: string) => attrs.set(k, v),
		removeAttribute: (k: string) => attrs.delete(k)
	};
}

describe('the theme of this browser', () => {
	it('is "system" with no value, an unknown value or blocked storage', () => {
		expect(readTheme(undefined)).toBe('system');
		expect(readTheme(memory())).toBe('system');
		const s = memory();
		s.setItem(THEME_KEY, 'pink');
		expect(readTheme(s)).toBe('system');
		const blocked = {
			getItem: () => {
				throw new Error('SecurityError');
			}
		};
		expect(readTheme(blocked)).toBe('system');
	});

	it('sets data-theme and keeps the choice', () => {
		const s = memory();
		const r = root();
		applyTheme('dark', r, s);
		expect(r.attrs.get('data-theme')).toBe('dark');
		expect(readTheme(s)).toBe('dark');
		applyTheme('system', r, s);
		expect(r.attrs.has('data-theme')).toBe(false);
		expect(s.getItem(THEME_KEY)).toBeNull();
	});
});
