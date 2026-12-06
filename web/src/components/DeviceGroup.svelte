<script lang="ts">
	import { send, type Schemas } from '../api/client';
	import { RequestRunner } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { DeviceValues } from '../lib/draft';
	import { t, type MessageKey } from '../lib/i18n';
	import { changed, patchSettings, type Settings, type SettingsPatch } from '../lib/settings';
	import { applyTheme, readTheme, type Theme } from '../lib/theme';
	import CommandStatus from './CommandStatus.svelte';
	import ConfirmDialog from './ConfirmDialog.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The group "Device" (F5): the LEDs and the temperature unit (device settings), the theme
	// (this browser), the firmware, and the device actions. Each action asks first in a
	// dialog. A factory reset also needs the typed word "reset". The heater refuses each
	// action while a mode is on or the heater heats (pb_httpd.c device_armed).
	let {
		settings,
		info,
		infoError,
		doc,
		onsaved
	}: {
		settings: Settings;
		info: Schemas['Info'] | null;
		/** The text of a failed GET /api/v3/info, or null. */
		infoError: string | null;
		doc: Schemas['State'] | null;
		onsaved: (s: Settings) => void;
	} = $props();

	type Unit = Schemas['TemperatureUnit'];
	let leds = $state(true);
	let unit: Unit = $state('c');

	// The fields show the values of the device: at the start, and for each value that a save
	// or a load changes. The other fields keep their edits (DeviceValues).
	const device = new DeviceValues();
	$effect.pre(() => {
		device.take('leds_enabled', settings.leds_enabled.value, (v) => (leds = v));
		device.take('temperature_unit', settings.ui.temperature_unit.value, (v) => (unit = v));
	});

	const dirty = $derived(
		leds !== settings.leds_enabled.value || unit !== settings.ui.temperature_unit.value
	);

	function build(): SettingsPatch {
		return {
			...changed({ leds_enabled: leds }, settings),
			...(unit === settings.ui.temperature_unit.value ? {} : { ui: { temperature_unit: unit } })
		};
	}

	// The theme applies at once and sends nothing.
	let theme: Theme = $state(readTheme(storage()));
	function storage(): Storage | undefined {
		try {
			return localStorage;
		} catch {
			return undefined;
		}
	}
	const THEMES = {
		system: 'device.theme_system',
		light: 'device.theme_light',
		dark: 'device.theme_dark'
	} as const satisfies Record<Theme, MessageKey>;

	// The device actions.
	type Action = 'restart' | 'boot_inactive' | 'factory_reset';
	const DONE = {
		restart: 'device.restart_done',
		boot_inactive: 'device.boot_inactive_done',
		factory_reset: 'device.factory_reset_done'
	} as const satisfies Record<Action, MessageKey>;
	const runner = new RequestRunner<Schemas['DeviceActionResponse']>(getLive());
	const asks: Partial<Record<Action, () => Promise<boolean>>> = $state({});
	const armed = $derived(doc !== null && (doc.mode !== 'off' || doc.heater.output));

	async function act(action: Action): Promise<void> {
		const ask = asks[action];
		if (ask === undefined || !(await ask())) return;
		await runner.send(() => {
			if (action === 'restart') return send('post', '/api/v3/device/restart');
			if (action === 'boot_inactive') return send('post', '/api/v3/device/boot-inactive');
			return send('post', '/api/v3/device/factory-reset', { confirm: 'factory-reset' });
		}, t(DONE[action]));
	}
</script>

<SettingsGroup
	id="device"
	title={t('device.title')}
	{dirty}
	{build}
	submit={patchSettings}
	{onsaved}
	onfielderror={() => undefined}
>
	{#snippet description()}
		{#if infoError !== null}
			<p role="alert">{t('device.info_failed', { error: infoError })}</p>
		{/if}
		{#if info !== null}
			<ul class="facts">
				<li>
					{t('device.firmware', {
						version: info.firmware,
						build: t(info.build === 'release' ? 'device.build_release' : 'device.build_development')
					})}
				</li>
				<li>{t('device.id', { id: info.device_id })}</li>
				{#if info.inactive_slot !== null}
					<li>
						{t('device.inactive_slot', {
							label: info.inactive_slot.label,
							project: info.inactive_slot.project,
							version: info.inactive_slot.version
						})}
					</li>
				{/if}
			</ul>
		{/if}
	{/snippet}
	<label class="check">
		<input type="checkbox" bind:checked={leds} />
		{t('device.leds')}
	</label>
	<fieldset>
		<legend>{t('device.unit')}</legend>
		<label class="check">
			<input type="radio" name="temperature-unit" value="c" bind:group={unit} />
			{t('device.unit_c')}
		</label>
		<label class="check">
			<input type="radio" name="temperature-unit" value="f" bind:group={unit} />
			{t('device.unit_f')}
		</label>
		<p class="muted">{t('device.unit_note')}</p>
	</fieldset>
	{#snippet after()}
		<fieldset>
			<legend>{t('device.theme')}</legend>
			{#each Object.entries(THEMES) as [value, key] (value)}
				<label class="check">
					<input
						type="radio"
						name="theme"
						{value}
						bind:group={theme}
						onchange={() => {
							applyTheme(theme, document.documentElement, storage());
						}}
					/>
					{t(key)}
				</label>
			{/each}
		</fieldset>
		{#if armed}
			<p class="notice-text">{t('device.armed')}</p>
		{/if}
		<div class="actions">
			<button type="button" disabled={runner.busy} onclick={() => void act('restart')}>
				{t('device.restart')}
			</button>
			{#if info?.inactive_slot != null}
				<button type="button" disabled={runner.busy} onclick={() => void act('boot_inactive')}>
					{t('device.boot_inactive')}
				</button>
			{/if}
			<button type="button" disabled={runner.busy} onclick={() => void act('factory_reset')}>
				{t('device.factory_reset')}
			</button>
		</div>
		<CommandStatus {runner} />
	{/snippet}
</SettingsGroup>

<ConfirmDialog
	bind:ask={asks.restart}
	title={t('device.restart_confirm')}
	confirm={t('device.restart')}
>
	<p>{t('device.restart_text')}</p>
</ConfirmDialog>
<ConfirmDialog
	bind:ask={asks.boot_inactive}
	title={t('device.boot_inactive_confirm')}
	confirm={t('device.boot_inactive')}
>
	{#if info?.inactive_slot != null}
		<p>
			{t('device.boot_inactive_text', {
				project: info.inactive_slot.project,
				version: info.inactive_slot.version
			})}
		</p>
		{#if info.inactive_slot.project !== 'dragonbreath'}
			<p>{t('device.boot_inactive_other')}</p>
		{/if}
	{/if}
</ConfirmDialog>
<ConfirmDialog
	bind:ask={asks.factory_reset}
	title={t('device.factory_reset_confirm')}
	confirm={t('device.factory_reset')}
	word={t('device.factory_reset_word')}
>
	<p>{t('device.factory_reset_text')}</p>
</ConfirmDialog>

<style>
	.facts {
		margin: 0;
		padding-left: 1.25rem;
	}

	.actions {
		display: flex;
		flex-wrap: wrap;
		gap: 0.5rem;
	}

	.notice-text {
		padding: 0.5rem 0.75rem;
		background: var(--notice-bg);
		border-left: 0.25rem solid var(--border);
		border-radius: 0.25rem;
	}
</style>
