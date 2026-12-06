// The v1 portal routes of the setup (roadmap F7): GET /api/v1/provisioning and its product
// setup schema. OpenAPI gives `product_setup` no fixed shape (db_portal.c describe_product()
// builds it), so the page checks it here and shows only what it can read. The labels and
// the descriptions are English text of the device (D37).

export interface ProductField {
	key: string;
	label: string;
	type: 'text' | 'number' | 'password' | 'select';
	value: string;
	secret?: boolean;
	options?: { value: string; label: string }[];
}

export interface ProductSection {
	title: string;
	description?: string;
	fields: ProductField[];
	visible_when?: { field: string; value: string };
	discovery?: {
		scan: string;
		endpoint: string;
		list: string;
		label: string;
		fill: Record<string, string>;
	};
}

export interface ProductDoc {
	sections: ProductSection[];
}

const isObject = (v: unknown): v is Record<string, unknown> =>
	typeof v === 'object' && v !== null && !Array.isArray(v);
const isString = (v: unknown): v is string => typeof v === 'string';
const TYPES = new Set(['text', 'number', 'password', 'select']);

function toField(v: unknown): ProductField | null {
	if (!isObject(v) || !isString(v.key) || !isString(v.label) || !isString(v.value)) return null;
	if (!isString(v.type) || !TYPES.has(v.type)) return null;
	const field: ProductField = {
		key: v.key,
		label: v.label,
		type: v.type as ProductField['type'],
		value: v.value,
		secret: v.secret === true
	};
	if (field.type === 'select') {
		if (!Array.isArray(v.options)) return null;
		const options = v.options.filter(
			(o): o is { value: string; label: string } =>
				isObject(o) && isString(o.value) && isString(o.label)
		);
		if (options.length !== v.options.length) return null;
		field.options = options;
	}
	return field;
}

/**
 * The product setup schema, or null if a part of it has a shape that the page cannot read.
 * The page never shows a part of a form: a field that it drops cannot save.
 */
export function toProductDoc(v: unknown): ProductDoc | null {
	if (!isObject(v) || !Array.isArray(v.sections)) return null;
	const sections: ProductSection[] = [];
	for (const s of v.sections) {
		if (!isObject(s) || !isString(s.title) || !Array.isArray(s.fields)) return null;
		const fields = s.fields.map(toField);
		if (fields.some((f) => f === null)) return null;
		const section: ProductSection = { title: s.title, fields: fields as ProductField[] };
		if (isString(s.description)) section.description = s.description;
		const vw = s.visible_when;
		if (vw !== undefined) {
			if (!isObject(vw) || !isString(vw.field) || !isString(vw.value)) return null;
			section.visible_when = { field: vw.field, value: vw.value };
		}
		const d = s.discovery;
		if (d !== undefined) {
			if (
				!isObject(d) ||
				!isString(d.scan) ||
				!isString(d.endpoint) ||
				!isString(d.list) ||
				!isString(d.label) ||
				!isObject(d.fill) ||
				!Object.values(d.fill).every(isString)
			) {
				return null;
			}
			section.discovery = {
				scan: d.scan,
				endpoint: d.endpoint,
				list: d.list,
				label: d.label,
				fill: d.fill as Record<string, string>
			};
		}
		sections.push(section);
	}
	return { sections };
}

/** True if the section shows for these values (visible_when of describe_product()). */
export function sectionVisible(s: ProductSection, values: Record<string, string>): boolean {
	return s.visible_when === undefined || values[s.visible_when.field] === s.visible_when.value;
}

/** dc_wifi_password_valid(): blank, 8 to 63 characters, or a key of 64 hex digits. */
export function wifiPasswordValid(p: string): boolean {
	return p === '' || (p.length >= 8 && p.length <= 63) || /^[0-9a-fA-F]{64}$/.test(p);
}

/** dc_wifi_ssid_valid(): 1 to 32 bytes (UTF-8). */
export function ssidValid(s: string): boolean {
	const n = new TextEncoder().encode(s).length;
	return n >= 1 && n <= 32;
}
