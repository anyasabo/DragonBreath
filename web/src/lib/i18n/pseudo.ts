// Pseudo-localization (D14, T1): the proof that each text of the page comes from the catalog
// and that a longer translation fits. The build mode `pseudo` (scripts/pseudo.ts) gives the
// page this catalog in place of `en`. Each text gets accents, 40 % more length and brackets.
// e2e/pseudo.spec.ts then finds each text without brackets. The page never loads this file.
import type { Message, PluralMessage } from './en';

export const OPEN = '⟦';
export const CLOSE = '⟧';

const ACCENTS: Record<string, string> = {
	a: 'á', b: 'ƀ', c: 'ç', d: 'ð', e: 'é', f: 'ƒ', g: 'ĝ', h: 'ĥ', i: 'î', j: 'ĵ', k: 'ķ', l: 'ļ', m: 'ɱ',
	n: 'ñ', o: 'ö', p: 'þ', q: 'ǫ', r: 'ŕ', s: 'š', t: 'ţ', u: 'û', v: 'ṽ', w: 'ŵ', x: 'ẋ', y: 'ý', z: 'ž'
}; // prettier-ignore

/** The words that make a text longer, as a translation does (German is often 30 % longer). */
const FILLER = 'ļöŕéɱ îþšûɱ ðöļöŕ šîţ áɱéţ çöñšéçţéţûŕ áðîþîšçîñĝ éļîţ ';

function accent(text: string): string {
	return text.replace(/[A-Za-z]/g, (c) => {
		const lower = ACCENTS[c.toLowerCase()] ?? c;
		return c === c.toLowerCase() ? lower : lower.toUpperCase();
	});
}

/** The pseudo text of a message text. The names of the values ({name}) stay. */
export function pseudoText(text: string): string {
	if (text === '') return text;
	const parts = text.split(/(\{\w+\})/);
	const body = parts.map((p, i) => (i % 2 === 1 ? p : accent(p))).join('');
	const visible = parts.filter((_, i) => i % 2 === 0).join('').length;
	const extra = Math.ceil(visible * 0.4);
	const filler = FILLER.repeat(Math.ceil(extra / FILLER.length) + 1).slice(0, extra);
	return `${OPEN}${body} ${filler.trimEnd()}${CLOSE}`;
}

function pseudoMessage(message: Message): Message {
	if (typeof message === 'string') return pseudoText(message);
	const forms: Record<string, string> = {};
	for (const [form, text] of Object.entries(message) as [string, string][]) {
		forms[form] = pseudoText(text);
	}
	return forms as unknown as PluralMessage;
}

/** The pseudo catalog: the same keys, each text converted. */
export function pseudoCatalog<T extends Record<string, Message>>(catalog: T): T {
	const out: Record<string, Message> = {};
	for (const [key, message] of Object.entries(catalog)) out[key] = pseudoMessage(message);
	return out as T;
}

/**
 * The words of a page text that are outside the brackets: a text that is not in the catalog.
 * `allowed`: the words of the device data (a network name, a version). `parts`: the texts of
 * Intl (a unit, "AM"), which are removed first.
 */
export function rawWords(
	text: string,
	allowed: ReadonlySet<string>,
	parts: readonly string[]
): string[] {
	let rest = text;
	// A message in a message: remove the inner brackets first.
	for (let before = ''; before !== rest;) {
		before = rest;
		rest = rest.replace(new RegExp(`${OPEN}[^${OPEN}${CLOSE}]*${CLOSE}`, 'gu'), ' ');
	}
	for (const part of parts) rest = rest.split(part).join(' ');
	const words = rest.match(/\p{L}[\p{L}\p{N}._-]*/gu) ?? [];
	return words.filter((w) => !allowed.has(w));
}
