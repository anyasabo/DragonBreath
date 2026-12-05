<script lang="ts">
	import { untrack } from 'svelte';
	import type { Schemas } from '../api/client';
	import { checkNumber } from '../lib/fields';
	import { formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import { FOLLOW_KEYS } from '../lib/labels';
	import NumberField from './NumberField.svelte';
	import StartButton from './StartButton.svelte';

	// AUTO (S7). AUTO follows the chamber target of the printer during a print. A printer with no
	// chamber target gets the filament zone, and the bed preheat as the fallback (D27).
	// "Arm AUTO" is the start button. While AUTO is armed, the panel has no second "Arm AUTO":
	// the policy sets the heater target to 0 at each arm, so a second arm can stop heat for one
	// tick. "Turn off" stops AUTO (D30).
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const PREHEAT_MIN_C = 30;
	const id = $props.id();

	const chamberTarget = $derived(doc.printer.chamber_target_available);
	const helper = $derived(doc.printer.klipper_helper_present);
	const armed = $derived(doc.mode === 'auto');

	let usePreheat = $state(untrack(() => doc.params.auto.bed_preheat.enabled));
	let preheatC: number | null = $state(untrack(() => doc.params.auto.bed_preheat.target_c));
	let preheatError: string | null = $state(null);
	let preheatInput: HTMLInputElement | undefined = $state();
	const preheatRule = $derived({
		min: PREHEAT_MIN_C,
		max: doc.target.maximum_c,
		integer: false
	});

	function build() {
		// With a chamber target, AUTO keeps its remembered bed preheat (C7).
		if (chamberTarget) return { name: 'auto' as const };
		const c = checkNumber(preheatC, preheatRule, formatTemperature);
		preheatError = c.ok ? null : c.error;
		if (!c.ok) {
			preheatInput?.focus();
			return null;
		}
		return { name: 'auto' as const, bed_preheat: { enabled: usePreheat, target_c: c.value } };
	}

	const saved = $derived(doc.params.auto.bed_preheat);
</script>

<div class="panel">
	<p>{chamberTarget ? t('auto.chamber_target') : t('auto.filament_zone')}</p>
	{#if armed && doc.status.follow !== 'none'}
		<p>{t(FOLLOW_KEYS[doc.status.follow])}</p>
	{/if}
	{#if helper}
		<p id="{id}-helper" class="notice">{t('auto.helper')}</p>
	{/if}
	{#if armed}
		<p class="armed">{t('auto.armed')}</p>
		{#if !chamberTarget}
			<p>
				{saved.enabled && saved.target_c !== null
					? t('auto.preheat_on', { target: formatTemperature(saved.target_c) })
					: t('auto.preheat_off')}
			</p>
		{/if}
	{:else if !chamberTarget}
		<div class="preheat">
			<label class="check">
				<input type="checkbox" bind:checked={usePreheat} />
				{t('auto.preheat_use')}
			</label>
			<p class="muted">{t('auto.preheat_hint')}</p>
			<NumberField
				label={t('auto.preheat_target')}
				hint={t('field.range', {
					min: formatTemperature(preheatRule.min),
					max: formatTemperature(preheatRule.max)
				})}
				min={preheatRule.min}
				max={preheatRule.max}
				step={0.5}
				error={preheatError}
				bind:value={preheatC}
				bind:input={preheatInput}
			/>
		</div>
	{/if}
	<StartButton
		label={t('auto.arm')}
		mode="auto"
		{doc}
		disabled={stale || helper}
		describedby={helper ? `${id}-helper` : undefined}
		{build}
		doneKey="result.auto"
		show={!armed}
	/>
</div>

<style>
	.panel,
	.preheat {
		display: grid;
		gap: 0.75rem;
	}

	.check {
		display: flex;
		align-items: center;
		gap: 0.5rem;
		min-height: 2.75rem;
		font-weight: 600;
	}

	.check input {
		width: 1.25rem;
		height: 1.25rem;
		margin: 0;
		accent-color: var(--accent);
	}

	.notice {
		padding: 0.5rem 0.75rem;
		background: var(--notice-bg);
		border: 1px solid var(--border);
		border-radius: 0.375rem;
	}

	.armed {
		font-weight: 700;
	}
</style>
