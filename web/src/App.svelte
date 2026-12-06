<script lang="ts">
	import { tick } from 'svelte';
	import { get } from './api/client';
	import ConnectionStatus from './components/ConnectionStatus.svelte';
	import { t } from './lib/i18n';
	import { LiveState, type LiveSnapshot } from './lib/live';
	import { browserDeps } from './lib/live-browser';
	import { setLive } from './lib/context';
	import { loadDisplayUnit } from './lib/unit.svelte';
	import { PLACE_HREF, routeOf, type Route } from './lib/route';
	import Dashboard from './places/Dashboard.svelte';
	import Settings from './places/Settings.svelte';
	import './styles/tokens.css';
	import './styles/base.css';

	// The live state: the event stream, the stale check and the poll (S2).
	const live = new LiveState(browserDeps(), (next) => {
		snap = next;
	});
	let snap: LiveSnapshot = $state.raw(live.snapshot);
	setLive(live);
	live.start();
	loadDisplayUnit();

	// The setup access point serves the page: the Dashboard shows the setup steps first (F7).
	let setup = $state(false);
	void get('/api/v3/info').then((r) => {
		if (r.ok) setup = r.data.network_mode === 'ap';
	});

	let route: Route = $state(routeOf(location.hash));
	const place = $derived(route.place);

	// After a change of the place, the focus goes to the heading of the new place, so that a
	// screen reader tells it. A section of Settings puts the focus on its own heading (D40).
	async function onHashChange(): Promise<void> {
		route = routeOf(location.hash);
		if (route.section !== null) return;
		await tick();
		document.getElementById(`${route.place}-title`)?.focus();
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
			<!-- In a section of Settings, the side menu marks the page, and this link marks the place. -->
			<a
				href={PLACE_HREF.settings}
				aria-current={place !== 'settings' ? undefined : route.section === null ? 'page' : 'true'}
			>
				{t('place.settings')}
			</a>
		</nav>
		<ConnectionStatus connection={snap.connection} />
	</div>
</header>

<main>
	{#if place === 'settings'}
		<Settings doc={snap.doc} section={route.section} group={route.group} {setup} />
	{:else}
		<Dashboard {snap} {setup} />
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

	/* minmax(0, 1fr): the widest content (a long word in large text) does not make the column
	   wider than the screen. The content wraps in it (WCAG 1.4.4, 1.4.10). */
	main {
		display: grid;
		grid-template-columns: minmax(0, 1fr);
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
	nav a[aria-current] {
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

		/* Each place gets half of the bar. With large text, a long name breaks, and the bar
		   stays as wide as the screen (WCAG 1.4.4). */
		nav a {
			flex: 1;
			min-width: 0;
			padding: 0 0.25rem;
			overflow-wrap: anywhere;
			text-align: center;
		}

		main {
			padding-bottom: 5rem;
		}

		.bar {
			justify-content: space-between;
		}
	}
</style>
