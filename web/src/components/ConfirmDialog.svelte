<script lang="ts">
	import type { Snippet } from 'svelte';
	import { t } from '../lib/i18n';

	// A modal <dialog> that asks before a command (S5). Escape and Cancel send nothing. The
	// focus starts on Cancel, so that Enter does not confirm by accident. When the dialog
	// closes, the browser puts the focus back on the control that opened it.
	// `ask` is bound by the parent: it opens the dialog and gives true for the confirm button.
	let {
		title,
		confirm,
		children,
		ask = $bindable()
	}: {
		title: string;
		confirm: string;
		children: Snippet;
		ask?: (() => Promise<boolean>) | undefined;
	} = $props();

	const id = $props.id();
	let dialog: HTMLDialogElement | undefined = $state();
	let cancel: HTMLButtonElement | undefined = $state();
	let resolve: ((ok: boolean) => void) | null = null;

	ask = (): Promise<boolean> => {
		dialog?.showModal();
		cancel?.focus();
		return new Promise((r) => {
			resolve = r;
		});
	};

	function finish(ok: boolean): void {
		resolve?.(ok);
		resolve = null;
		dialog?.close();
	}
</script>

<dialog
	bind:this={dialog}
	aria-labelledby="{id}-title"
	aria-describedby="{id}-text"
	onclose={() => {
		finish(false);
	}}
>
	<h2 id="{id}-title">{title}</h2>
	<div id="{id}-text">{@render children()}</div>
	<div class="buttons">
		<button
			type="button"
			class="primary"
			onclick={() => {
				finish(true);
			}}
		>
			{confirm}
		</button>
		<button
			type="button"
			bind:this={cancel}
			onclick={() => {
				finish(false);
			}}
		>
			{t('confirm.cancel')}
		</button>
	</div>
</dialog>

<style>
	dialog {
		max-width: min(28rem, calc(100vw - 2rem));
		padding: 1.25rem;
		border: 1px solid var(--border);
		border-radius: 0.5rem;
		background: var(--surface);
		color: var(--text);
	}

	dialog[open] {
		display: grid;
		gap: 0.75rem;
	}

	dialog::backdrop {
		background: rgb(0 0 0 / 50%);
	}

	.buttons {
		display: flex;
		flex-wrap: wrap;
		gap: 0.5rem;
	}
</style>
