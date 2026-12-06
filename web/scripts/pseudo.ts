// The build mode `pseudo` (T1): `vite build --mode pseudo --outDir dist-pseudo`. The page then
// gets the pseudo catalog of src/lib/i18n/pseudo.ts in place of `en`. e2e/pseudo.spec.ts tests
// that build. The firmware embeds only dist/, which never has this catalog.
import { join } from 'node:path';
import type { Plugin } from 'vite';

// A file in src/, not a virtual module: the SBOM step (bundle-packages.ts) refuses code that
// is neither in src/ nor in a package of the lock.
const PSEUDO_EN = join(import.meta.dirname, '..', 'src', 'lib', 'i18n', 'pseudo-en.ts');

export function pseudoCatalogPlugin(): Plugin {
	return {
		name: 'dragonbreath-pseudo-catalog',
		// 'pre': without it, the resolver of Vite resolves the relative import first.
		enforce: 'pre',
		apply: (_config, env) => env.mode === 'pseudo',
		resolveId(source, importer) {
			const index = join('src', 'lib', 'i18n', 'index.ts');
			if (source === './en' && importer?.endsWith(index) === true) return PSEUDO_EN;
			return null;
		}
	};
}
