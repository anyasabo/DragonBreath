<script lang="ts">
	import type { Snippet } from 'svelte';
	import { t } from '../lib/i18n';

	// A modal <dialog> that asks before a command (S5). Escape and Cancel send nothing. The
	// focus starts on Cancel, so that Enter does not confirm by accident. When the dialog
	// closes, the browser puts the focus back on the control that opened it.
	// `ask` is bound by the parent: it opens the dialog and gives true for the confirm button.
	// With `word`, the confirm button works only after the person types the word (a factory
	// reset, F5). `cancel` names the cancel button, for example "Stay" (D40).
	let {
		title,
		confirm,
		children,
		word,
		cancel: cancelText = t('confirm.cancel'),
		ask = $bindable()
	}: {
		title: string;
		confirm: string;
		children: Snippet;
		word?: string;
		cancel?: string;
		ask?: (() => Promise<boolean>) | undefined;
	} = $props();

	const id = $props.id();
	let dialog: HTMLDialogElement | undefined = $state();
	let cancel: HTMLButtonElement | undefined = $state();
	let resolve: ((ok: boolean) => void) | null = null;
	let typed = $state('');
	let wordError = $state(false);
	let wordInput: HTMLInputElement | undefined = $state();

	ask = (): Promise<boolean> => {
		typed = '';
		wordError = false;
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
	{#if word !== undefined}
		<div class="word">
			<label for="{id}-word">{t('confirm.type_word', { word })}</label>
			<input
				id="{id}-word"
				type="text"
				autocomplete="off"
				autocapitalize="none"
				spellcheck="false"
				bind:value={typed}
				bind:this={wordInput}
				aria-invalid={wordError}
				aria-describedby={wordError ? `${id}-word-error` : undefined}
			/>
			{#if wordError}
				<p id="{id}-word-error" class="error">{t('confirm.word_error', { word })}</p>
			{/if}
		</div>
	{/if}
	<div class="buttons">
		<button
			type="button"
			class="primary"
			onclick={() => {
				if (word !== undefined && typed.trim() !== word) {
					wordError = true;
					wordInput?.focus();
					return;
				}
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
			{cancelText}
		</button>
	</div>
</dialog>

<style>
	.word {
		display: grid;
		gap: 0.25rem;
		margin-bottom: 1rem;
	}

	.word label {
		font-weight: 600;
	}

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
