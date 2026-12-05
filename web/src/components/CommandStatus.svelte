<script lang="ts">
	import type { CommandRunner } from '../lib/command.svelte';
	import { t } from '../lib/i18n';
	import SignInForm from './SignInForm.svelte';

	// The progress, the result or the error of one control, next to the control (S4).
	let { runner }: { runner: CommandRunner } = $props();
	const o = $derived(runner.outcome);
</script>

<div class="outcome">
	<p role="status">
		{#if o.kind === 'sending'}
			{t('command.sending')}
		{:else if o.kind === 'done'}
			{o.text}
		{/if}
	</p>
	{#if o.kind === 'error'}
		<p role="alert" class="error">{o.text}</p>
	{:else if o.kind === 'sign_in'}
		<SignInForm
			explain={t('signin.command')}
			error={o.error}
			busy={o.busy}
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
</style>
