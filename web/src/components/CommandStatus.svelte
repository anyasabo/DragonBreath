<script lang="ts">
	import type { Schemas } from '../api/client';
	import type { RunnerView } from '../lib/command.svelte';
	import { t } from '../lib/i18n';

	// The progress, the result or the error of one control, next to the control (S4).
	// A result or an error goes away after a later state: then it is no longer true (D32).
	// `doc`: the state that can make a result old. A runner of settings has no state.
	// A request that needs the control token waits for the one sign-in dialog of the page
	// (SignInDialog.svelte). After the dialog, the runner puts the focus back on the control.
	let { runner, doc = null }: { runner: RunnerView; doc?: Schemas['State'] | null } = $props();
	const o = $derived(runner.outcome);
	const old = $derived(
		doc !== null &&
			(o.kind === 'done' || o.kind === 'error') &&
			o.revision !== null &&
			(o.boot_id !== doc.boot_id || o.revision < doc.revision)
	);
</script>

<div class="outcome">
	<p role="status" tabindex="-1">
		{#if o.kind === 'sending'}
			{t('command.sending')}
		{:else if o.kind === 'sign_in'}
			{t('signin.waiting')}
		{:else if o.kind === 'done' && !old}
			{o.text}
		{/if}
	</p>
	{#if o.kind === 'error' && !old}
		<p role="alert" class="error">{o.text}</p>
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
