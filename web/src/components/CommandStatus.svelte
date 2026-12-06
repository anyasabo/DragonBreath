<script lang="ts">
	import type { Schemas } from '../api/client';
	import type { RunnerView } from '../lib/command.svelte';
	import { t } from '../lib/i18n';
	import SignInForm from './SignInForm.svelte';

	// The progress, the result or the error of one control, next to the control (S4).
	// A result or an error goes away after a later state: then it is no longer true (D32).
	// `doc`: the state that can make a result old. A runner of settings has no state.
	let { runner, doc = null }: { runner: RunnerView; doc?: Schemas['State'] | null } = $props();
	const o = $derived(runner.outcome);
	const old = $derived(
		doc !== null &&
			(o.kind === 'done' || o.kind === 'error') &&
			o.revision !== null &&
			(o.boot_id !== doc.boot_id || o.revision < doc.revision)
	);

	// The sign-in form takes the focus. When it closes, the focus goes back to the control that
	// was tapped, or to the outcome if that control is gone. Else the focus goes to <body>.
	let opener: HTMLElement | null = null;
	let status: HTMLElement | undefined = $state();
	$effect.pre(() => {
		if (o.kind === 'sign_in') {
			if (opener === null && document.activeElement instanceof HTMLElement) {
				opener = document.activeElement;
			}
			return;
		}
		if (opener === null || o.kind === 'sending') return;
		const back = opener;
		opener = null;
		queueMicrotask(() => {
			(back.isConnected ? back : status)?.focus();
		});
	});
</script>

<div class="outcome">
	<p role="status" tabindex="-1" bind:this={status}>
		{#if o.kind === 'sending'}
			{t('command.sending')}
		{:else if o.kind === 'done' && !old}
			{o.text}
		{/if}
	</p>
	{#if o.kind === 'error' && !old}
		<p role="alert" class="error">{o.text}</p>
	{:else if o.kind === 'sign_in'}
		<SignInForm
			explain={t('signin.command')}
			error={o.error}
			busy={o.busy}
			autofocus
			onsubmit={(token: string) => void runner.signIn(token)}
			oncancel={() => {
				runner.cancelSignIn();
			}}
		/>
	{/if}
</div>

<style>
	.outcome > :global(* + *) {
		margin-top: 0.5rem;
	}

	.outcome p:focus {
		outline: none;
	}
</style>
