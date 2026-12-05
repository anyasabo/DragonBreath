<script lang="ts">
	import type { Schemas } from '../api/client';
	import { t } from '../lib/i18n';
	import { ACTION_KEYS } from '../lib/labels';

	let { doc, failed }: { doc: Schemas['State'] | null; failed: boolean } = $props();
</script>

<h2 id="dashboard-title" class="visually-hidden" tabindex="-1">{t('place.dashboard')}</h2>
<section aria-labelledby="status-title" class="card">
	<h2 id="status-title">{t('status.title')}</h2>
	{#if doc !== null}
		<dl>
			<dt>{t('status.action')}</dt>
			<dd>{t(ACTION_KEYS[doc.status.action])}</dd>
		</dl>
	{:else if failed}
		<p role="alert">{t('state.load_failed')}</p>
	{:else}
		<p role="status">{t('state.loading')}</p>
	{/if}
</section>
