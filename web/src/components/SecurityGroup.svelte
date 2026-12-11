<script lang="ts">
	import { del, send, type Schemas } from '../api/client';
	import { RequestRunner, errorText } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { DeviceValues } from '../lib/draft';
	import { t } from '../lib/i18n';
	import { changed, patchSettings, type Settings, type SettingsPatch } from '../lib/settings';
	import CommandStatus from './CommandStatus.svelte';
	import ConfirmDialog from './ConfirmDialog.svelte';
	import SettingsGroup from './SettingsGroup.svelte';
	import { trackUnsaved } from '../lib/unsaved.svelte';
	import { askSignIn, loadSession, session } from '../lib/session.svelte';

	// The group "Security" (F7): the state of the control token and of the session of this
	// browser (the store of src/lib/session.svelte.ts, which the header also shows), the
	// sign-in (the dialog of the page) and the sign-out, the token, and the setting
	// that the reads also need the token. A change of the token asks first: each controller
	// must then send the new token, and all sessions end.
	// `setup`: the setup access point serves the page. Only there can a build that needs a
	// token accept the first token (pb_auth.c pb_auth_decide()).
	let {
		settings,
		setup = false,
		onsaved
	}: { settings: Settings; setup?: boolean; onsaved: (s: Settings) => void } = $props();

	const live = getLive();
	// Read it again when the section opens: another browser can have changed the token.
	void loadSession();
	const sessionDoc = $derived(session.doc);
	const sessionError = $derived(
		session.error === null ? null : errorText(session.error.status, session.error.code)
	);

	// The setting read_auth.
	const device = new DeviceValues();
	let readAuth = $state(false);
	$effect.pre(() => {
		device.take('read_auth', settings.read_auth.value, (v) => (readAuth = v));
	});
	const dirty = $derived(readAuth !== settings.read_auth.value);
	function build(): SettingsPatch {
		return changed({ read_auth: readAuth }, settings);
	}

	// The sign-out of this browser.
	let signOutError: string | null = $state(null);
	async function signOut(): Promise<void> {
		const r = await del('/api/v3/session');
		signOutError = r.ok
			? null
			: t('security.sign_out_failed', { error: errorText(r.status, r.error?.error ?? null) });
		live.retryNow();
		await loadSession(true);
	}

	// The token.
	const TOKEN = /^[\x21-\x7e]{1,64}$/;
	let newToken = $state('');
	// A typed token that is not set: the page asks before it leaves the section (D40).
	trackUnsaved(
		() => t('security.title'),
		() => newToken !== ''
	);
	let tokenError: string | null = $state(null);
	let tokenInput: HTMLInputElement | undefined = $state();
	let askSet: (() => Promise<boolean>) | undefined = $state();
	let askRemove: (() => Promise<boolean>) | undefined = $state();
	/** The text of a refusal with token_required tells the action that failed. */
	let removing = false;
	const runner = new RequestRunner<Schemas['TokenState']>(live, {
		onResult: (r) => {
			if (r.ok) {
				newToken = '';
				void loadSession(true);
			}
		},
		errorText: (status, code) =>
			code !== 'token_required'
				? errorText(status, code)
				: removing
					? t('security.token_required_error')
					: t('security.token_required_set')
	});

	async function setToken(): Promise<void> {
		const token = newToken;
		if (!TOKEN.test(token)) {
			tokenError = t('security.token_invalid');
			tokenInput?.focus();
			return;
		}
		tokenError = null;
		if (askSet === undefined || !(await askSet())) return;
		removing = false;
		await runner.send(() => send('post', '/api/v3/token', { token }), t('security.token_set_done'));
	}
	async function removeToken(): Promise<void> {
		if (askRemove === undefined || !(await askRemove())) return;
		removing = true;
		await runner.send(
			() => send('post', '/api/v3/token', { token: null }),
			t('security.token_removed')
		);
	}
</script>

<SettingsGroup
	id="security"
	titleHidden
	title={t('security.title')}
	{dirty}
	{build}
	submit={patchSettings}
	{onsaved}
	onfielderror={() => undefined}
>
	{#snippet description()}
		{#if sessionError !== null}
			<p role="alert">{t('security.session_failed', { error: sessionError })}</p>
		{:else if sessionDoc !== null}
			{#if !sessionDoc.token_set}
				<p>{t('security.no_token')}</p>
				{#if sessionDoc.token_required}
					<p class="danger-text">
						{setup ? t('security.token_required_ap') : t('security.token_required')}
					</p>
				{/if}
			{:else if sessionDoc.signed_in}
				<p>{t('security.signed_in')}</p>
				<div>
					<button type="button" onclick={() => void signOut()}>{t('security.sign_out')}</button>
				</div>
				{#if signOutError !== null}
					<p role="alert">{signOutError}</p>
				{/if}
			{:else}
				<p>{t('security.signed_out')}</p>
				<div>
					<button
						type="button"
						onclick={() => {
							askSignIn(null);
						}}
					>
						{t('signin.submit')}
					</button>
				</div>
			{/if}
		{/if}
	{/snippet}
	<label class="check">
		<input
			type="checkbox"
			bind:checked={readAuth}
			disabled={sessionDoc?.token_set !== true && !settings.read_auth.value}
		/>
		{t('security.read_auth')}
	</label>
	<p class="muted">{t('security.read_auth_help')}</p>
	{#snippet after()}
		<fieldset>
			<legend>{t('security.token')}</legend>
			<div class="field">
				<label for="security-token">{t('security.new_token')}</label>
				<input
					id="security-token"
					type="password"
					autocomplete="new-password"
					maxlength={64}
					bind:value={newToken}
					bind:this={tokenInput}
					aria-invalid={tokenError !== null}
					aria-describedby={tokenError === null
						? 'security-token-hint'
						: 'security-token-hint security-token-error'}
				/>
				<p id="security-token-hint" class="muted">{t('security.token_hint')}</p>
				{#if tokenError !== null}
					<p id="security-token-error" class="error">{tokenError}</p>
				{/if}
			</div>
			<div class="actions">
				<button type="button" disabled={runner.busy} onclick={() => void setToken()}>
					{t('security.set_token')}
				</button>
				{#if sessionDoc?.token_set === true && !sessionDoc.token_required}
					<button type="button" disabled={runner.busy} onclick={() => void removeToken()}>
						{t('security.remove_token')}
					</button>
				{/if}
			</div>
			<CommandStatus {runner} />
		</fieldset>
	{/snippet}
</SettingsGroup>

<ConfirmDialog
	bind:ask={askSet}
	title={t('security.set_confirm')}
	confirm={t('security.set_token')}
>
	<p>{t('security.set_text')}</p>
	{#if settings.read_auth.value}
		<p>{t('security.set_read_auth')}</p>
	{/if}
</ConfirmDialog>
<ConfirmDialog
	bind:ask={askRemove}
	title={t('security.remove_confirm')}
	confirm={t('security.remove_token')}
>
	<p>{t('security.remove_text')}</p>
</ConfirmDialog>
