// The entry of the dev server (npm run dev): the MSW worker answers the API with the fixture
// of ?fixture=NAME (default off), then the app starts. vite.config.ts uses this entry only
// for `vite dev`, so the built file has no mock.
import { network } from 'virtual:msw';
import { createHandlers, FIXTURE_NAMES, isFixtureName } from './handlers';

const name = new URLSearchParams(location.search).get('fixture') ?? 'off';
if (!isFixtureName(name)) {
	throw new Error(`Unknown fixture "${name}". The fixtures: ${FIXTURE_NAMES.join(', ')}`);
}
network.configure({ handlers: createHandlers(name, 'live') });
await network.enable();
await import('../main');
