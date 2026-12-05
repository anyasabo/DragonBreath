<script lang="ts">
	import { untrack } from 'svelte';
	import type { Schemas } from '../api/client';
	import { checkNumber } from '../lib/fields';
	import { formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import NumberField from './NumberField.svelte';
	import StartButton from './StartButton.svelte';

	// Manual (S6): a target and a run time. Start begins the run (D13).
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const MANUAL_MIN_C = 30;
	const HOURS = { min: 1, max: 24, integer: true };
	const DEFAULT_HOURS = 2;
	const id = $props.id();
	/** The presets of the classic page (D31). A preset only fills the target (D13). */
	const PRESETS_C = [50, 55, 60, 65];

	// The fields start with the remembered values. Telemetry does not change them.
	let target: number | null = $state(untrack(() => doc.params.heat.target_c));
	let hours: number | null = $state(DEFAULT_HOURS);
	let targetError: string | null = $state(null);
	let hoursError: string | null = $state(null);
	let targetInput: HTMLInputElement | undefined = $state();
	let hoursInput: HTMLInputElement | undefined = $state();

	const targetRule = $derived({ min: MANUAL_MIN_C, max: doc.target.maximum_c, integer: false });

	function build() {
		const tc = checkNumber(target, targetRule, formatTemperature);
		const h = checkNumber(hours, HOURS, String);
		targetError = tc.ok ? null : tc.error;
		hoursError = h.ok ? null : h.error;
		if (!tc.ok || !h.ok) {
			(tc.ok ? hoursInput : targetInput)?.focus();
			return null;
		}
		return { name: 'heat' as const, target_c: tc.value, hours: h.value };
	}
</script>

<div class="panel">
	<div class="presets" role="group" aria-labelledby="{id}-presets">
		<p id="{id}-presets" class="muted">{t('manual.presets')}</p>
		{#each PRESETS_C.filter((c) => c <= doc.target.maximum_c) as c (c)}
			<button
				type="button"
				onclick={() => {
					target = c;
					targetError = null;
				}}
			>
				{formatTemperature(c)}
			</button>
		{/each}
	</div>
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
		label={t('manual.start')}
		mode="heat"
		{doc}
		disabled={stale}
		{build}
		doneKey="result.heat"
		replaceText={doc.mode === 'auto' ? t('manual.auto_waits') : undefined}
	>
		{#snippet extra()}
			<!-- A new Manual run keeps the AUTO resume of the run that it replaces (pb_policy.c). -->
			{#if doc.mode !== 'auto' && doc.run.next_mode === 'auto'}
				<p>{t('manual.auto_resumes')}</p>
			{/if}
		{/snippet}
	</StartButton>
</div>

<style>
	.panel,
	.fields,
	.presets {
		display: flex;
		flex-wrap: wrap;
		gap: 1rem;
	}

	.panel {
		flex-direction: column;
	}

	.presets {
		gap: 0.5rem;
		align-items: center;
	}

	.presets p {
		flex-basis: 100%;
	}
</style>
