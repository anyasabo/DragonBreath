<script lang="ts">
	import { send } from '../api/client';
	import { errorText } from '../lib/command.svelte';
	import { t } from '../lib/i18n';
	import SignInForm from './SignInForm.svelte';

	// The sign-in for the reads (read_auth of C9): a read got 403 `auth_failed`.
	let {
		locked = false,
		ondone
	}: {
		/** The last read got 429 `auth_locked`. */
		locked?: boolean;
		ondone: () => void;
	} = $props();

	let error: string | null = $state(null);
	let busy = $state(false);

	async function signIn(token: string): Promise<void> {
		busy = true;
		const r = await send('post', '/api/v3/session', { token });
		busy = false;
		if (r.ok) {
			error = null;
			ondone();
			return;
		}
		const code = r.error?.error ?? null;
		error = code === 'auth_failed' ? t('signin.wrong') : errorText(r.status, code);
	}
</script>

<section class="card" aria-labelledby="read-sign-in">
	<h2 id="read-sign-in">{t('signin.submit')}</h2>
	<SignInForm
		explain={t('signin.read')}
		error={error ?? (locked ? t('error.auth_locked') : null)}
		{busy}
		onsubmit={(token: string) => void signIn(token)}
	/>
</section>
