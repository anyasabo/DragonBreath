<script lang="ts">
	import StatusCard from '../components/StatusCard.svelte';
	import { t } from '../lib/i18n';
	import type { LiveSnapshot } from '../lib/live';

	let { snap }: { snap: LiveSnapshot } = $props();
	/** The values are old: no event for 10 s, or the last request failed. */
	const stale = $derived(snap.connection.kind === 'stale' || snap.connection.kind === 'offline');
</script>

<h2 id="dashboard-title" class="visually-hidden" tabindex="-1">{t('place.dashboard')}</h2>
{#if snap.doc !== null && snap.receivedAt !== null}
	<StatusCard doc={snap.doc} receivedAt={snap.receivedAt} {stale} />
{:else if snap.connection.kind === 'offline'}
	<p role="alert" class="card">{t('state.load_failed')}</p>
{:else}
	<p role="status" class="card">{t('state.loading')}</p>
{/if}
