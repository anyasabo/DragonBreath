import { describe, expect, it } from 'vitest';
import {
	DAY_MS,
	isNewer,
	parseVersion,
	RELEASE_KEY,
	storeCheck,
	storedCheck,
	toRelease,
	validRepo
} from './release';

function memory(): Pick<Storage, 'getItem' | 'setItem'> {
	const m = new Map<string, string>();
	return { getItem: (k) => m.get(k) ?? null, setItem: (k, v) => void m.set(k, v) };
}

describe('the release check', () => {
	it('compares versions as semver', () => {
		expect(parseVersion('v1.2.3')).toEqual([1, 2, 3]);
		expect(parseVersion('1.2.3-rc1')).toBeNull();
		expect(isNewer('v1.10.0', 'v1.9.9')).toBe(true);
		expect(isNewer('v1.2.3', '1.2.3')).toBe(false);
		expect(isNewer('v1.2.2', 'v1.2.3')).toBe(false);
		expect(isNewer('v2.0.0', '9fef603')).toBeNull();
	});

	it('accepts only a repository name', () => {
		expect(validRepo('anyasabo/DragonBreath')).toBe(true);
		expect(validRepo('a/b/../c')).toBe(false);
		expect(validRepo('a/b?x=1')).toBe(false);
	});

	it('keeps only text fields and a GitHub link', () => {
		expect(toRelease({ tag_name: 'v1', name: '', body: null, html_url: 'javascript:x' })).toEqual({
			tag: 'v1',
			name: 'v1',
			notes: '',
			url: null
		});
		expect(toRelease({ name: 'x' })).toBeNull();
	});

	it('uses a stored check for one day, for the same repository', () => {
		const s = memory();
		const release = { tag: 'v1.3.0', name: 'n', notes: '', url: null };
		storeCheck(s, { repo: 'a/b', at: 1000, release });
		expect(storedCheck(s, 'a/b', 1000 + DAY_MS - 1)?.release).toEqual(release);
		expect(storedCheck(s, 'a/b', 1000 + DAY_MS)).toBeNull();
		expect(storedCheck(s, 'a/c', 2000)).toBeNull();
		expect(storedCheck(s, 'a/b', 500)).toBeNull();
		s.setItem(RELEASE_KEY, '{bad json');
		expect(storedCheck(s, 'a/b', 2000)).toBeNull();
	});
});
