import { createHash } from 'node:crypto';
import { describe, expect, test } from 'vitest';
import { securityHeaders } from './csp';

const hash = (s: string): string => createHash('sha256').update(s).digest('base64');

describe('securityHeaders', () => {
	test('hashes the inline script and style', () => {
		const html = '<html><head><script type="module">run()</script><style>p{}</style></head></html>';
		const csp = securityHeaders(html)['Content-Security-Policy'];
		expect(csp).toContain(`script-src 'sha256-${hash('run()')}';`);
		expect(csp).toContain(`style-src 'sha256-${hash('p{}')}';`);
		expect(csp).toContain("default-src 'none'");
		expect(csp).toContain("frame-ancestors 'none'");
		expect(csp).toContain("require-trusted-types-for 'script'; trusted-types svelte-trusted-html");
		expect(csp).toContain("connect-src 'self' https://api.github.com");
	});

	test('a page with a style attribute fails', () => {
		expect(() => securityHeaders('<p style="color:red">x</p>')).toThrow(/style attribute/);
	});

	test('a page with an external script fails', () => {
		expect(() => securityHeaders('<script src="/a.js"></script>')).toThrow(/external script/);
	});

	test('the other headers', () => {
		expect(securityHeaders('<p>x</p>')).toMatchObject({
			'X-Content-Type-Options': 'nosniff',
			'Referrer-Policy': 'no-referrer',
			'Permissions-Policy': 'camera=(), microphone=(), geolocation=()'
		});
	});
});
