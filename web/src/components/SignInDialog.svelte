<script lang="ts">
	import { errorText } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import { cancelSignIn, session, signIn } from '../lib/session.svelte';
	import { loadDisplayUnit } from '../lib/unit.svelte';
	import SignInForm from './SignInForm.svelte';

	// The one sign-in of the page (review 4.2): a modal <dialog>. The header, the Security group,
	// the read sign-in and each request that gets 403 `auth_failed` open it. After the sign-in,
	// the waiting request sends again, and the page reads the state at once (read_auth). Escape
	// and Cancel stop the waiting request. The browser gives the focus back to the opener, but a
	// control that sends is disabled and loses the focus: then the runner (command.svelte.ts)
	// puts it back on the control.
	const live = getLive();
	let dialog: HTMLDialogElement | undefined = $state();
	let error: string | null = $state(null);
	let busy = $state(false);

	$effect(() => {
		if (dialog === undefined) return;
		if (session.asking && !dialog.open) {
			error = null;
			dialog.showModal();
		} else if (!session.asking && dialog.open) {
			dialog.close();
		}
	});

	async function submit(token: string): Promise<void> {
		busy = true;
		const r = await signIn(token);
		busy = false;
		if (!r.ok) {
			error = r.code === 'auth_failed' ? t('signin.wrong') : errorText(r.status, r.code);
			return;
		}
		live.retryNow();
		loadDisplayUnit();
	}
</script>

<dialog
	bind:this={dialog}
	aria-labelledby="sign-in-title"
	oncancel={(e) => {
		// Escape while the sign-in is sent: wait for its answer, so that the waiting request does
		// not stop while the sign-in succeeds.
		if (busy) e.preventDefault();
	}}
	onclose={() => {
		if (session.asking) cancelSignIn();
	}}
>
	<h2 id="sign-in-title">{t('signin.submit')}</h2>
	{#if session.asking && session.waitingAction !== null}
		<!-- The waiting request goes after the sign-in: tell which one (it can start heat). -->
		<p>{t('signin.then_send', { action: session.waitingAction })}</p>
	{/if}
	{#if session.asking}
		<SignInForm
			explain={t('signin.explain')}
			{error}
			{busy}
			onsubmit={(token: string) => void submit(token)}
			oncancel={cancelSignIn}
		/>
	{/if}
</dialog>

<style>
	dialog {
		max-width: min(28rem, calc(100vw - 2rem));
		padding: 1.25rem;
		border: 1px solid var(--border);
		border-radius: 0.5rem;
		background: var(--surface);
		color: var(--text);
	}

	dialog[open] {
		display: grid;
		gap: 0.75rem;
	}

	dialog::backdrop {
		background: rgb(0 0 0 / 50%);
	}
</style>
