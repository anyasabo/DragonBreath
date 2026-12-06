// The check of web/PARITY.md (roadmap F9). Each row of the table has the columns Feature,
// Old route, New UI and Test. A row whose New UI starts with "Removed" names no test. Each
// other row names one or more tests as "`FILE.spec.ts` › TITLE", separated by "<br>".

const TEST = /^`([\w.-]+\.spec\.ts)` › (.+)$/;

/** The title of a test as it is in the source: in quotes of each kind. */
function hasTest(source: string, title: string): boolean {
	return ["'", '"', '`'].some((q) => source.includes(`${q}${title}${q}`));
}

/**
 * The problems of the table: a row that names a test that is not in `e2e` (file name to
 * source), a row that stays and names no test, or a test cell that the check cannot read.
 */
export function checkParity(markdown: string, e2e: Record<string, string>): string[] {
	const problems: string[] = [];
	const rows = markdown
		.split('\n')
		.filter((l) => l.startsWith('|'))
		.slice(2);
	for (const row of rows) {
		const cells = row
			.slice(1, row.endsWith('|') ? -1 : undefined)
			.split('|')
			.map((c) => c.trim());
		const [feature = '', , ui = '', test = ''] = cells;
		if (test === '') {
			if (!ui.startsWith('Removed'))
				problems.push(`${feature}: no test, and the row is not "Removed"`);
			continue;
		}
		for (const ref of test.split('<br>').map((r) => r.trim())) {
			const m = TEST.exec(ref);
			if (m === null) {
				problems.push(`${feature}: cannot read the test "${ref}"`);
				continue;
			}
			const [, file = '', title = ''] = m;
			const source = e2e[file];
			if (source === undefined) problems.push(`${feature}: no file ${file}`);
			else if (!hasTest(source, title)) problems.push(`${feature}: no test "${title}" in ${file}`);
		}
	}
	return problems;
}
