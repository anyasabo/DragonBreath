<script lang="ts">
	import { send, type Schemas } from '../api/client';
	import { RequestRunner, type RequestResult } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { formatCelsius } from '../lib/format';
	import { DeviceValues } from '../lib/draft';
	import { t, type MessageKey } from '../lib/i18n';
	import {
		changed,
		checkNumbers,
		patchSettings,
		settingErrorText,
		type Settings,
		type SettingsPatch
	} from '../lib/settings';
	import CommandStatus from './CommandStatus.svelte';
	import ConfirmDialog from './ConfirmDialog.svelte';
	import NumberField from './NumberField.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The group "Sensors" (F4): the calibration offsets, the thermistor swap and the first-heat
	// check. The help text of an offset tells the reading now, with the offset: the device sends
	// no raw value (D34). The swap applies after a restart.
	let {
		settings,
		doc,
		onsaved
	}: { settings: Settings; doc: Schemas['State'] | null; onsaved: (s: Settings) => void } =
		$props();

	type Key = 'chamber_offset_c' | 'ptc_offset_c';
	const KEYS: readonly Key[] = ['chamber_offset_c', 'ptc_offset_c'];
	const FIELDS = {
		chamber_offset_c: {
			label: 'sensors.chamber_offset',
			sensor: 'chamber',
			reading: 'sensors.chamber_reading',
			none: 'sensors.chamber_none'
		},
		ptc_offset_c: {
			label: 'sensors.ptc_offset',
			sensor: 'ptc',
			reading: 'sensors.ptc_reading',
			none: 'sensors.ptc_none'
		}
	} as const satisfies Record<
		Key,
		{ label: MessageKey; sensor: 'chamber' | 'ptc'; reading: MessageKey; none: MessageKey }
	>;
	const STORED = {
		unknown: 'sensors.stored_unknown',
		pass: 'sensors.stored_pass',
		wrong_roles: 'sensors.stored_wrong_roles',
		no_rise: 'sensors.stored_no_rise'
	} as const satisfies Record<Schemas['FirstHeatStored'], MessageKey>;

	let values: Record<Key, number | null> = $state({ chamber_offset_c: null, ptc_offset_c: null });
	let errors: Partial<Record<Key, string>> = $state({});
	const inputs: Partial<Record<Key, HTMLInputElement>> = $state({});
	let swap = $state(false);

	// The fields show the values of the device: at the start, and for each value that a save
	// or a load changes. The other fields keep their edits (DeviceValues).
	const device = new DeviceValues();
	$effect.pre(() => {
		for (const k of KEYS) device.take(k, settings[k].value, (v) => (values[k] = v));
		device.take('swap_thermistors', settings.swap_thermistors.value, (v) => (swap = v));
	});

	const dirty = $derived(
		KEYS.some((k) => values[k] !== settings[k].value) || swap !== settings.swap_thermistors.value
	);
	const restart = $derived(settings.swap_thermistors.value !== settings.swap_thermistors.active);

	function help(k: Key): string {
		const f = FIELDS[k];
		const s = doc?.sensors[f.sensor];
		if (s === undefined) return '';
		return s.status === 'ok' && s.temperature_c !== null
			? t(f.reading, { value: formatCelsius(s.temperature_c) })
			: t(f.none);
	}

	async function build(): Promise<SettingsPatch | null> {
		const r = checkNumbers(KEYS, values, settings, () => false);
		errors = r.errors;
		const first = KEYS.find((k) => errors[k] !== undefined);
		if (first !== undefined) {
			inputs[first]?.focus();
			return null;
		}
		const patch = changed({ ...r.values, swap_thermistors: swap }, settings);
		// A wrong swap makes the cutoff watch the chamber sensor: ask first.
		if ('swap_thermistors' in patch && (askSave === undefined || !(await askSave()))) {
			return null;
		}
		return patch;
	}

	function onfielderror(error: Schemas['Error']): void {
		const key = KEYS.find((k) => k === error.field);
		if (key === undefined) return;
		errors = { [key]: settingErrorText(error, formatCelsius) };
		inputs[key]?.focus();
	}

	// The first-heat actions: each asks first in a dialog.
	const runner = new RequestRunner<Settings>(getLive(), {
		onResult: (r: RequestResult<Settings>) => {
			if (r.ok) onsaved(r.data);
		}
	});
	let askRerun: (() => Promise<boolean>) | undefined = $state();
	let askSwap: (() => Promise<boolean>) | undefined = $state();
	let askSave: (() => Promise<boolean>) | undefined = $state();

	async function firstHeat(action: Schemas['FirstHeatAction']): Promise<void> {
		const ask = action === 'rerun' ? askRerun : askSwap;
		if (ask === undefined || !(await ask())) return;
		await runner.send(
			() => send('post', '/api/v3/first-heat', { action }),
			t(action === 'rerun' ? 'sensors.rerun_done' : 'sensors.swap_done')
		);
	}
