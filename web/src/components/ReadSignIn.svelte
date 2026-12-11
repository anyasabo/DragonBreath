<script lang="ts">
	import { t } from '../lib/i18n';
	import { askSignIn } from '../lib/session.svelte';

	// The reads need the session (read_auth of C9): a read got 403 `auth_failed`. The button
	// opens the one sign-in dialog of the page (SignInDialog.svelte).
	let {
		locked = false
	}: {
		/** The last read got 429 `auth_locked`. */
		locked?: boolean;
	} = $props();
</script>

<section class="card" aria-labelledby="read-sign-in">
	<h2 id="read-sign-in">{t('signin.submit')}</h2>
	<p>{t('signin.read')}</p>
	{#if locked}
		<p role="alert" class="error">{t('error.auth_locked')}</p>
	{/if}
	<div>
		<button
			type="button"
			class="primary"
			onclick={() => {
				askSignIn(null);
			}}
		>
			{t('signin.submit')}
		</button>
	</div>
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}
</style>
