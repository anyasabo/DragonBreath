<script lang="ts">
	// A number field with a visible label, its range as text and its error (S6, S8).
	let {
		label,
		hint,
		min,
		max,
		step,
		error,
		disabled = false,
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
	<p id="{id}-hint" class="muted">{hint}</p>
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
		width: 8rem;
	}

	.error {
		color: var(--danger);
		font-weight: 600;
	}
</style>
