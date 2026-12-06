<script lang="ts">
	import { untrack } from 'svelte';
	import type { Schemas } from '../api/client';
	import { t } from '../lib/i18n';
	import { MODE_KEYS } from '../lib/labels';
	import { modeView } from '../lib/ui.svelte';
	import AutoPanel from './AutoPanel.svelte';
	import DryPanel from './DryPanel.svelte';
	import ManualPanel from './ManualPanel.svelte';

	// The mode control (S5). A radio shows the panel of a mode and sends nothing: the arrow
	// keys move the selection of a radio group (WCAG 3.2.2). "Turn off" in the status card is
	// the one control that stops a mode. Each panel has one start button.
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const MODES: Schemas['Mode'][] = ['off', 'auto', 'heat', 'dry'];

	// The selection follows the device mode until a person selects a radio. A change of the
	// device mode selects its radio again.
	let shownMode = untrack(() => doc.mode);
	$effect.pre(() => {
		if (doc.mode !== shownMode) {
			shownMode = doc.mode;
			modeView.selected = null;
		}
	});
	const selected = $derived(modeView.selected ?? doc.mode);
</script>

<section aria-labelledby="mode-title" class="card" id="mode-card">
	<h2 id="mode-title">{t('mode.title')}</h2>
	<fieldset>
		<legend>{t('mode.select')}</legend>
		<div class="options">
			{#each MODES as m (m)}
				<label class="option">
					<input
						type="radio"
						name="mode"
						value={m}
						checked={selected === m}
						onchange={() => {
							modeView.selected = m;
						}}
					/>
					<span>{t(MODE_KEYS[m])}</span>
					{#if doc.mode === m}
						<span class="active">{t('mode.active')}</span>
					{/if}
				</label>
			{/each}
		</div>
	</fieldset>
	{#if selected === 'off'}
		<p>
			{doc.mode === 'off'
				? t('mode.off_panel')
				: t('mode.off_panel_active', { mode: t(MODE_KEYS[doc.mode]) })}
		</p>
	{:else if selected === 'auto'}
		<AutoPanel {doc} {stale} />
	{:else if selected === 'heat'}
		<ManualPanel {doc} {stale} />
	{:else}
		<DryPanel {doc} {stale} />
	{/if}
</section>

<style>
	section {
		display: grid;
		gap: 1rem;
		container-type: inline-size;
	}

	fieldset {
		margin: 0;
		padding: 0;
		border: 0;
	}

	legend {
		margin-bottom: 0.5rem;
		font-weight: 600;
	}

	.options {
		display: grid;
		grid-template-columns: repeat(2, minmax(0, 1fr));
		gap: 0.5rem;
	}

	@container (min-width: 30rem) {
		.options {
			grid-template-columns: repeat(4, minmax(0, 1fr));
		}
	}

	.option {
		display: flex;
		flex-wrap: wrap;
		align-items: center;
		gap: 0.25rem 0.5rem;
		min-height: 2.75rem;
		padding: 0.5rem 0.75rem;
		border: 1px solid var(--border);
		border-radius: 0.375rem;
		cursor: pointer;
	}

	/* The selected radio: a thicker border and bold text, and the dot of the radio. */
	.option:has(input:checked) {
		border: 2px solid var(--accent);
		font-weight: 700;
	}

	.option:has(input:focus-visible) {
		outline: 3px solid var(--focus);
		outline-offset: 2px;
	}

	input {
		width: 1.25rem;
		height: 1.25rem;
		margin: 0;
		accent-color: var(--accent);
	}

	input:focus-visible {
		outline: none;
	}

	.active {
		font-size: 0.875rem;
		font-weight: 400;
		color: var(--muted);
	}
</style>