</script>

<SettingsGroup
	id="sensors"
	titleHidden
	title={t('sensors.title')}
	{dirty}
	{build}
	submit={patchSettings}
	{onsaved}
	{onfielderror}
>
	{#each KEYS as k (k)}
		<NumberField
			label={t(FIELDS[k].label)}
			hint={t('field.range', {
				min: formatCelsius(settings[k].min),
				max: formatCelsius(settings[k].max)
			})}
			help={help(k) || undefined}
			min={settings[k].min}
			max={settings[k].max}
			step={0.1}
			error={errors[k] ?? null}
			bind:value={values[k]}
			bind:input={inputs[k]}
		/>
	{/each}
	<fieldset>
		<legend>{t('sensors.swap_legend')}</legend>
		<p class="danger-text">{t('sensors.swap_danger')}</p>
		<label class="check">
			<input type="checkbox" bind:checked={swap} />
			{t('sensors.swap')}
		</label>
		{#if restart}
			<p class="notice">
				<strong>{t('sensors.restart_required')}</strong>
				{t('sensors.restart_text')}
			</p>
		{/if}
	</fieldset>
	<fieldset>
		<legend>{t('sensors.first_heat')}</legend>
		{#if doc !== null}
			<p>{t(STORED[doc.first_heat.stored])}</p>
			{#if doc.first_heat.advice_code === 'check_plugs_then_swap'}
				<p>{t('sensors.advice')}</p>
			{/if}
		{/if}
		<div class="actions">
			<button type="button" disabled={runner.busy} onclick={() => void firstHeat('rerun')}>
				{t('sensors.rerun')}
			</button>
			<button type="button" disabled={runner.busy} onclick={() => void firstHeat('apply_swap')}>
				{t('sensors.apply_swap')}
			</button>
		</div>
		<CommandStatus {runner} />
	</fieldset>
</SettingsGroup>

<ConfirmDialog bind:ask={askRerun} title={t('sensors.rerun_confirm')} confirm={t('sensors.rerun')}>
	<p>{t('sensors.rerun_text')}</p>
</ConfirmDialog>
<ConfirmDialog
	bind:ask={askSwap}
	title={t('sensors.swap_confirm')}
	confirm={t('sensors.apply_swap')}
>
	<p>{t('sensors.swap_danger')}</p>
	<p>{t('sensors.swap_text')}</p>
</ConfirmDialog>
<ConfirmDialog
	bind:ask={askSave}
	title={t('sensors.swap_save_confirm')}
	confirm={t('sensors.swap_save')}
>
	<p>{t('sensors.swap_danger')}</p>
	<p>{t('sensors.swap_save_text')}</p>
</ConfirmDialog>

<style>
	.actions {
		display: flex;
		flex-wrap: wrap;
		gap: 0.5rem;
	}

	.notice {
		padding: 0.5rem 0.75rem;
		border-left: 0.25rem solid var(--accent);
		background: var(--bg);
	}
</style>
