<script lang="ts" generics="B extends object, T">
	import type { Snippet } from 'svelte';
	import { RequestRunner, type RequestResult } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { trackUnsaved } from '../lib/unsaved.svelte';
	import { t } from '../lib/i18n';
	import type { Schemas } from '../api/client';
	import CommandStatus from './CommandStatus.svelte';

	// One settings group (F1): a <form> with one Save. Save is active only after a change, and
	// it sends one request: `submit`, for example PATCH /api/v3/settings. The group shows the
	// values of the response. A field error of the device goes to `onfielderror`, and the
	// group puts it next to its field.
	let {
		id,
		title,
		dirty,
		build,
		submit,
		onsaved,
		onfielderror,
		onfailed,
		children,
		description,
		after,
		titleHidden = false
	}: {
		id: string;
		title: string;
		/** A field differs from the value of the device. */
		dirty: boolean;
		/**
		 * The patch, or null if a field is not valid (the group shows the error) or a dialog
		 * was cancelled.
		 */
		build: () => B | null | Promise<B | null>;
		submit: (body: B) => Promise<RequestResult<T>>;
		onsaved: (data: T) => void;
		onfielderror: (error: Schemas['Error']) => void;
		/** Each other failed save, for example to load the values of the device again. */
		onfailed?: (status: number) => void;
		children: Snippet;
		/** Text under the heading. */
		description?: Snippet;
		/** Controls after the form that the Save does not send: the theme, a device action. */
		after?: Snippet;
		/**
		 * The section has this group only, and its heading has the same text (D40). The heading
		 * stays for a screen reader and names the region.
		 */
		titleHidden?: boolean;
	} = $props();

	// An edit that is not saved: the page asks before it leaves the section (D40).
	trackUnsaved(
		() => title,
		() => dirty
	);

	const runner = new RequestRunner<T>(getLive(), {
		onResult: (r: RequestResult<T>) => {
			if (r.ok) onsaved(r.data);
			else if (r.error?.error === 'invalid_setting') onfielderror(r.error);
			else onfailed?.(r.status);
		}
	});

	async function save(): Promise<void> {
		const body = await build();
		if (body === null) return;
		await runner.send(() => submit(body), t('settings.saved'));
	}
</script>

<section class="card" aria-labelledby="{id}-title">
	<h3 id="{id}-title" tabindex="-1" class:visually-hidden={titleHidden}>{title}</h3>
	{@render description?.()}
	<form
		novalidate
		onsubmit={(e) => {
			e.preventDefault();
			void save();
		}}
	>
		{@render children()}
		<button type="submit" class="primary save" disabled={!dirty || runner.busy}>
			{t('settings.save')}
		</button>
	</form>
	<!-- After the form: the sign-in of CommandStatus is a form, and a form in a form is not
	     valid HTML. -->
	<CommandStatus {runner} />
	{@render after?.()}
</section>

<style>
	section,
	form {
		display: grid;
		gap: 1rem;
	}

	.save {
		justify-self: start;
	}
</style>
