<script lang="ts">
	import type { Snippet } from 'svelte';
	import type { Schemas } from '../api/client';
	import { CommandRunner, type Command } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t, type PlainKey } from '../lib/i18n';
	import { MODE_KEYS } from '../lib/labels';
	import CommandStatus from './CommandStatus.svelte';
	import ConfirmDialog from './ConfirmDialog.svelte';

	// The one start button of a mode panel (S5). If the start replaces an active mode or run
	// (also a run of the same mode), a dialog asks first. The command has the revision of the state at the tap: if the
	// state changes while the dialog is open, the device answers 409.
	let {
		label,
		mode,
		doc,
		disabled,
		build,
		doneKey,
		extra,
		replaceText,
		describedby,
		show = true
	}: {
		label: string;
		mode: Exclude<Schemas['Mode'], 'off'>;
		doc: Schemas['State'];
		disabled: boolean;
		/** The command, or null if a field is not valid. */
		build: () => Command | null;
		doneKey: PlainKey;
		/** More text for the dialog. */
		extra?: Snippet;
		/** The first line of the dialog, in place of "This ends MODE." */
		replaceText?: string | undefined;
		/** The id of the text that tells why the button is disabled. */
		describedby?: string | undefined;
		/**
		 * false: no button, only the outcome. A panel hides its button after a start (AUTO
		 * armed), and the outcome of the start stays.
		 */
		show?: boolean;
	} = $props();

	const runner = new CommandRunner(getLive(), () => doneKey);
	let ask: (() => Promise<boolean>) | undefined = $state();
	const replaces = $derived(doc.mode !== 'off');

	async function start(): Promise<void> {
		const command = build();
		if (command === null) return;
		const revision = doc.revision;
		// No dialog yet: no start (fail closed).
		if (replaces && (ask === undefined || !(await ask()))) return;
		await runner.run(command, revision);
	}
</script>

<div class="start">
	{#if show}
		<button
			type="button"
			class="primary"
			disabled={disabled || runner.busy}
			aria-describedby={describedby}
			onclick={() => void start()}
		>
			{label}
		</button>
	{/if}
	<CommandStatus {runner} {doc} />
</div>

<ConfirmDialog bind:ask title={t('confirm.title', { action: label })} confirm={label}>
	<p>
		{replaceText ??
			(doc.mode === mode
				? t('confirm.restart', { mode: t(MODE_KEYS[doc.mode]) })
				: t('confirm.replace', { mode: t(MODE_KEYS[doc.mode]) }))}
	</p>
	{@render extra?.()}
</ConfirmDialog>

<style>
	.start {
		display: grid;
		gap: 0.5rem;
		justify-items: start;
	}
</style>
