<script lang="ts">
	import type { Schemas } from '../api/client';
	import { checkNumber, type NumberRule } from '../lib/fields';
	import { formatSeconds, formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import { changed, settingErrorText, type Settings, type SettingsPatch } from '../lib/settings';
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
			format: formatTemperature,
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
			format: formatTemperature,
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

	// The fields show the values of the device: at the start and after each save.
	$effect.pre(() => {
		for (const s of SPECS) values[s.key] = settings[s.key].value;
		fbAuto = settings.foldback_cut_c.value === null;
		fbValue = settings.foldback_cut_c.value ?? settings.foldback_cut_c.auto_c;
		method = settings.heater_method.value;
		errors = {};
	});

	const fbDraft = $derived(fbAuto ? null : fbValue);
	const dirty = $derived(
		SPECS.some((s) => values[s.key] !== settings[s.key].value) ||
			fbDraft !== settings.foldback_cut_c.value ||
			method !== settings.heater_method.value
	);

	const rule = (s: Schemas['NumberSetting'] | Schemas['FoldbackSetting'], integer: boolean) =>
		({ min: s.min, max: s.max, integer }) satisfies NumberRule;

	async function build(): Promise<SettingsPatch | null> {
		const next: Partial<Record<Key, number>> = {};
		errors = {};
		for (const s of SPECS) {
			const c = checkNumber(values[s.key], rule(settings[s.key], s.integer), s.format);
			if (c.ok) next[s.key] = c.value;
			else errors[s.key] = c.error;
		}
		let foldback: number | null = null;
		if (!fbAuto) {
			const c = checkNumber(fbValue, rule(fb, false), formatTemperature);
			if (c.ok) foldback = c.value;
			else errors.foldback_cut_c = c.error;
		}
		const first = Object.keys(errors)[0] as Key | 'foldback_cut_c' | undefined;
		if (first !== undefined) {
			inputs[first]?.focus();
			return null;
		}
		const patch: SettingsPatch = {
			...changed(next as Record<Key, number>, {
				max_target_c: settings.max_target_c.value,
				comms_timeout_s: settings.comms_timeout_s.value,
				cool_release_c: settings.cool_release_c.value
			}),
			...(foldback === fb.value ? {} : { foldback_cut_c: foldback }),
			...(method === settings.heater_method.value ? {} : { heater_method: method })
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
			errors = { foldback_cut_c: settingErrorText(error, formatTemperature) };
			inputs.foldback_cut_c?.focus();
		}
	}
</script>

<SettingsGroup id="safety" title={t('safety.title')} {dirty} {build} {onsaved} {onfielderror}>
	{#snippet description()}
		<p>
			{t('safety.cutoffs', {
				ptc: formatTemperature(settings.cutoffs.ptc_c),
				chamber: formatTemperature(settings.cutoffs.chamber_c)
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
			{t('safety.foldback_auto', { value: formatTemperature(fb.auto_c) })}
		</label>
		<NumberField
			label={t('safety.foldback')}
			hint={t('field.range', { min: formatTemperature(fb.min), max: formatTemperature(fb.max) })}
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
