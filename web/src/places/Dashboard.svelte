<script lang="ts">
	import { t } from '../lib/i18n';
	import { ACTION_KEYS } from '../lib/labels';
	import type { LiveSnapshot } from '../lib/live';

	let { snap }: { snap: LiveSnapshot } = $props();
	const doc = $derived(snap.doc);
	/** The values are old: no event for 10 s, or the last request failed. */
	const stale = $derived(snap.connection.kind === 'stale' || snap.connection.kind === 'offline');
</script>

<h2 id="dashboard-title" class="visually-hidden" tabindex="-1">{t('place.dashboard')}</h2>
<section aria-labelledby="status-title" class="card">
	<h2 id="status-title">{t('status.title')}</h2>
	{#if doc !== null}
		{#if stale}
			<p class="last-known">{t('status.last_known')}</p>
		{/if}
		<dl>
			<dt>{t('status.action')}</dt>
			<dd>{t(ACTION_KEYS[doc.status.action])}</dd>
		</dl>
	{:else if snap.connection.kind === 'offline'}
		<p role="alert">{t('state.load_failed')}</p>
	{:else}
		<p role="status">{t('state.loading')}</p>
	{/if}
</section>

<style>
	.last-known {
		font-weight: 700;
	}
</style>
