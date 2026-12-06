<script lang="ts">
	import { send } from '../api/client';
	import { t } from '../lib/i18n';
	import { trackUnsaved } from '../lib/unsaved.svelte';
	import { ssidValid, wifiPasswordValid } from '../lib/provisioning';
	import { v1ErrorText, type Provisioning } from '../lib/provisioning.svelte';
	import ConfirmDialog from './ConfirmDialog.svelte';

	// The group "Wi-Fi and access point" (F7): the Wi-Fi network that the heater joins and the
	// setup access point, through the v1 portal routes. Each save restarts the heater, so each
	// asks first and tells what happens. `hostname`: the name of the heater on the network, for
	// the address after the restart.
	let { prov, hostname }: { prov: Provisioning; hostname: string | null } = $props();

	const OTHER = '';
	let choice: string | null = $state(null);
	let hidden = $state('');
	let password = $state('');
	let wifiError: string | null = $state(null);
	let wifiDone: string | null = $state(null);
	let busy = $state(false);
	let scanning = $state(false);
	let askJoin: (() => Promise<boolean>) | undefined = $state();
	const ssid = $derived(choice === OTHER ? hidden : (choice ?? ''));
	const address = $derived(`http://${hostname ?? 'dragonbreath'}.local/next`);

	const ap = $derived(prov.doc?.fallback_ap);
	let apSsid = $state('');
	let apPassword = $state('');
	let apIp = $state('');
	let apMode: 'always' | 'temp' | 'fallback' | 'off' = $state('temp');
	let apError: string | null = $state(null);
	let apDone: string | null = $state(null);
	let askAp: (() => Promise<boolean>) | undefined = $state();
	let apLoaded = false;
	$effect.pre(() => {
		if (ap === undefined || apLoaded) return;
		apLoaded = true;
		apSsid = ap.ssid ?? '';
		apIp = ap.ip ?? '';
		apMode = ap.ap_mode ?? 'temp';
	});

	// An edit that is not saved: the page asks before it leaves the section (D40). A save
	// restarts the heater, so the fields do not go back to the values of the device after it.
	trackUnsaved(
		() => t('network.title'),
		() =>
			(wifiDone === null && (choice !== null || password !== '')) ||
			(apDone === null &&
				ap !== undefined &&
				(apSsid !== (ap.ssid ?? '') ||
					apIp !== (ap.ip ?? '') ||
					apMode !== (ap.ap_mode ?? 'temp') ||
					apPassword !== ''))
	);

	function strength(rssi: number): string {
		if (rssi >= -60) return t('network.signal_strong');
		if (rssi >= -75) return t('network.signal_medium');
		return t('network.signal_weak');
	}

	async function scan(): Promise<void> {
		scanning = true;
		wifiError = null;
		const r = await send('post', '/api/v1/provisioning/scan');
		if (!r.ok) {
			scanning = false;
			wifiError = v1ErrorText(r.status, r.error);
			return;
		}
		// The scan takes some seconds. GET tells when it is done.
		for (let i = 0; i < 10; i++) {
			await new Promise((done) => setTimeout(done, 1500));
			await prov.load();
			if (prov.error !== null || prov.doc?.scanning !== true) break;
		}
		scanning = false;
		if (prov.error !== null) wifiError = prov.error;
		else if (prov.doc?.scanning === true) wifiError = t('network.scan_slow');
	}

	async function join(): Promise<void> {
		wifiDone = null;
		if (choice === null) wifiError = t('network.choose');
		else if (!ssidValid(ssid)) wifiError = t('network.ssid_invalid');
		else if (!wifiPasswordValid(password)) wifiError = t('network.password_invalid');
		else wifiError = null;
		if (wifiError !== null || askJoin === undefined || !(await askJoin())) return;
		busy = true;
		const r = await send('post', '/api/v1/provisioning/wifi', { ssid, password });
		busy = false;
		if (r.ok) wifiDone = t('network.joining', { ssid, address });
		else wifiError = v1ErrorText(r.status, r.error);
	}

	async function saveAp(): Promise<void> {
		apDone = null;
		apError = wifiPasswordValid(apPassword) ? null : t('network.password_invalid');
		if (apError !== null || askAp === undefined || !(await askAp())) return;
		busy = true;
		const r = await send('post', '/api/v1/provisioning/ap', {
			ssid: apSsid,
			password: apPassword,
			ip: apIp,
			ap_mode: apMode
		});
		busy = false;
		if (r.ok) apDone = t('network.ap_done');
		else apError = v1ErrorText(r.status, r.error);
	}
</script>

