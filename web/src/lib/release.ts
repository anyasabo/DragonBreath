// The release check of F6 (D10): at most once a day, the page asks GitHub for the latest
// release of `info.update.repo`. The time and the answer stay in local storage, so a second
// load within a day shows the stored answer and sends no request.

export const RELEASE_KEY = 'dragonbreath.release';
export const DAY_MS = 24 * 60 * 60 * 1000;

/** The fields of a GitHub release that the page uses. Each one is text. */
export interface Release {
	tag: string;
	name: string;
	notes: string;
	url: string | null;
}

export interface StoredCheck {
	/** The repository of the check: a change of the repository needs a new check. */
	repo: string;
	at: number;
	release: Release;
}

type Semver = [number, number, number];

/** "v1.2.3" or "1.2.3" to [1, 2, 3]. Anything else, also a pre-release, is null. */
export function parseVersion(text: string): Semver | null {
	const m = /^v?(\d+)\.(\d+)\.(\d+)$/.exec(text.trim());
	if (m === null) return null;
	return [Number(m[1]), Number(m[2]), Number(m[3])];
}

/** True if `latest` is a higher version than `current`. Null if one is not a version. */
export function isNewer(latest: string, current: string): boolean | null {
	const a = parseVersion(latest);
	const b = parseVersion(current);
	if (a === null || b === null) return null;
	for (let i = 0; i < 3; i++) {
		const d = (a[i] ?? 0) - (b[i] ?? 0);
		if (d !== 0) return d > 0;
	}
	return false;
}

/** A repository name `owner/name`, so that the URL of the request has no other path. */
export function validRepo(repo: string): boolean {
	return /^[\w.-]+\/[\w.-]+$/.test(repo);
}

export function releaseUrl(repo: string): string {
	return `https://api.github.com/repos/${repo}/releases/latest`;
}

/** The fields of a GitHub response, or null if it is not a release. */
export function toRelease(json: unknown): Release | null {
	if (typeof json !== 'object' || json === null) return null;
	const r = json as Record<string, unknown>;
	if (typeof r.tag_name !== 'string') return null;
	const url =
		typeof r.html_url === 'string' && r.html_url.startsWith('https://github.com/')
			? r.html_url
			: null;
	return {
		tag: r.tag_name,
		name: typeof r.name === 'string' && r.name !== '' ? r.name : r.tag_name,
		notes: typeof r.body === 'string' ? r.body : '',
		url
	};
}

/** The stored check if it is for this repository and less than a day old, else null. */
export function storedCheck(
	storage: Pick<Storage, 'getItem'> | undefined,
	repo: string,
	now: number
): StoredCheck | null {
	try {
		const raw = storage?.getItem(RELEASE_KEY);
		if (raw === null || raw === undefined) return null;
		const v = JSON.parse(raw) as Partial<StoredCheck>;
		if (v.repo !== repo || typeof v.at !== 'number' || now - v.at >= DAY_MS || v.at > now) {
			return null;
		}
		const release = toRelease({
			tag_name: v.release?.tag,
			name: v.release?.name,
			body: v.release?.notes,
			html_url: v.release?.url
		});
		return release === null ? null : { repo, at: v.at, release };
	} catch {
		return null;
	}
}

export function storeCheck(
	storage: Pick<Storage, 'setItem'> | undefined,
	check: StoredCheck
): void {
	try {
		storage?.setItem(RELEASE_KEY, JSON.stringify(check));
	} catch {
		// Storage can be blocked: the next load asks again.
	}
}
