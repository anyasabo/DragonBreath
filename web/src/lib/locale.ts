// The locale for numbers, units and times (T2, D42): English with the region of the first
// language of the browser, for example "en-DE" for "de-DE". The region sets the decimal mark
// and the clock ("48,9°C", "15:05"). The language stays English, because Intl also writes
// words ("hr", "sec", "Dec") into the English sentences of the catalog (D14). The temperature
// unit is a device setting (D15), not a part of the locale.

/** English with the region of the first valid tag of `languages`, else 'en'. */
export function pickLocale(languages: readonly string[]): string {
	for (const tag of languages) {
		let region: string | undefined;
		try {
			region = new Intl.Locale(tag).maximize().region;
		} catch {
			continue; // An invalid tag (RangeError): try the next one.
		}
		const locale = region === undefined ? 'en' : `en-${region}`;
		return Intl.NumberFormat.supportedLocalesOf(locale).length > 0 ? locale : 'en';
	}
	return 'en';
}

export const LOCALE = pickLocale(typeof navigator === 'undefined' ? [] : navigator.languages);
