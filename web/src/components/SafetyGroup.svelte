<script lang="ts">
	import type { Schemas } from '../api/client';
	import { checkNumber } from '../lib/fields';
	import { formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import { changed, settingErrorText, type Settings } from '../lib/settings';
	import NumberField from './NumberField.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The group "Safety" (F2).
	let { settings, onsaved }: { settings: Settings; onsaved: (s: Settings) => void } = $props();

	let max: number | null = $state(null);
	let maxError: string | null = $state(null);
	let maxInput: HTMLInputElement | undefined = $state();

	// The fields show the values of the device: at the start and after each save.
	$effect.pre(() => {
		max = settings.max_target_c.value;
		maxError = null;
	});

	const dirty = $derived(max !== settings.max_target_c.value);

	function build() {
		const s = settings.max_target_c;
		const c = checkNumber(max, { min: s.min, max: s.max, integer: false }, formatTemperature);
		maxError = c.ok ? null : c.error;
		if (!c.ok) {
			maxInput?.focus();
			return null;
		}
		return changed({ max_target_c: c.value }, { max_target_c: s.value });
	}

	function onfielderror(error: Schemas['Error']): void {
		if (error.field === 'max_target_c') {
			maxError = settingErrorText(error, formatTemperature);
			maxInput?.focus();
		}
	}
</script>

<SettingsGroup id="safety" title={t('safety.title')} {dirty} {build} {onsaved} {onfielderror}>
	<NumberField
		label={t('safety.max_target')}
		hint={t('field.range', {
			min: formatTemperature(settings.max_target_c.min),
			max: formatTemperature(settings.max_target_c.max)
		})}
		min={settings.max_target_c.min}
		max={settings.max_target_c.max}
		step={0.5}
		error={maxError}
		bind:value={max}
		bind:input={maxInput}
	/>
</SettingsGroup>
