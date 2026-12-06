<script lang="ts">
	import Banners from '../components/Banners.svelte';
	import ChartCard from '../components/ChartCard.svelte';
	import FilterCard from '../components/FilterCard.svelte';
	import ReadSignIn from '../components/ReadSignIn.svelte';
	import ModeCard from '../components/ModeCard.svelte';
	import StatusCard from '../components/StatusCard.svelte';
	import { getLive } from '../lib/context';
	import { loadDisplayUnit } from '../lib/unit.svelte';
	import { t } from '../lib/i18n';
	import type { LiveSnapshot } from '../lib/live';

	import { sectionHref } from '../lib/route';

	// `setup`: the setup access point serves the page (network_mode "ap"): the setup steps
	// come first (F7).
	let { snap, setup = false }: { snap: LiveSnapshot; setup?: boolean } = $props();
	/** The values are old: no event for 10 s, or the last request failed. */
	const stale = $derived(
		snap.connection.kind !== 'online' && snap.connection.kind !== 'connecting'
	);

	// The reads need a session (read_auth of C9): the poll got 403 auth_failed.
	const live = getLive();
	// After the read sign-in, the form goes away with the focus in it: the focus goes to the
	// heading of the place, not to <body>.
	let title: HTMLElement | undefined = $state();
	let signInShown = false;
	$effect(() => {
		const shown = snap.connection.kind === 'sign_in';
		if (signInShown && !shown && document.activeElement === document.body) title?.focus();
		signInShown = shown;
	});
</script>

<h2 id="dashboard-title" class="visually-hidden" tabindex="-1" bind:this={title}>
	{t('place.dashboard')}
</h2>
{#if setup}
	<section class="card setup" aria-labelledby="setup-title">
		<h2 id="setup-title">{t('setup.title')}</h2>
		<p>{t('setup.intro')}</p>
		<ol>
			<li><a href={sectionHref('security')}>{t('setup.token')}</a>. {t('setup.token_text')}</li>
			<li><a href={sectionHref('network')}>{t('setup.wifi')}</a>. {t('setup.wifi_text')}</li>
			<li>
				<a href={sectionHref('network', 'services')}>{t('setup.printer')}</a>. {t(
					'setup.printer_text'
				)}
			</li>
		</ol>
	</section>
{/if}
{#if snap.connection.kind === 'sign_in'}
	<ReadSignIn
		locked={snap.pollError === 'auth_locked'}
		ondone={() => {
			live.retryNow();
			loadDisplayUnit();
		}}
	/>
{/if}
{#if snap.doc !== null && snap.receivedAt !== null}
	<Banners doc={snap.doc} {stale} connection={snap.connection} receivedAt={snap.receivedAt} />
	<div class="columns">
		<StatusCard doc={snap.doc} receivedAt={snap.receivedAt} {stale} />
		<ModeCard doc={snap.doc} {stale} />
		<ChartCard doc={snap.doc} samples={snap.samples} />
		<FilterCard doc={snap.doc} {stale} />
	</div>
{:else if snap.connection.kind === 'offline'}
	<p role="alert" class="card">{t('state.load_failed')}</p>
{:else if snap.connection.kind === 'connecting'}
	<p role="status" class="card">{t('state.loading')}</p>
{/if}

<style>
	.setup {
		display: grid;
		gap: 0.75rem;
	}

	.setup ol {
		display: grid;
		gap: 0.5rem;
		margin: 0;
		padding-left: 1.5rem;
	}

	.setup a {
		display: inline-block;
		min-height: 1.5rem;
		font-weight: 600;
	}

	/* minmax(0, 1fr) as in main (App.svelte): large text wraps in the column. */
	.columns {
		display: grid;
		grid-template-columns: minmax(0, 1fr);
		gap: 1rem;
		align-items: start;
	}

	@media (min-width: 56rem) {
		.columns {
			grid-template-columns: minmax(0, 1fr) minmax(0, 1fr);
		}
	}
</style>
