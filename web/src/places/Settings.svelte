<script lang="ts">
	import { tick, untrack } from 'svelte';
	import { get, type Schemas } from '../api/client';
	import AutoGroup from '../components/AutoGroup.svelte';
	import SensorsGroup from '../components/SensorsGroup.svelte';
	import ZonesGroup from '../components/ZonesGroup.svelte';
	import DeviceGroup from '../components/DeviceGroup.svelte';
	import FirmwareGroup from '../components/FirmwareGroup.svelte';
	import SecurityGroup from '../components/SecurityGroup.svelte';
	import NetworkGroup from '../components/NetworkGroup.svelte';
	import ServicesGroup from '../components/ServicesGroup.svelte';
	import LogGroup from '../components/LogGroup.svelte';
	import { Provisioning } from '../lib/provisioning.svelte';
	import { useSettingsUnit } from '../lib/unit.svelte';
	import ReadSignIn from '../components/ReadSignIn.svelte';
	import SafetyGroup from '../components/SafetyGroup.svelte';
	import { errorText } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import type { Settings } from '../lib/settings';
	import { PLACE_HREF, SECTIONS, sectionHref, type Section } from '../lib/route';

	// The Settings place (phase F). It loads the settings when it opens. Each group saves its
	// own fields (F1). The place has one page for each section (D40): `section` null shows the
	// list of the sections. Only the current section is on the page.
	// `doc`: the live state, or null before the first document.
	// `section`: the section to show (a link `#/settings/SECTION`), or null for the list.
	// `group`: the id of a group of the section to put the focus on, or null.
	// `setup`: the setup access point serves the page: the section Network comes first.
	let {
		doc,
		section,
		group,
		setup = false
	}: {
		doc: Schemas['State'] | null;
		section: Section | null;
		group: string | null;
		setup?: boolean;
	} = $props();

	const SECTION_TEXT: Record<Section, { name: string; text: string }> = {
		heating: { name: t('section.heating'), text: t('section.heating_text') },
		sensors: { name: t('section.sensors'), text: t('section.sensors_text') },
		network: { name: t('section.network'), text: t('section.network_text') },
		security: { name: t('section.security'), text: t('section.security_text') },
		device: { name: t('section.device'), text: t('section.device_text') },
		log: { name: t('section.log'), text: t('section.log_text') }
	};
	const order: readonly Section[] = $derived(
		setup ? ['network', ...SECTIONS.filter((s) => s !== 'network')] : SECTIONS
	);

	// GET /api/v1/provisioning: only in AP mode, or when the person opens the section Network
	// (or the button of a group). In station mode it costs the device time (F7).
	const prov = new Provisioning();
	// untrack: the load reads its own state, and a failed load must not start the next one.
	$effect(() => {
		if (setup || section === 'network') {
			untrack(() => {
				if (prov.doc === null) void prov.load();
			});
		}
	});
	const hostname = $derived(
		prov.product?.sections.flatMap((s) => s.fields).find((f) => f.key === 'hostname')?.value ?? null
	);

	const live = getLive();
	let settings: Settings | null = $state(null);
	let zones: Schemas['Zones'] | null = $state(null);
	let info: Schemas['Info'] | null = $state(null);

	/** The settings of the device: after a load and after each save. */
	function setSettings(s: Settings): void {
		settings = s;
		useSettingsUnit(s);
	}
	let zonesError: string | null = $state(null);
	/**
	 * The zones apply only to a printer that sends no chamber target. A printer that is not
	 * connected can send one (D33), so its zones stay.
	 */
	const chamberTarget = $derived(
		doc !== null && doc.printer.source_connected && doc.printer.chamber_target_available
	);
	let loadError: string | null = $state(null);
	let infoError: string | null = $state(null);
	let signIn = $state(false);

	async function load(): Promise<void> {
		loadError = null;
		const r = await get('/api/v3/settings');
		if (r.ok) {
			setSettings(r.data);
			signIn = false;
			void loadZones();
			void loadInfo();
			return;
		}
		const code = r.error?.error ?? null;
		signIn = r.status === 403 && code === 'auth_failed';
		loadError = signIn ? null : errorText(r.status, code);
	}
	async function loadInfo(): Promise<void> {
		infoError = null;
		const r = await get('/api/v3/info');
		if (r.ok) info = r.data;
		else infoError = errorText(r.status, r.error?.error ?? null);
	}

	// After a restart (a new boot_id), the device can have other settings: a swap is active,
	// another firmware runs, or another client changed a value. Load them again. The groups
	// keep the edits of the fields whose value did not change (DeviceValues).
	let boot: string | null = null;
	$effect(() => {
		const id = doc?.boot_id ?? null;
		if (id === null) return;
		const before = boot;
		boot = id;
		if (before !== null && before !== id && settings !== null) void load();
	});
	async function loadZones(): Promise<void> {
		zonesError = null;
		const r = await get('/api/v3/zones');
		if (r.ok) zones = r.data;
		else zonesError = errorText(r.status, r.error?.error ?? null);
	}
	void load();

	// A new section: the focus goes to its heading, so that a screen reader tells it. A link
	// to a group: the focus goes to the heading of the group when the group is on the page.
	// Until then (the load, the sign-in, a load error), the heading of the section has it.
	// The list of the sections: App puts the focus on its heading. A save changes `settings`
	// and must not move the focus, so the focus moves once for each route.
	let shown: string | null = null;
	let waitingFor: string | null = null;
	/** The group of the link is on the page: the zones come after their own load. */
	const groupLoaded = $derived(
		settings !== null &&
			(group !== 'zones' || zones !== null || zonesError !== null || chamberTarget)
	);
	$effect(() => {
		const key = section === null ? null : `${section}/${group ?? ''}`;
		if (key === shown) return;
		if (key === null) {
			shown = null;
			waitingFor = null;
			return;
		}
		if (group !== null && !groupLoaded) {
			if (waitingFor !== key) {
				waitingFor = key;
				void tick().then(() => document.getElementById('section-title')?.focus());
			}
			return;
		}
		const waited = waitingFor === key;
		shown = key;
		waitingFor = null;
		void tick().then(() => {
			// After a wait, the person can be in a field already: do not take the focus away.
			const active = document.activeElement;
			const free = active === null || active === document.body || active.id === 'section-title';
			if (waited && !free) return;
			// A group that is not in the section (an unknown id): the heading of the section.
			const heading = group === null ? null : document.getElementById(`${group}-title`);
			(heading ?? document.getElementById('section-title'))?.focus();
			heading?.scrollIntoView({ block: 'start' });
		});
	});

	/** The sign-in form or the "Try again" of a load went away with the focus in it. */
	async function loadKeepingFocus(): Promise<void> {
		await load();
		await tick();
		if (document.activeElement === document.body) {
			document.getElementById('section-title')?.focus();
		}
	}
