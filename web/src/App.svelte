<script lang="ts">
	import { get, type Schemas } from './api/client';
	import { t } from './lib/i18n';
	import { ACTION_KEYS } from './lib/labels';

	// B3: one GET of the state. S2 replaces it with the event stream and the stale check.
	let doc: Schemas['State'] | null = $state(null);
	let failed = $state(false);

	async function load(): Promise<void> {
		const r = await get('/api/v3/state');
		if (r.ok) doc = r.data;
		else failed = true;
	}
	void load();
</script>

<main>
	<h1>{t('app.title')}</h1>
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
</main>
