<script lang="ts">
	import { get, type Schemas } from '../api/client';
	import AutoGroup from '../components/AutoGroup.svelte';
	import ZonesGroup from '../components/ZonesGroup.svelte';
	import ReadSignIn from '../components/ReadSignIn.svelte';
	import SafetyGroup from '../components/SafetyGroup.svelte';
	import { errorText } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import type { Settings } from '../lib/settings';

	// The Settings place (phase F). It loads the settings when it opens. Each group saves its
	// own fields (F1).
	// `doc`: the live state, or null before the first document.
	let { doc }: { doc: Schemas['State'] | null } = $props();

	const live = getLive();
	let settings: Settings | null = $state(null);
	let zones: Schemas['Zones'] | null = $state(null);
	let zonesError: string | null = $state(null);
	/**
	 * The zones apply only to a printer that sends no chamber target. A printer that is not
	 * connected can send one (D33), so its zones stay.
	 */
	const chamberTarget = $derived(
		doc !== null && doc.printer.source_connected && doc.printer.chamber_target_available
	);
	let loadError: string | null = $state(null);
	let signIn = $state(false);

	async function load(): Promise<void> {
		loadError = null;
		const r = await get('/api/v3/settings');
		if (r.ok) {
			settings = r.data;
			signIn = false;
			void loadZones();
			return;
		}
		const code = r.error?.error ?? null;
		signIn = r.status === 403 && code === 'auth_failed';
		loadError = signIn ? null : errorText(r.status, code);
	}
	async function loadZones(): Promise<void> {
		zonesError = null;
		const r = await get('/api/v3/zones');
		if (r.ok) zones = r.data;
		else zonesError = errorText(r.status, r.error?.error ?? null);
	}
	void load();
</script>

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
	<div class="columns">
		<SafetyGroup
			{settings}
			onsaved={(s: Settings) => {
				settings = s;
			}}
		/>
		<AutoGroup
			{settings}
			onsaved={(s: Settings) => {
				settings = s;
			}}
		/>
		{#if chamberTarget}
			<p class="card">{t('zones.chamber_target')}</p>
		{:else if zones !== null}
			<ZonesGroup
				{zones}
				onsaved={(z: Schemas['Zones']) => {
					zones = z;
				}}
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
