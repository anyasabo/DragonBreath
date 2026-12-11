<script lang="ts">
	import { t } from '../lib/i18n';

	// The sign-in with the control token (C9), in the sign-in dialog of the page. A password
	// field with a label: a password manager can fill it, and paste works. The dialog puts the
	// focus on the field when it opens (showModal()).
	let {
		explain,
		error,
		busy,
		onsubmit,
		oncancel
	}: {
		explain: string;
		error: string | null;
		busy: boolean;
		onsubmit: (token: string) => void;
		oncancel?: () => void;
	} = $props();

	const id = $props.id();
	let token = $state('');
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
