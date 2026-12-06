// The entry of the dev server (npm run dev): the MSW worker answers the API with the fixture
// of ?fixture=NAME (default off), then the app starts. vite.config.ts uses this entry only
// for `vite dev`, so the built file has no mock.
import { http, HttpResponse } from 'msw';
import { network } from 'virtual:msw';
import { createHandlers, FIXTURE_NAMES, isFixtureName } from './handlers';

const name = new URLSearchParams(location.search).get('fixture') ?? 'off';
if (!isFixtureName(name)) {
	throw new Error(`Unknown fixture "${name}". The fixtures: ${FIXTURE_NAMES.join(', ')}`);
}
// ?token=TOKEN: a control token is set. &read_auth=1: the reads also need the session.
const params = new URLSearchParams(location.search);
const token = params.get('token');
// The dev server never asks GitHub: the release check (F6) gets a fixed release. The
// Playwright tests answer GitHub in each test.
const github = http.get('https://api.github.com/repos/:owner/:repo/releases/latest', () =>
	HttpResponse.json({
		tag_name: 'v1.3.0',
		name: 'DragonBreath v1.3.0 (mock)',
		body: 'The release notes of the mock.',
		html_url: 'https://github.com/anyasabo/DragonBreath/releases/tag/v1.3.0'
	})
);
network.configure({
	handlers: [
		github,
		...createHandlers(
			name,
			'live',
			'',
			token === null ? {} : { token, readAuth: params.get('read_auth') === '1' }
		)
	]
});
await network.enable();
await import('../main');
