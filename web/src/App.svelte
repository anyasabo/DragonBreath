<script lang="ts">
	import { tick, untrack } from 'svelte';
	import { get } from './api/client';
	import ConfirmDialog from './components/ConfirmDialog.svelte';
	import ConnectionStatus from './components/ConnectionStatus.svelte';
	import SessionStatus from './components/SessionStatus.svelte';
	import SignInDialog from './components/SignInDialog.svelte';
	import { loadSession, session } from './lib/session.svelte';
	import { t } from './lib/i18n';
	import { LiveState, type LiveSnapshot } from './lib/live';
	import { browserDeps } from './lib/live-browser';
	import { setLive } from './lib/context';
	import { loadDisplayUnit } from './lib/unit.svelte';
	import { LOCALE } from './lib/locale';
	import { leavesSection, PLACE_HREF, routeOf, type Route } from './lib/route';
	import { unsavedGroups } from './lib/unsaved.svelte';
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
	live.setVisible(document.visibilityState === 'visible');
	live.start();
	loadDisplayUnit();

	// The sign-in state (review 4.2): at the start, and after each restart of the heater. The
	// sessions are in RAM, so a restart ends the session of this browser. If the read at the
	// start failed (the heater still starts), the first state document reads it again.
	void loadSession();
	let bootId: string | null = null;
	$effect(() => {
		const id = snap.doc?.boot_id ?? null;
		if (id === null || id === bootId) return;
		if (bootId !== null || untrack(() => session.doc) === null) void loadSession();
		bootId = id;
	});

	// A phone keeps the tab in the background for hours. A hidden page closes its event stream.
	// When it shows again, it opens the stream and reads the session again: another client can
	// have ended the session.
	function onVisibility(): void {
		const visible = document.visibilityState === 'visible';
		live.setVisible(visible);
		if (visible) void loadSession();
	}

	// The setup access point serves the page: the Dashboard shows the setup steps first (F7).
	let setup = $state(false);
	void get('/api/v3/info').then((r) => {
		if (r.ok) setup = r.data.network_mode === 'ap';
	});

	let route: Route = $state(routeOf(location.hash));
	/** The hash of `route`: the URL to restore after the back button and "Stay". */
	let shownHash = location.hash;
	const place = $derived(route.place);

	// D40: a navigation that leaves a section of Settings with an edit that is not saved asks
	// first. A link click (the side menu, the list, the places) stops before the URL changes.
	// The back button changes the URL first: the page shows the section again with
	// pushState, and "Discard" goes back once more. `allowed` is the hash that "Discard" lets
	// through.
	let askLeave: (() => Promise<boolean>) | undefined = $state();
	let leaveGroups = $state('');
	let asking = false;
	let allowed: string | null = null;
	const listFormat = new Intl.ListFormat(LOCALE, { type: 'conjunction' });

	/** Ask "Discard the changes in GROUP?". After "Stay", the focus goes back to `opener`. */
	async function confirmLeave(opener: Element | null): Promise<boolean> {
		if (askLeave === undefined) return false;
		leaveGroups = listFormat.format(unsavedGroups());
		asking = true;
		const ok = await askLeave();
		asking = false;
		if (!ok && opener instanceof HTMLElement) opener.focus();
		return ok;
	}

	function mustAsk(hash: string): boolean {
		return hash !== allowed && unsavedGroups().length > 0 && leavesSection(route, routeOf(hash));
	}

	function onLinkClick(e: MouseEvent): void {
		if (e.defaultPrevented || e.button !== 0 || e.metaKey || e.ctrlKey || e.shiftKey || e.altKey)
			return;
		const link = e.target instanceof Element ? e.target.closest('a[href^="#"]') : null;
		const href = link?.getAttribute('href') ?? null;
		if (href === null || !mustAsk(href)) return;
		e.preventDefault();
		if (asking) return;
		void confirmLeave(link).then((ok) => {
			if (!ok) return;
			allowed = href;
			location.hash = href;
		});
	}

	// After a change of the place, the focus goes to the heading of the new place, so that a
	// screen reader tells it. A section of Settings puts the focus on its own heading (D40).
	async function onHashChange(): Promise<void> {
		if (mustAsk(location.hash)) {
			const target = location.hash;
			// The back button or a typed URL: show the section in the URL again. pushState
			// fires no hashchange.
			history.pushState(history.state, '', shownHash === '' ? '#/' : shownHash);
			if (asking) return;
			if (await confirmLeave(document.activeElement)) {
				allowed = target;
				history.back();
			}
			return;
		}
		allowed = null;
		route = routeOf(location.hash);
		shownHash = location.hash;
		if (route.section !== null) return;
		await tick();
		document.getElementById(`${route.place}-title`)?.focus();
	}

	// D40: the tab closes or loads again with an edit that is not saved.
	function onBeforeUnload(e: BeforeUnloadEvent): void {
		if (unsavedGroups().length > 0) e.preventDefault();
	}
</script>

<svelte:window onhashchange={() => void onHashChange()} onbeforeunload={onBeforeUnload} />
<svelte:document onclickcapture={onLinkClick} onvisibilitychange={onVisibility} />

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
		<SessionStatus />
	</div>
</header>

<main>
	{#if place === 'settings'}
		<Settings doc={snap.doc} section={route.section} group={route.group} {setup} />
	{:else}
		<Dashboard {snap} {setup} />
	{/if}
</main>

<SignInDialog />

<ConfirmDialog
	title={t('leave.title', { groups: leaveGroups })}
	confirm={t('leave.discard')}
	cancel={t('leave.stay')}
	bind:ask={askLeave}
>
	<p>{t('leave.text')}</p>
</ConfirmDialog>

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

		.bar > :global(.session) {
			order: 3;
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
