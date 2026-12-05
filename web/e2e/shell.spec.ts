import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';

// The WCAG 2.2 AA rules of axe (CLAUDE.md, priority 2). The gate is zero violations.
const WCAG_TAGS = ['wcag2a', 'wcag2aa', 'wcag21a', 'wcag21aa', 'wcag22aa'];

test('the shell has the heading and no axe violation', async ({ page }) => {
	await page.goto('/');
	await expect(page.getByRole('heading', { level: 1, name: 'DragonBreath' })).toBeVisible();
	const results = await new AxeBuilder({ page }).withTags(WCAG_TAGS).analyze();
	expect(results.violations).toEqual([]);
});
