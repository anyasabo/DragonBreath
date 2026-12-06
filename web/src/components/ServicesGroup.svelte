<script lang="ts">
	import { AUTH_HEADER, AUTH_HEADER_VALUE, send } from '../api/client';
	import { t } from '../lib/i18n';
	import { trackUnsaved } from '../lib/unsaved.svelte';
	import { sectionVisible, type ProductSection } from '../lib/provisioning';
	import { v1ErrorText, type Provisioning } from '../lib/provisioning.svelte';

	// The group "Printer and services" (F7): the product sections of GET /api/v1/provisioning
	// (the printer source, the printer, Home Assistant, syslog and NTP). The device sends the
	// sections, the fields and their labels (D37). A blank secret keeps the stored secret, so
	// the page sends a secret only when the person types one.
	let { prov }: { prov: Provisioning } = $props();

	let values: Record<string, string> = $state({});
	/** The values of the device: after the load and after each save. */
	let stored: Record<string, string> = $state({});
	let loaded: object | null = null;
	$effect.pre(() => {
		const product = prov.product;
		if (product === null || product === loaded) return;
		loaded = product;
		values = Object.fromEntries(
			product.sections
				.flatMap((s) => s.fields)
				.filter((f) => f.key !== 'ctl_token')
				.map((f) => [f.key, f.value])
		);
		stored = { ...values };
	});
	// An edit that is not saved: the page asks before it leaves the section (D40).
	trackUnsaved(
		() => t('services.title'),
		() => Object.entries(values).some(([k, v]) => v !== stored[k])
	);
	// The token field of a build that needs a token (ctl_token): the group Security sets the
	// token, with its dialog. Two places for one setting confuse, so the form leaves it out.
	const sections = $derived(
		(prov.product?.sections ?? [])
			.filter((s) => sectionVisible(s, values))
			.map((s) => ({ ...s, fields: s.fields.filter((f) => f.key !== 'ctl_token') }))
			.filter((s) => s.fields.length > 0)
	);

	let busy = $state(false);
	let error: string | null = $state(null);
	let done: string | null = $state(null);

	async function save(): Promise<void> {
		done = null;
		const secret = new Set(
			(prov.product?.sections ?? []).flatMap((s) => s.fields).filter((f) => f.secret === true)
		);
		const keys = new Set([...secret].map((f) => f.key));
		const body = Object.fromEntries(
			Object.entries(values).filter(([k, v]) => !keys.has(k) || v !== '')
		);
		busy = true;
		const r = await send('post', '/api/v1/provisioning/product', { values: body });
		busy = false;
		if (!r.ok) {
			error = v1ErrorText(r.status, r.error);
			return;
		}
		error = null;
		done =
			r.data.message === undefined
				? t('settings.saved')
				: t('services.saved_message', { message: r.data.message });
		for (const f of secret) values[f.key] = '';
		stored = { ...values };
	}

	// The discovery of a section (Bambu LAN): a scan, then the list of printers. A tap on a
	// printer fills the fields of `fill`.
	type Found = Record<string, unknown>;
	let found: Found[] | null = $state(null);
	let searching = $state(false);
	let searchError: string | null = $state(null);

	async function json(url: string, method: 'GET' | 'POST'): Promise<Found | null> {
		try {
			const r = await fetch(url, {
				method,
				headers: { Accept: 'application/json', [AUTH_HEADER]: AUTH_HEADER_VALUE },
				credentials: 'same-origin'
			});
			if (!r.ok) {
				searchError = v1ErrorText(r.status, await r.json().catch(() => null));
				return null;
			}
			return (await r.json()) as Found;
		} catch {
			searchError = v1ErrorText(0, null);
			return null;
		}
	}

	async function search(s: ProductSection): Promise<void> {
		const d = s.discovery;
		if (d === undefined) return;
		searching = true;
		searchError = null;
		found = null;
		if ((await json(d.scan, 'POST')) !== null) {
			for (let i = 0; i < 10; i++) {
				await new Promise((r) => setTimeout(r, 1000));
				const list = await json(d.endpoint, 'GET');
				if (list === null) break;
				const printers = list[d.list];
				found = Array.isArray(printers)
					? printers.filter((p): p is Found => typeof p === 'object' && p !== null)
					: [];
				if (list.scanning !== true) break;
			}
		}
		searching = false;
	}

	function text(v: unknown): string {
		return typeof v === 'string' ? v : '';
	}
