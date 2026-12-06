<script lang="ts">
	import type { Schemas } from '../api/client';
	import { formatCelsius } from '../lib/format';
	import { DeviceValues } from '../lib/draft';
	import { t, type MessageKey } from '../lib/i18n';
	import {
		changed,
		checkNumbers,
		patchSettings,
		settingErrorText,
		type NumberKey,
		type Settings,
		type SettingsPatch
	} from '../lib/settings';
	import NumberField from './NumberField.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The group "AUTO and power loss" (F3): the follow range of a printer chamber target, the
	// filtration band of AUTO and the boot mode.
	let { settings, onsaved }: { settings: Settings; onsaved: (s: Settings) => void } = $props();

	type Key = Extract<NumberKey, 'follow_min_c' | 'follow_max_c' | 'filter_temp_c'>;
	const LABELS: Record<Key, { label: string; help: string }> = {
		follow_min_c: { label: t('auto_set.follow_min'), help: t('auto_set.follow_min_help') },
		follow_max_c: { label: t('auto_set.follow_max'), help: t('auto_set.follow_max_help') },
		filter_temp_c: { label: t('auto_set.filter_temp'), help: t('auto_set.filter_temp_help') }
	};
	const BOOT_KEYS = {
		off: 'auto_set.boot_off',
		auto: 'auto_set.boot_auto',
		last: 'auto_set.boot_last'
	} as const satisfies Record<Schemas['BootMode'], MessageKey>;

	const ALL: readonly Key[] = ['follow_min_c', 'follow_max_c', 'filter_temp_c'];
	let values: Record<Key, number | null> = $state({
		follow_min_c: null,
		follow_max_c: null,
		filter_temp_c: null
	});
	let errors: Partial<Record<Key, string>> = $state({});
	const inputs: Partial<Record<Key, HTMLInputElement>> = $state({});
	let above: Schemas['FollowAbove'] = $state('clamp');
	let filterAuto = $state(false);
	let boot: Schemas['BootMode'] = $state('off');

	// The fields show the values of the device: at the start, and for each value that a save
	// or a load changes. The other fields keep their edits (DeviceValues).
	const device = new DeviceValues();
	$effect.pre(() => {
		// A constant list: a read of `values` here makes the effect undo each edit.
		for (const k of ALL) device.take(k, settings[k].value, (v) => (values[k] = v));
		device.take('follow_above', settings.follow_above.value, (v) => (above = v));
		device.take('filter_auto', settings.filter_auto.value, (v) => (filterAuto = v));
		device.take('boot_mode', settings.boot_mode.value, (v) => (boot = v));
	});

	/** The number fields that apply: the bed temperature only with the filtration band on. */
	const keys = $derived<Key[]>(
		filterAuto
			? ['follow_min_c', 'follow_max_c', 'filter_temp_c']
			: ['follow_min_c', 'follow_max_c']
	);
	const dirty = $derived(
		keys.some((k) => values[k] !== settings[k].value) ||
			above !== settings.follow_above.value ||
			filterAuto !== settings.filter_auto.value ||
			boot !== settings.boot_mode.value
	);

	function build(): SettingsPatch | null {
		const r = checkNumbers(keys, values, settings, (k) => k !== 'filter_temp_c');
		errors = r.errors;
		const min = r.values.follow_min_c;
		const max = r.values.follow_max_c;
		if (min !== undefined && max !== undefined && min > max) {
			errors.follow_min_c = t('setting.follow_order');
		}
		const first = keys.find((k) => errors[k] !== undefined);
		if (first !== undefined) {
			inputs[first]?.focus();
			return null;
		}
		return changed(
			{
				...r.values,
				follow_above: above,
				filter_auto: filterAuto,
				boot_mode: boot
			},
			settings
		);
	}

	function onfielderror(error: Schemas['Error']): void {
		const key = keys.find((k) => k === error.field);
		if (key === undefined) return;
		errors = { [key]: settingErrorText(error, formatCelsius) };
		inputs[key]?.focus();
	}
</script>

{#snippet number(k: Key, disabled: boolean)}
	<NumberField
		label={LABELS[k].label}
		hint={t('field.range', {
			min: formatCelsius(settings[k].min),
			max: formatCelsius(settings[k].max)
		})}
		help={LABELS[k].help}
		min={settings[k].min}
		max={settings[k].max}
		step={k === 'filter_temp_c' ? 0.5 : 1}
		{disabled}
		error={errors[k] ?? null}
		bind:value={values[k]}
		bind:input={inputs[k]}
	/>
{/snippet}

<SettingsGroup
	id="auto-settings"
	title={t('auto_set.title')}
	{dirty}
	{build}
	submit={patchSettings}
	{onsaved}
	{onfielderror}
>
	<fieldset>
		<legend>{t('auto_set.follow')}</legend>
		<p class="muted">{t('auto_set.follow_help')}</p>
		{@render number('follow_min_c', false)}
		{@render number('follow_max_c', false)}
		<fieldset>
			<legend>{t('auto_set.above')}</legend>
			<label class="check">
				<input type="radio" name="follow-above" value="clamp" bind:group={above} />
				{t('auto_set.above_clamp')}
			</label>
			<label class="check">
				<input type="radio" name="follow-above" value="ignore" bind:group={above} />
				{t('auto_set.above_ignore')}
			</label>
		</fieldset>
	</fieldset>
	<fieldset>
		<legend>{t('auto_set.filter')}</legend>
		<label class="check">
			<input type="checkbox" bind:checked={filterAuto} />
			{t('auto_set.filter_auto')}
		</label>
		{@render number('filter_temp_c', !filterAuto)}
	</fieldset>
	<fieldset>
		<legend>{t('auto_set.boot')}</legend>
		{#each Object.entries(BOOT_KEYS) as [value, key] (value)}
			<label class="check">
				<input type="radio" name="boot-mode" {value} bind:group={boot} />
				{t(key)}
			</label>
		{/each}
		<p class="muted">{t('auto_set.boot_note')}</p>
	</fieldset>
</SettingsGroup>
