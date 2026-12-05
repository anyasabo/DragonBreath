// The security headers of the UI (roadmap B5). The build writes dist/headers.json with the
// SHA-256 of the inline script and style of dist/index.html. The firmware sends these headers
// with the page (B7), and the preview server of the Playwright tests sends the same file.
import { createHash } from 'node:crypto';
import { readFile } from 'node:fs/promises';
import { join } from 'node:path';
import type { Plugin } from 'vite';

export const HEADERS_FILE = 'headers.json';

// connect-src: the page itself, and the release check of F6 (GitHub API).
const CONNECT_SRC = "'self' https://api.github.com";

function sha256(text: string): string {
	return `'sha256-${createHash('sha256').update(text, 'utf8').digest('base64')}'`;
}

function contents(html: string, tag: 'script' | 'style'): string[] {
	const re = new RegExp(`<${tag}\\b[^>]*>([\\s\\S]*?)</${tag}>`, 'g');
	return [...html.matchAll(re)].map((m) => m[1] ?? '');
}

/**
 * The headers of the page. It throws if the page has a style attribute or an external
 * script: a hash does not allow them.
 */
export function securityHeaders(html: string): Record<string, string> {
	if (/<[^>]+\sstyle\s*=/i.test(html)) {
		throw new Error('index.html has a style attribute: the CSP hash does not allow it');
	}
	if (/<script\b[^>]*\ssrc\s*=/i.test(html)) {
		throw new Error('index.html has an external script: the build must inline it');
	}
	const scripts = contents(html, 'script').map(sha256);
	const styles = contents(html, 'style').map(sha256);
	const csp = [
		"default-src 'none'",
		`script-src ${scripts.length > 0 ? scripts.join(' ') : "'none'"}`,
		`style-src ${styles.length > 0 ? styles.join(' ') : "'none'"}`,
		"img-src 'self' data:",
		`connect-src ${CONNECT_SRC}`,
		"base-uri 'none'",
		"form-action 'self'",
		"frame-ancestors 'none'",
		// Svelte sets HTML templates through its Trusted Types policy (svelte-trusted-html,
		// node_modules/svelte/src/internal/client/dom/reconciler.js). No other code can set HTML
		// from a string. e2e/csp.spec.ts shows no violation with these two directives.
		"require-trusted-types-for 'script'",
		'trusted-types svelte-trusted-html'
	].join('; ');
	return {
		'Content-Security-Policy': csp,
		'X-Content-Type-Options': 'nosniff',
		'Referrer-Policy': 'no-referrer',
		'Permissions-Policy': 'camera=(), microphone=(), geolocation=()'
	};
}

/** Write dist/headers.json after the inline step, and send it with the page in `vite preview`. */
export function securityHeadersPlugin(): Plugin {
	return {
		name: 'dragonbreath-security-headers',
		enforce: 'post',
		// vite-plugin-singlefile inlines in its generateBundle with order post. This hook comes
		// after it, because the plugin list has it after viteSingleFile().
		generateBundle: {
			order: 'post',
			handler(_options, bundle) {
				const page = bundle['index.html'];
				if (page?.type !== 'asset' || typeof page.source !== 'string') {
					this.error('no index.html in the bundle');
				}
				this.emitFile({
					type: 'asset',
					fileName: HEADERS_FILE,
					source: JSON.stringify(securityHeaders(page.source), null, '\t') + '\n'
				});
			}
		},
		configurePreviewServer(server) {
			const file = join(server.config.root, server.config.build.outDir, HEADERS_FILE);
			server.middlewares.use((req, res, next) => {
				const path = (req.url ?? '').split('?')[0];
				if (path !== '/' && path !== '/index.html') {
					next();
					return;
				}
				readFile(file, 'utf8').then(
					(text) => {
						for (const [name, value] of Object.entries(
							JSON.parse(text) as Record<string, string>
						)) {
							res.setHeader(name, value);
						}
						next();
					},
					(err: unknown) => {
						next(err);
					}
				);
			});
		}
	};
}