</script>

<section class="card" aria-labelledby="services-title">
	<h3 id="services-title" tabindex="-1">{t('services.title')}</h3>
	{#if prov.doc === null}
		<p>{t('services.load_help')}</p>
		<!-- The section Network starts the load (D40). After a failure, the person can try again. -->
		{#if prov.error !== null}
			<!-- The group Wi-Fi above announces the same error. -->
			<p>{prov.error}</p>
			<div>
				<button type="button" disabled={prov.busy} onclick={() => void prov.load()}>
					{t('banner.retry')}
				</button>
			</div>
			<p role="status">{prov.busy ? t('services.loading') : ''}</p>
		{:else}
			<p role="status">{t('services.loading')}</p>
		{/if}
	{:else if prov.product === null}
		<!-- The old page reads each schema of the device, until R3 removes it (roadmap R1). -->
		<p role="alert">{t('services.unreadable')}</p>
		<p><a class="alone" href="/classic">{t('services.classic')}</a></p>
	{:else}
		<p class="muted">{t('services.help')}</p>
		<form
			novalidate
			onsubmit={(e) => {
				e.preventDefault();
				void save();
			}}
		>
			<!-- The titles, the labels and the options come from the device in English (D37). lang="en"
			     tells it to a screen reader when the page has another language (WCAG 3.1.2), and
			     the test of the pseudo build skips them (T1). -->
			{#each sections as s (s.title)}
				<fieldset>
					<legend lang="en">{s.title}</legend>
					{#if s.description !== undefined}
						<p class="muted" lang="en">{s.description}</p>
					{/if}
					{#each s.fields as f (f.key)}
						<div class="field">
							<label for="product-{f.key}" lang="en">{f.label}</label>
							{#if f.type === 'select'}
								<select id="product-{f.key}" lang="en" bind:value={values[f.key]}>
									{#each f.options ?? [] as o (o.value)}
										<option value={o.value}>{o.label}</option>
									{/each}
								</select>
							{:else}
								<input
									id="product-{f.key}"
									type={f.type === 'password' ? 'password' : 'text'}
									inputmode={f.type === 'number' ? 'numeric' : undefined}
									autocomplete={f.type === 'password' ? 'new-password' : 'off'}
									bind:value={values[f.key]}
								/>
							{/if}
						</div>
					{/each}
					{#if s.discovery !== undefined}
						{@const d = s.discovery}
						<div>
							<button
								type="button"
								lang={searching ? undefined : 'en'}
								disabled={searching}
								onclick={() => void search(s)}
							>
								{searching ? t('services.searching') : d.label}
							</button>
						</div>
						{#if searchError !== null}
							<p role="alert">{searchError}</p>
						{:else if found !== null && !searching && found.length === 0}
							<p role="status">{t('services.none_found')}</p>
						{/if}
						{#if found !== null && found.length > 0}
							<ul class="found">
								{#each found as p, i (i)}
									<li>
										<button
											type="button"
											onclick={() => {
												for (const [from, to] of Object.entries(d.fill)) values[to] = text(p[from]);
											}}
										>
											{t('services.use', {
												name: text(p.name) || text(p.host),
												detail: [text(p.model), text(p.host)].filter((x) => x !== '').join(', ')
											})}
										</button>
									</li>
								{/each}
							</ul>
						{/if}
					{/if}
				</fieldset>
			{/each}
			{#if error !== null}
				<p class="error" role="alert">{error}</p>
			{/if}
			{#if done !== null}
				<p role="status">{done}</p>
			{/if}
			<div>
				<button type="submit" class="primary" disabled={busy}>{t('settings.save')}</button>
			</div>
		</form>
	{/if}
</section>

<style>
	section,
	form {
		display: grid;
		gap: 1rem;
	}

	.found {
		display: grid;
		gap: 0.5rem;
		margin: 0;
		padding: 0;
		list-style: none;
	}
</style>
