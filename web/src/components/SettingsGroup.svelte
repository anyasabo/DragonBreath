<script lang="ts">
	import type { Snippet } from 'svelte';
	import { send } from '../api/client';
	import { RequestRunner, type RequestResult } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import type { Settings, SettingsPatch } from '../lib/settings';
	import type { Schemas } from '../api/client';
	import CommandStatus from './CommandStatus.svelte';

	// One settings group (F1): a <form> with one Save. Save is active only after a change, and
	// it sends one PATCH /api/v3/settings. The group shows the values of the response. A field
	// error of the device goes to `onfielderror`, and the group puts it next to its field.
	let {
		id,
		title,
		dirty,
		build,
		onsaved,
		onfielderror,
		children,
		description
	}: {
		id: string;
		title: string;
		/** A field differs from the value of the device. */
		dirty: boolean;
		/**
		 * The patch, or null if a field is not valid (the group shows the error) or a dialog
		 * was cancelled.
		 */
		build: () => SettingsPatch | null | Promise<SettingsPatch | null>;
		onsaved: (settings: Settings) => void;
		onfielderror: (error: Schemas['Error']) => void;
		children: Snippet;
		/** Text under the heading. */
		description?: Snippet;
	} = $props();

	const runner = new RequestRunner<Settings>(getLive(), {
		onResult: (r: RequestResult<Settings>) => {
			if (r.ok) onsaved(r.data);
			else if (r.error?.error === 'invalid_setting') onfielderror(r.error);
		}
	});

	async function save(): Promise<void> {
		const patch = await build();
		if (patch === null) return;
		await runner.send(() => send('patch', '/api/v3/settings', patch), t('settings.saved'));
	}
</script>

<section class="card" aria-labelledby="{id}-title">
	<h2 id="{id}-title">{title}</h2>
	{@render description?.()}
	<form
		novalidate
		onsubmit={(e) => {
			e.preventDefault();
			void save();
		}}
	>
		{@render children()}
		<div class="save">
			<button type="submit" class="primary" disabled={!dirty || runner.busy}>
				{t('settings.save')}
			</button>
			<CommandStatus {runner} />
		</div>
	</form>
</section>

<style>
	section,
	form {
		display: grid;
		gap: 1rem;
	}

	.save {
		display: grid;
		gap: 0.5rem;
		justify-items: start;
	}
</style>
