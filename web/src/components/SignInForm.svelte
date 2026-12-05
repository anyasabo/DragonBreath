<script lang="ts">
	import { t } from '../lib/i18n';

	// The sign-in with the control token (C9). A password field with a label: a password
	// manager can fill it, and paste works.
	let {
		explain,
		error,
		busy,
		onsubmit,
		oncancel,
		autofocus = false
	}: {
		explain: string;
		error: string | null;
		busy: boolean;
		onsubmit: (token: string) => void;
		oncancel?: () => void;
		/**
		 * true: the form opened after a tap on a control, so it takes the focus. A form that
		 * opens by itself (the read sign-in after a restart) does not take the focus from a
		 * field that the person edits.
		 */
		autofocus?: boolean;
	} = $props();

	const id = $props.id();
	let token = $state('');
	let input: HTMLInputElement | undefined = $state();

	$effect(() => {
		if (autofocus) input?.focus();
	});
</script>

<form
	class="sign-in"
	onsubmit={(e) => {
		e.preventDefault();
		onsubmit(token);
	}}
>
	<p>{explain}</p>
	<label for="{id}-token">{t('signin.token')}</label>
	<input
		id="{id}-token"
		type="password"
		autocomplete="current-password"
		required
		bind:value={token}
		bind:this={input}
	/>
	{#if error !== null}
		<p role="alert" class="error">{error}</p>
	{/if}
	<div class="buttons">
		<button class="primary" type="submit" disabled={busy}>{t('signin.submit')}</button>
		{#if oncancel !== undefined}
			<button type="button" onclick={oncancel}>{t('signin.cancel')}</button>
		{/if}
	</div>
</form>

<style>
	.sign-in {
		display: grid;
		gap: 0.5rem;
		max-width: 24rem;
	}

	label {
		font-weight: 600;
	}

	.buttons {
		display: flex;
		gap: 0.5rem;
	}
</style>
