<script lang="ts">
	import { untrack } from 'svelte';
	import type { Schemas } from '../api/client';
	import { checkNumber } from '../lib/fields';
	import { formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import NumberField from './NumberField.svelte';
	import StartButton from './StartButton.svelte';

	// Dry (S8): a target and a run time. "Start drying" begins the run.
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const DRY_MIN_C = 30;
	const HOURS = { min: 1, max: 12, integer: true };

	// The fields start with the remembered values. Telemetry does not change them.
	let target: number | null = $state(untrack(() => doc.params.dry.target_c));
	let hours: number | null = $state(
		untrack(() => (doc.params.dry.hours > 0 ? doc.params.dry.hours : null))
	);
	let targetError: string | null = $state(null);
	let hoursError: string | null = $state(null);
	let targetInput: HTMLInputElement | undefined = $state();
	let hoursInput: HTMLInputElement | undefined = $state();

	const targetRule = $derived({ min: DRY_MIN_C, max: doc.target.maximum_c, integer: false });

	function build() {
		const tc = checkNumber(target, targetRule, formatTemperature);
		const h = checkNumber(hours, HOURS, String);
		targetError = tc.ok ? null : tc.error;
		hoursError = h.ok ? null : h.error;
		if (!tc.ok || !h.ok) {
			(tc.ok ? hoursInput : targetInput)?.focus();
			return null;
		}
		return { name: 'dry' as const, target_c: tc.value, hours: h.value };
	}
</script>

<div class="panel">
	<div class="fields">
		<NumberField
			label={t('field.target')}
			hint={t('field.range', {
				min: formatTemperature(targetRule.min),
				max: formatTemperature(targetRule.max)
			})}
			min={targetRule.min}
			max={targetRule.max}
			step={0.5}
			error={targetError}
			bind:value={target}
			bind:input={targetInput}
		/>
		<NumberField
			label={t('field.hours')}
			hint={t('field.range', { min: String(HOURS.min), max: String(HOURS.max) })}
			min={HOURS.min}
			max={HOURS.max}
			step={1}
			error={hoursError}
			bind:value={hours}
			bind:input={hoursInput}
		/>
	</div>
	<StartButton
		label={t('dry.start')}
		mode="dry"
		{doc}
		disabled={stale}
		{build}
		doneKey="result.dry"
	/>
</div>

<style>
	.panel,
	.fields {
		display: flex;
		flex-wrap: wrap;
		gap: 1rem;
	}

	.panel {
		flex-direction: column;
	}
</style>
