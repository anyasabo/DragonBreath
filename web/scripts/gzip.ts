// The gzip file of the page (roadmap B7): the firmware embeds dist/index.html.gz. zlib writes
// no file name and a zero time in the gzip header, so the same page gives the same bytes.
import { constants, gzipSync } from 'node:zlib';
import type { Plugin } from 'vite';

export const GZIP_FILE = 'index.html.gz';

export function gzipPage(html: string): Buffer {
	return gzipSync(Buffer.from(html, 'utf8'), { level: constants.Z_BEST_COMPRESSION });
}

/** Write dist/index.html.gz after the inline step of vite-plugin-singlefile. */
export function gzipPagePlugin(): Plugin {
	return {
		name: 'dragonbreath-gzip-page',
		enforce: 'post',
		apply: 'build',
		generateBundle: {
			order: 'post',
			handler(_options, bundle) {
				const page = bundle['index.html'];
				if (page?.type !== 'asset' || typeof page.source !== 'string') {
					this.error('no index.html in the bundle');
				}
				this.emitFile({ type: 'asset', fileName: GZIP_FILE, source: gzipPage(page.source) });
			}
		}
	};
}
