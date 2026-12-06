// The locale for numbers, units and times (T2): the first language of the browser that Intl
// supports, else English. The text stays English: the catalog has one language (D14). The
// temperature unit is a device setting (D15), not a part of the locale.

/** The first locale of `languages` that Intl supports, else 'en'. */
export function pickLocale(languages: readonly string[]): string {
	for (const tag of languages) {
		try {
			if (Intl.NumberFormat.supportedLocalesOf(tag).length > 0) return tag;
		} catch {
			// An invalid tag (RangeError): try the next one.
		}
	}
	return 'en';
}

export const LOCALE = pickLocale(typeof navigator === 'undefined' ? [] : navigator.languages);
