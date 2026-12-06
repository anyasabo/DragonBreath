import { LOCALE } from '../locale';
import { en, type Message, type PluralMessage } from './en';

export type MessageKey = keyof typeof en;

/** The names of the {values} of a text. */
type Names<S> = S extends `${string}{${infer N}}${infer Rest}` ? N | Names<Rest> : never;

/** The names of the values of a message: a plural message always has {count}. */
type ValueNames<M> = M extends string
	? Names<M>
	: M extends PluralMessage
		? 'count' | Names<M[keyof M & string]>
		: never;

type Values<K extends MessageKey> = Record<ValueNames<(typeof en)[K]>, string | number>;

/** The arguments of t(): the values only if the message has named values. */
type Args<K extends MessageKey> = [ValueNames<(typeof en)[K]>] extends [never] ? [] : [Values<K>];

/** The keys of the messages with no named values. */
export type PlainKey = { [K in MessageKey]: Args<K> extends [] ? K : never }[MessageKey];

// The plural form belongs to the language of the text, which is English (D14). A number in a
// text has the format of the locale of the browser (T2).
const plurals = new Intl.PluralRules('en');
const numbers = new Intl.NumberFormat(LOCALE);

function fill(text: string, values: Record<string, string | number>): string {
	return text.replace(/\{(\w+)\}/g, (whole, name: string) => {
		const v = values[name];
		if (v === undefined) return whole;
		return typeof v === 'number' ? numbers.format(v) : v;
	});
}

function select(message: PluralMessage, count: number): string {
	const form = plurals.select(count);
	return message[form] ?? message.other;
}

/** The text of a key with its values. An unknown key or a missing value fails svelte-check. */
export function t<K extends MessageKey>(key: K, ...args: Args<K>): string {
	return formatMessage(en[key], args[0] ?? {});
}

/** A message with its values. A plural message selects its form with {count}. */
export function formatMessage(message: Message, values: Record<string, string | number>): string {
	if (typeof message === 'string') return fill(message, values);
	const count = values['count'];
	return fill(select(message, typeof count === 'number' ? count : Number.NaN), values);
}
