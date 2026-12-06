<script lang="ts">
	import type { Schemas } from '../api/client';
	import { checkNumber } from '../lib/fields';
	import { formatCelsius, formatSeconds } from '../lib/format';
	import { DeviceValues } from '../lib/draft';
	import { t } from '../lib/i18n';
	import {
		changed,
		checkNumbers,
		patchSettings,
		settingErrorText,
		type Settings,
		type SettingsPatch
	} from '../lib/settings';
	import ConfirmDialog from './ConfirmDialog.svelte';
	import NumberField from './NumberField.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The group "Safety" (F2): the maximum target, the communication watchdog, the cooldown
	// release, the foldback cut and the heater method. The fixed cutoffs are text. A change of
	// the foldback cut asks first in a dialog: a wrong value can latch a fault.
	let { settings, onsaved }: { settings: Settings; onsaved: (s: Settings) => void } = $props();

	type Key = 'max_target_c' | 'comms_timeout_s' | 'cool_release_c';
	interface Spec {
		key: Key;
		label: string;
		help?: string;
		format: (v: number) => string;
		integer: boolean;
		step: number;
	}
	const SPECS: Spec[] = [
		{
			key: 'max_target_c',
			label: t('safety.max_target'),
			format: formatCelsius,
			integer: false,
			step: 0.5
		},
		{
			key: 'comms_timeout_s',
			label: t('safety.comms'),
			help: t('safety.comms_help'),
			format: formatSeconds,
			integer: true,
			step: 1
		},
		{
			key: 'cool_release_c',
			label: t('safety.cool_release'),
			help: t('safety.cool_release_help'),
			format: formatCelsius,
			integer: false,
			step: 0.5
		}
	];

	const fb = $derived(settings.foldback_cut_c);
	let values: Record<Key, number | null> = $state({
		max_target_c: null,
		comms_timeout_s: null,
		cool_release_c: null
	});
	let errors: Partial<Record<Key | 'foldback_cut_c', string>> = $state({});
	const inputs: Partial<Record<Key | 'foldback_cut_c', HTMLInputElement>> = $state({});
	let fbAuto = $state(true);
	let fbValue: number | null = $state(null);
	let method: Schemas['HeaterMethod'] = $state('bangbang');
	let ask: (() => Promise<boolean>) | undefined = $state();

	// The fields show the values of the device: at the start, and for each value that a save
	// or a load changes. The other fields keep their edits (DeviceValues).
	const device = new DeviceValues();
	$effect.pre(() => {
		for (const s of SPECS) {
			device.take(s.key, settings[s.key].value, (v) => (values[s.key] = v));
		}
		device.take('foldback_cut_c', settings.foldback_cut_c.value, (v) => {
			fbAuto = v === null;
			fbValue = v ?? settings.foldback_cut_c.auto_c;
		});
		device.take('heater_method', settings.heater_method.value, (v) => (method = v));
	});

	const fbDraft = $derived(fbAuto ? null : fbValue);
	const dirty = $derived(
		SPECS.some((s) => values[s.key] !== settings[s.key].value) ||
			fbDraft !== settings.foldback_cut_c.value ||
			method !== settings.heater_method.value
	);

	async function build(): Promise<SettingsPatch | null> {
		const keys = SPECS.map((s) => s.key);
		const spec = (k: Key) => SPECS.find((s) => s.key === k) ?? SPECS[0];
		const r = checkNumbers(
			keys,
			values,
			settings,
			(k) => spec(k)?.integer ?? false,
			(k) => spec(k)?.format ?? formatCelsius
		);
		errors = r.errors;
		let foldback: number | null = null;
		if (!fbAuto) {
			const c = checkNumber(fbValue, { min: fb.min, max: fb.max, integer: false }, formatCelsius);
			if (c.ok) foldback = c.value;
			else errors.foldback_cut_c = c.error;
		}
		const first = [...keys, 'foldback_cut_c' as const].find((k) => errors[k] !== undefined);
		if (first !== undefined) {
			inputs[first]?.focus();
			return null;
		}
		const patch: SettingsPatch = {
			...changed({ ...r.values, heater_method: method }, settings),
			...(foldback === fb.value ? {} : { foldback_cut_c: foldback })
		};
		// A wrong foldback cut can latch a fault: ask first.
		if ('foldback_cut_c' in patch && (ask === undefined || !(await ask()))) return null;
		return patch;
	}

	function onfielderror(error: Schemas['Error']): void {
		const spec = SPECS.find((s) => s.key === error.field);
		if (spec !== undefined) {
			errors = { [spec.key]: settingErrorText(error, spec.format) };
			inputs[spec.key]?.focus();
		} else if (error.field === 'foldback_cut_c') {
			errors = { foldback_cut_c: settingErrorText(error, formatCelsius) };
			inputs.foldback_cut_c?.focus();
		}
	}
</script>

<SettingsGroup
	id="safety"
	title={t('safety.title')}
	{dirty}
	{build}
	submit={patchSettings}
	{onsaved}
	{onfielderror}
>
	{#snippet description()}
		<p>
			{t('safety.cutoffs', {
				ptc: formatCelsius(settings.cutoffs.ptc_c),
				chamber: formatCelsius(settings.cutoffs.chamber_c)
			})}
		</p>
	{/snippet}
	{#each SPECS as s (s.key)}
		<NumberField
			label={s.label}
			hint={t('field.range', {
				min: s.format(settings[s.key].min),
				max: s.format(settings[s.key].max)
			})}
			help={s.help}
			min={settings[s.key].min}
			max={settings[s.key].max}
			step={s.step}
			error={errors[s.key] ?? null}
			bind:value={values[s.key]}
			bind:input={inputs[s.key]}
		/>
	{/each}
	<fieldset>
		<legend>{t('safety.foldback_legend')}</legend>
		<p class="danger-text">{t('safety.foldback_danger')}</p>
		<label class="check">
			<input type="checkbox" bind:checked={fbAuto} />
			{t('safety.foldback_auto', { value: formatCelsius(fb.auto_c) })}
		</label>
		<NumberField
			label={t('safety.foldback')}
			hint={t('field.range', { min: formatCelsius(fb.min), max: formatCelsius(fb.max) })}
			help={t('safety.foldback_help')}
			min={fb.min}
			max={fb.max}
			step={0.5}
			disabled={fbAuto}
			error={errors.foldback_cut_c ?? null}
			bind:value={fbValue}
			bind:input={inputs.foldback_cut_c}
		/>
	</fieldset>
	<fieldset>
		<legend>{t('safety.method')}</legend>
		<label class="check">
			<input type="radio" name="heater-method" value="bangbang" bind:group={method} />
			{t('safety.method_bangbang')}
		</label>
		<label class="check">
			<input type="radio" name="heater-method" value="pid" bind:group={method} />
			{t('safety.method_pid')}
		</label>
	</fieldset>
</SettingsGroup>

<ConfirmDialog bind:ask title={t('safety.foldback_confirm')} confirm={t('safety.foldback_save')}>
	<p>{t('safety.foldback_danger')}</p>
</ConfirmDialog>
