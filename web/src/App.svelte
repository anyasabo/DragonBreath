<script lang="ts">
	import { tick } from 'svelte';
	import { get, type Schemas } from './api/client';
	import ConnectionStatus from './components/ConnectionStatus.svelte';
	import type { Connection } from './lib/connection';
	import { t } from './lib/i18n';
	import { PLACE_HREF, placeOf, type Place } from './lib/route';
	import Dashboard from './places/Dashboard.svelte';
	import Settings from './places/Settings.svelte';
	import './styles/tokens.css';
	import './styles/base.css';

	// B3: one GET of the state. S2 replaces it with the event stream and the stale check.
	let doc: Schemas['State'] | null = $state(null);
	let failed = $state(false);
	const connection: Connection = $derived(
		doc !== null
			? { kind: 'online' }
			: failed
				? { kind: 'offline', since: null }
				: { kind: 'connecting' }
	);

	async function load(): Promise<void> {
		const r = await get('/api/v3/state');
		if (r.ok) doc = r.data;
		else failed = true;
	}
	void load();

	let place: Place = $state(placeOf(location.hash));

	// After a change of the place, the focus goes to the heading of the new place, so that a
	// screen reader tells it.
	async function onHashChange(): Promise<void> {
		place = placeOf(location.hash);
		await tick();
		document.getElementById(`${place}-title`)?.focus();
	}
</script>

<svelte:window onhashchange={() => void onHashChange()} />

<header>
	<div class="bar">
		<h1>{t('app.title')}</h1>
		<nav aria-label={t('nav.label')}>
			<a href={PLACE_HREF.dashboard} aria-current={place === 'dashboard' ? 'page' : undefined}>
				{t('place.dashboard')}
			</a>
			<a href={PLACE_HREF.settings} aria-current={place === 'settings' ? 'page' : undefined}>
				{t('place.settings')}
			</a>
		</nav>
		<ConnectionStatus {connection} />
	</div>
</header>

<main>
	{#if place === 'settings'}
		<Settings />
	{:else}
		<Dashboard {doc} {failed} />
	{/if}
</main>

<style>
	header {
		background: var(--surface);
		border-bottom: 1px solid var(--border);
	}

	.bar,
	main {
		max-width: 60rem;
		margin: 0 auto;
		padding: 0.75rem 1rem;
	}

	.bar {
		display: flex;
		flex-wrap: wrap;
		align-items: center;
		gap: 0.25rem 1.5rem;
	}

	h1 {
		font-size: 1.25rem;
	}

	main {
		display: grid;
		gap: 1rem;
		padding-bottom: 2rem;
	}

	nav {
		display: flex;
		gap: 0.5rem;
	}

	nav a {
		display: flex;
		align-items: center;
		justify-content: center;
		min-height: 2.75rem;
		padding: 0 0.75rem;
		border-radius: 0.375rem;
		color: var(--text);
		text-decoration: none;
	}

	/* The current place: bold text and an underline, not color alone. */
	nav a[aria-current='page'] {
		font-weight: 700;
		text-decoration: underline;
		text-decoration-thickness: 3px;
		text-underline-offset: 0.4rem;
		text-decoration-color: var(--accent);
	}

	/* A wide screen: the places are in the top bar, before the connection state. */
	@media (min-width: 40rem) {
		nav {
			order: 1;
		}

		.bar > :global(.connection) {
			order: 2;
			margin-left: auto;
		}
	}

	/* A phone: the places are in a bar at the bottom, in reach of the thumb. */
	@media (max-width: 39.99rem) {
		nav {
			position: fixed;
			inset: auto 0 0 0;
			z-index: 1;
			padding: 0.25rem 0.5rem;
			background: var(--surface);
			border-top: 1px solid var(--border);
		}

		nav a {
			flex: 1;
		}

		main {
			padding-bottom: 5rem;
		}

		.bar {
			justify-content: space-between;
		}
	}
</style>
