// The security headers of B5: the preview server sends dist/headers.json with the page, as the
// firmware does (B7). The auto fixture cspViolations fails each test with a violation.
import { createHash } from 'node:crypto';
import { expect, test } from './fixtures';

const CSP = 'content-security-policy';

test('the page has the security headers', async ({ page }) => {
	const response = await page.goto('/');
	const headers = response?.headers() ?? {};
	expect(headers[CSP]).toMatch(/^default-src 'none'; script-src 'sha256-[A-Za-z0-9+/]+=*'/);
	expect(headers[CSP]).toContain("frame-ancestors 'none'");
	expect(headers['x-content-type-options']).toBe('nosniff');
	expect(headers['referrer-policy']).toBe('no-referrer');
	expect(headers['permissions-policy']).toBe('camera=(), microphone=(), geolocation=()');
	await expect(page.getByRole('heading', { level: 1 })).toBeVisible();
});

test('a wrong script hash blocks the script', async ({ page, cspViolations }) => {
	const wrong = `'sha256-${createHash('sha256').update('other').digest('base64')}'`;
	await page.route('/', async (route) => {
		const response = await route.fetch();
		const csp = response.headers()[CSP] ?? '';
		await route.fulfill({
			response,
			headers: {
				...response.headers(),
				[CSP]: csp.replace(/script-src [^;]+/, `script-src ${wrong}`)
			}
		});
	});
	await page.goto('/');
	await expect.poll(() => cspViolations.length).toBeGreaterThan(0);
	expect(cspViolations[0]).toMatch(/^script-src-elem inline/);
	await expect(page.getByRole('heading')).toHaveCount(0);
	cspViolations.length = 0;
});

test('a changed script with the old hash is blocked', async ({ page, cspViolations }) => {
	await page.route('/', async (route) => {
		const response = await route.fetch();
		const body = (await response.text()).replace('</script>', ';</script>');
		await route.fulfill({ response, body });
	});
	await page.goto('/');
	await expect.poll(() => cspViolations.length).toBeGreaterThan(0);
	await expect(page.getByRole('heading')).toHaveCount(0);
	cspViolations.length = 0;
});

test('Trusted Types block HTML from a string', async ({ page, cspViolations }) => {
	await page.goto('/');
	await expect(page.getByRole('heading', { level: 1 })).toBeVisible();
	const result = await page.evaluate(() => {
		try {
			document.body.innerHTML = '<b>x</b>';
			return 'set';
		} catch (e) {
			return e instanceof TypeError ? 'TypeError' : 'other';
		}
	});
	expect(result).toBe('TypeError');
	await expect.poll(() => cspViolations.length).toBeGreaterThan(0);
	expect(cspViolations[0]).toMatch(/^require-trusted-types-for/);
	cspViolations.length = 0;
});