</script>

{#snippet menu(side: boolean)}
	<nav aria-label={t('settings.sections')} class:side class:list={!side}>
		<ul>
			{#each order as s (s)}
				<li>
					<a href={sectionHref(s)} aria-current={side && s === section ? 'page' : undefined}>
						<span class="name">{SECTION_TEXT[s].name}</span>
						{#if !side}
							<span class="text">{SECTION_TEXT[s].text}</span>
						{/if}
					</a>
				</li>
			{/each}
		</ul>
	</nav>
{/snippet}

{#if section === null}
	<h2 id="settings-title" tabindex="-1">{t('place.settings')}</h2>
	{@render menu(false)}
	<section aria-labelledby="classic-title" class="card classic">
		<h2 id="classic-title">{t('settings.classic_title')}</h2>
		<p>{t('settings.classic')}</p>
		<p><a class="alone" href="/">{t('settings.classic_link')}</a></p>
	</section>
{/if}
<!-- Only the current section is on the page: an edit that is not saved goes away with it, as
     in Home Assistant (D40). A hidden section with an open modal dialog blocks the page. -->
{#if section !== null}
	<div class="layout">
		{@render menu(true)}
		<div class="section">
			<p class="back"><a href={PLACE_HREF.settings}>{t('settings.all')}</a></p>
			<h2 id="section-title" tabindex="-1">{SECTION_TEXT[section].name}</h2>
			{#if signIn}
				<ReadSignIn
					ondone={() => {
						live.retryNow();
						void loadKeepingFocus();
					}}
				/>
			{:else if loadError !== null}
				<div class="card load-error">
					<p role="alert">{t('settings.load_failed', { error: loadError })}</p>
					<div>
						<button type="button" onclick={() => void loadKeepingFocus()}>
							{t('banner.retry')}
						</button>
					</div>
				</div>
			{:else if settings === null}
				<p role="status" class="card">{t('settings.loading')}</p>
			{:else}
				{#if section === 'heating'}
					<SafetyGroup {settings} onsaved={setSettings} />
					<AutoGroup {settings} onsaved={setSettings} />
					{#if chamberTarget}
						<p class="card">{t('zones.chamber_target')}</p>
					{:else if zones !== null}
						<ZonesGroup
							{zones}
							onsaved={(z: Schemas['Zones']) => {
								zones = z;
							}}
							onreload={() => void loadZones()}
						/>
					{:else if zonesError !== null}
						<div class="card load-error">
							<p role="alert">{t('zones.load_failed', { error: zonesError })}</p>
							<div>
								<button type="button" onclick={() => void loadZones()}>{t('banner.retry')}</button>
							</div>
						</div>
					{/if}
				{:else if section === 'sensors'}
					<SensorsGroup {settings} {doc} onsaved={setSettings} />
				{:else if section === 'network'}
					<NetworkGroup {prov} {hostname} />
					<ServicesGroup {prov} />
				{:else if section === 'security'}
					<SecurityGroup {settings} {setup} onsaved={setSettings} />
				{:else if section === 'device'}
					<DeviceGroup {settings} {info} {infoError} {doc} onsaved={setSettings} />
					<FirmwareGroup {settings} {info} onsaved={setSettings} />
				{:else}
					<LogGroup />
				{/if}
			{/if}
		</div>
	</div>
{/if}

<style>
	.load-error,
	.classic,
	.section {
		display: grid;
		grid-template-columns: minmax(0, 1fr);
		gap: 1rem;
		align-items: start;
	}

	.classic {
		gap: 0.75rem;
	}

	h2 {
		font-size: 1.5rem;
	}

	.classic h2 {
		font-size: 1.25rem;
	}

	nav ul {
		display: grid;
		gap: 0.5rem;
		margin: 0;
		padding: 0;
		list-style: none;
	}

	nav a {
		display: grid;
		gap: 0.125rem;
		min-height: 2.75rem;
		align-content: center;
		color: var(--text);
		text-decoration: none;
	}

	.name {
		font-weight: 600;
	}

	/* The list of the sections: one card for each section, with what it has. */
	.list a {
		padding: 0.75rem 1rem;
		background: var(--surface);
		border: 1px solid var(--border);
		border-radius: 0.5rem;
	}

	.list .name {
		color: var(--accent);
		text-decoration: underline;
		text-underline-offset: 0.2rem;
	}

	.text {
		color: var(--muted);
	}

	/* The side menu: the current section has bold text and a bar, not color alone. */
	/* The other links have no border, but the same space: forced colors show a transparent
	   border in the text color, and then each link has the bar. */
	.side a {
		padding: 0 0.75rem 0 1rem;
		border-radius: 0.25rem;
	}

	.side .name {
		font-weight: 400;
	}

	.side a[aria-current='page'] {
		padding-left: 0.75rem;
		border-left: 0.25rem solid var(--accent);
		background: var(--surface);
	}

	.side a[aria-current='page'] .name {
		font-weight: 700;
	}

	/* A phone: the section has a link back to the list, and no side menu. */
	.side {
		display: none;
	}

	.back a {
		display: inline-flex;
		align-items: center;
		min-height: 2.75rem;
	}

	/* A desktop: the side menu is next to the section. */
	@media (min-width: 48rem) {
		.layout {
			display: grid;
			grid-template-columns: 13rem minmax(0, 1fr);
			gap: 1.5rem;
			align-items: start;
		}

		.side {
			display: block;
			position: sticky;
			top: 1rem;
		}

		.back {
			display: none;
		}
	}
</style>
