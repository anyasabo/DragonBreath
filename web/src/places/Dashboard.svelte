<script lang="ts">
	import Banners from '../components/Banners.svelte';
	import ChartCard from '../components/ChartCard.svelte';
	import FilterCard from '../components/FilterCard.svelte';
	import SignInForm from '../components/SignInForm.svelte';
	import ModeCard from '../components/ModeCard.svelte';
	import StatusCard from '../components/StatusCard.svelte';
	import { send } from '../api/client';
	import { errorText } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import type { LiveSnapshot } from '../lib/live';

	let { snap }: { snap: LiveSnapshot } = $props();
	/** The values are old: no event for 10 s, or the last request failed. */
	const stale = $derived(
		snap.connection.kind !== 'online' && snap.connection.kind !== 'connecting'
	);

	// The reads need a session (read_auth of C9): the poll got 403 auth_failed.
	const live = getLive();
	let signInError: string | null = $state(null);
	let signingIn = $state(false);
	// After the read sign-in, the form goes away with the focus in it: the focus goes to the
	// heading of the place, not to <body>.
	let title: HTMLElement | undefined = $state();
	let signInShown = false;
	$effect(() => {
		const shown = snap.connection.kind === 'sign_in';
		if (signInShown && !shown && document.activeElement === document.body) title?.focus();
		signInShown = shown;
	});

	async function signIn(token: string): Promise<void> {
		signingIn = true;
		const r = await send('post', '/api/v3/session', { token });
		signingIn = false;
		if (r.ok) {
			signInError = null;
			live.retryNow();
			return;
		}
		const code = r.error?.error ?? null;
		signInError = code === 'auth_failed' ? t('signin.wrong') : errorText(r.status, code);
	}
</script>

<h2 id="dashboard-title" class="visually-hidden" tabindex="-1" bind:this={title}>
	{t('place.dashboard')}
</h2>
{#if snap.connection.kind === 'sign_in'}
	<section class="card" aria-labelledby="read-sign-in">
		<h2 id="read-sign-in">{t('signin.submit')}</h2>
		<SignInForm
			explain={t('signin.read')}
			error={signInError ?? (snap.pollError === 'auth_locked' ? t('error.auth_locked') : null)}
			busy={signingIn}
			onsubmit={(token: string) => void signIn(token)}
		/>
	</section>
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
	.columns {
		display: grid;
		gap: 1rem;
		align-items: start;
	}

	@media (min-width: 56rem) {
		.columns {
			grid-template-columns: 1fr 1fr;
		}
	}
</style>
