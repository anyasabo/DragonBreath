// The English message catalog: all user text of the UI (CLAUDE.md). A value is a text with
// named values in braces ({count}), or the plural forms of Intl.PluralRules for {count}.
// A key that no code uses fails src/lib/i18n/catalog.test.ts.
export const en = {
	'app.title': 'DragonBreath'
} as const satisfies Record<string, Message>;

export type Message = string | PluralMessage;

export interface PluralMessage {
	readonly one: string;
	readonly other: string;
	readonly zero?: string;
	readonly two?: string;
	readonly few?: string;
	readonly many?: string;
}
