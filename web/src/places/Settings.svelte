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

	// The Settings place (phase F). It loads the settings when it opens. Each group saves its
	// own fields (F1).
	// `doc`: the live state, or null before the first document.
	// `group`: the id of a group to show (a link `#/settings/GROUP`), or null.
	// `setup`: the setup access point serves the page: the network groups come first.
	let {
		doc,
		group,
		setup = false
	}: { doc: Schemas['State'] | null; group: string | null; setup?: boolean } = $props();

	// GET /api/v1/provisioning: only in AP mode, or when the person opens a network group
	// (a link or the button of the group). In station mode it costs the device time (F7).
	const prov = new Provisioning();
	// untrack: the load reads its own state, and a failed load must not start the next one.
	$effect(() => {
		if (setup || group === 'network' || group === 'services') {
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

	// A link to a group: when the group is on the page, show it and put the focus on its
	// heading, once for each link. A save changes `settings` and must not move the focus.
	let shown: string | null = null;
	$effect(() => {
		if (group !== shown) shown = null;
		if (group === null || settings === null || shown === group) return;
		shown = group;
		void tick().then(() => {
			const heading = document.getElementById(`${group}-title`);
			// A group that is not on the page (the zones of a printer with a chamber target, or
			// an unknown id): the heading of the place gets the focus.
			const target = heading ?? document.getElementById('settings-title');
			target?.focus();
			heading?.scrollIntoView({ block: 'start' });
		});
	});
</script>

{#snippet network()}
	<div class="columns">
		<NetworkGroup {prov} {hostname} />
		<ServicesGroup {prov} />
	</div>
{/snippet}

<h2 id="settings-title" class="visually-hidden" tabindex="-1">{t('place.settings')}</h2>
{#if signIn}
	<ReadSignIn
		ondone={() => {
			live.retryNow();
			void load();
		}}
	/>
{:else if loadError !== null}
	<div class="card load-error">
		<p role="alert">{t('settings.load_failed', { error: loadError })}</p>
		<div>
			<button type="button" onclick={() => void load()}>{t('banner.retry')}</button>
		</div>
	</div>
{:else if settings === null}
	<p role="status" class="card">{t('settings.loading')}</p>
{:else}
	{#if setup}
		{@render network()}
	{/if}
	<div class="columns">
		<SafetyGroup {settings} onsaved={setSettings} />
		<SensorsGroup {settings} {doc} onsaved={setSettings} />
		<AutoGroup {settings} onsaved={setSettings} />
		<DeviceGroup {settings} {info} {infoError} {doc} onsaved={setSettings} />
		<FirmwareGroup {settings} {info} onsaved={setSettings} />
		<SecurityGroup {settings} {setup} onsaved={setSettings} />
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
	</div>
	{#if !setup}
		{@render network()}
	{/if}
	<LogGroup />
	<section aria-labelledby="classic-title" class="card">
		<h2 id="classic-title">{t('settings.classic_title')}</h2>
		<p>{t('settings.classic')}</p>
		<p><a href="/">{t('settings.classic_link')}</a></p>
	</section>
{/if}

<style>
	.columns {
		display: grid;
		gap: 1rem;
		align-items: start;
	}

	.load-error {
		display: grid;
		gap: 0.75rem;
	}

	section {
		display: grid;
		gap: 0.75rem;
	}

	@media (min-width: 56rem) {
		.columns {
			grid-template-columns: 1fr 1fr;
		}
	}
</style>
