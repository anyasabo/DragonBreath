// The redaction of captured API documents (scripts/capture-fixtures.mjs).

/** The placeholders of the fields that identify a device or a network. */
export const PLACEHOLDERS = {
	device_id: 'dragonbreath-000000',
	boot_id: '00000000000000000000000000000000',
	ssid: 'example-ssid'
};

/**
 * A copy of the document with each field of PLACEHOLDERS replaced, at each depth.
 * @param {unknown} doc
 * @returns {unknown}
 */
export function redact(doc) {
	if (Array.isArray(doc)) return doc.map(redact);
	if (doc === null || typeof doc !== 'object') return doc;
	/** @type {Record<string, unknown>} */
	const out = {};
	for (const [key, value] of Object.entries(doc)) {
		out[key] =
			Object.hasOwn(PLACEHOLDERS, key) && typeof value === 'string'
				? PLACEHOLDERS[/** @type {keyof typeof PLACEHOLDERS} */ (key)]
				: redact(value);
	}
	return out;
}
