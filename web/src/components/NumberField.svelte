<script lang="ts">
	import { t } from '../lib/i18n';
	// A number field with a visible label, its range as text and its error (S6, S8).
	let {
		label,
		hint,
		min,
		max,
		step,
		error,
		disabled = false,
		help,
		value = $bindable(),
		input = $bindable()
	}: {
		label: string;
		hint: string;
		min: number;
		max: number;
		step: number;
		error: string | null;
		disabled?: boolean;
		/** A longer text under the range: what the setting does. */
		help?: string | undefined;
		value: number | null;
		/** The input element, so that the panel can focus a field with an error. */
		input?: HTMLInputElement | undefined;
	} = $props();

	const id = $props.id();
</script>

<div class="field">
	<label for={id}>{label}</label>
	<input
		{id}
		type="number"
		inputmode="decimal"
		{min}
		{max}
		{step}
		{disabled}
		bind:value
		bind:this={input}
		aria-describedby="{id}-hint{error === null ? '' : ` ${id}-error`}"
		aria-invalid={error !== null}
	/>
	<p id="{id}-hint" class="muted">
		{help === undefined ? hint : t('field.hint_help', { hint, help })}
	</p>
	{#if error !== null}
		<p id="{id}-error" class="error">{error}</p>
	{/if}
</div>

<style>
	.field {
		display: grid;
		gap: 0.25rem;
		align-content: start;
	}

	label {
		font-weight: 600;
	}

	input {
		width: min(8rem, 100%);
	}

	.error {
		color: var(--danger);
		font-weight: 600;
	}
</style>