<section class="card" aria-labelledby="network-title">
	<h3 id="network-title" tabindex="-1">{t('network.title')}</h3>
	{#if prov.doc === null}
		<p>{t('network.load_help')}</p>
		<!-- The section Network starts the load (D40). After a failure, the person can try again. -->
		{#if prov.error !== null}
			<p role="alert">{prov.error}</p>
			<div>
				<button type="button" disabled={prov.busy} onclick={() => void prov.load()}>
					{t('banner.retry')}
				</button>
			</div>
			<p role="status">{prov.busy ? t('network.loading') : ''}</p>
		{:else}
			<p role="status">{t('network.loading')}</p>
		{/if}
	{:else}
		{@const doc = prov.doc}
		<form
			novalidate
			onsubmit={(e) => {
				e.preventDefault();
				void join();
			}}
		>
			<fieldset>
				<legend>{t('network.wifi')}</legend>
				{#if doc.last_failure?.ssid}
					<p class="error">
						{t('network.last_failure', {
							ssid: doc.last_failure.ssid,
							reason: doc.last_failure.reason ?? ''
						})}
					</p>
				{/if}
				{#each doc.networks as n (n.ssid)}
					<label class="check">
						<input type="radio" name="network-ssid" value={n.ssid} bind:group={choice} />
						{n.ssid}, {strength(n.rssi)}, {n.secured ? t('network.secured') : t('network.open')}
					</label>
				{:else}
					<p>{t('network.none_found')}</p>
				{/each}
				<label class="check">
					<input type="radio" name="network-ssid" value={OTHER} bind:group={choice} />
					{t('network.other')}
				</label>
				{#if choice === OTHER}
					<div class="field">
						<label for="network-hidden">{t('network.ssid')}</label>
						<input id="network-hidden" type="text" maxlength={32} bind:value={hidden} />
					</div>
				{/if}
				<div class="field">
					<label for="network-password">{t('network.password')}</label>
					<input
						id="network-password"
						type="password"
						autocomplete="off"
						maxlength={64}
						bind:value={password}
						aria-describedby="network-password-hint"
					/>
					<p id="network-password-hint" class="muted">{t('network.password_hint')}</p>
				</div>
				{#if wifiError !== null}
					<p class="error" role="alert">{wifiError}</p>
				{/if}
				{#if wifiDone !== null}
					<p role="status">{wifiDone}</p>
				{/if}
				<div class="actions">
					<button type="submit" class="primary" disabled={busy}>{t('network.join')}</button>
					<button type="button" disabled={scanning} onclick={() => void scan()}>
						{scanning ? t('network.scanning') : t('network.scan')}
					</button>
				</div>
			</fieldset>
		</form>
		{#if ap !== undefined}
			<form
				novalidate
				onsubmit={(e) => {
					e.preventDefault();
					void saveAp();
				}}
			>
				<fieldset>
					<legend>{t('network.ap')}</legend>
					<p class="muted">{t('network.ap_help')}</p>
					<div class="field">
						<label for="ap-ssid">{t('network.ap_ssid')}</label>
						<input id="ap-ssid" type="text" maxlength={32} bind:value={apSsid} />
					</div>
					<div class="field">
						<label for="ap-password">{t('network.ap_password')}</label>
						<input
							id="ap-password"
							type="password"
							autocomplete="new-password"
							maxlength={64}
							bind:value={apPassword}
							aria-describedby="ap-password-hint"
						/>
						<p id="ap-password-hint" class="muted">{t('network.ap_password_hint')}</p>
					</div>
					<div class="field">
						<label for="ap-ip">{t('network.ap_ip')}</label>
						<input id="ap-ip" type="text" inputmode="decimal" bind:value={apIp} />
					</div>
					<div class="field">
						<label for="ap-mode">{t('network.ap_mode')}</label>
						<select id="ap-mode" bind:value={apMode}>
							<option value="temp">{t('network.ap_temp')}</option>
							<option value="always">{t('network.ap_always')}</option>
							<option value="fallback">{t('network.ap_fallback')}</option>
							{#if ap.ap_mode === 'off'}
								<option value="off">{t('network.ap_off')}</option>
							{/if}
						</select>
					</div>
					{#if apError !== null}
						<p class="error" role="alert">{apError}</p>
					{/if}
					{#if apDone !== null}
						<p role="status">{apDone}</p>
					{/if}
					<div>
						<button type="submit" disabled={busy}>{t('network.ap_save')}</button>
					</div>
				</fieldset>
			</form>
		{/if}
	{/if}
</section>

<ConfirmDialog
	bind:ask={askJoin}
	title={t('network.join_confirm', { ssid })}
	confirm={t('network.join_restart')}
>
	<p>{t('network.join_text', { ssid, address })}</p>
	<p>{t('network.restart_mode')}</p>
	{#if ap?.ap_mode === 'off'}
		<p class="danger-text">{t('network.join_no_fallback')}</p>
	{:else}
		<p>{t('network.join_fallback')}</p>
	{/if}
</ConfirmDialog>
<ConfirmDialog bind:ask={askAp} title={t('network.ap_confirm')} confirm={t('network.save_restart')}>
	<p>{t('network.ap_text')}</p>
	<p>{t('network.restart_mode')}</p>
	{#if apPassword === ''}
		<p>{t('network.ap_default_password')}</p>
	{/if}
</ConfirmDialog>

<style>
	section,
	form {
		display: grid;
		gap: 1rem;
	}
</style>
