<script lang="ts">
	import { t } from '../lib/i18n';
	import { askSignIn, session, signedOut } from '../lib/session.svelte';

	// The sign-in state in the header (review 4.2): before an action fails, the person sees that
	// this browser is not signed in, and can sign in. With no control token, there is no
	// sign-in, and the header shows nothing.
	const shown = $derived(session.doc?.token_set === true);
	const out = $derived(signedOut());
</script>

<div class="session">
	<p>
		<span role="status">
			{shown ? (out ? t('session.signed_out') : t('session.signed_in')) : ''}
		</span>
	</p>
	{#if shown && out}
		<button
			type="button"
			onclick={() => {
				askSignIn(null);
			}}
		>
			{t('signin.submit')}
		</button>
	{/if}
</div>

<style>
	.session {
		display: flex;
		flex-wrap: wrap;
		align-items: center;
		gap: 0.25rem 0.75rem;
	}

	/* No token: the live region stays in the page (a region that appears with its text is not
	   announced), out of the layout of the bar. */
	.session:not(:has(button, span:not(:empty))) {
		position: absolute;
		width: 1px;
		height: 1px;
		overflow: hidden;
		clip-path: inset(50%);
	}

	p {
		color: var(--muted);
	}
</style>
