<script lang="ts">
	import type { Schemas } from '../api/client';
	import { CommandRunner } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { faultCause } from '../lib/fault';
	import { t } from '../lib/i18n';
	import CommandStatus from './CommandStatus.svelte';

	// The banners of things that need attention (S10), at the top of the dashboard. A banner
	// never sends a heat command.
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const clearFault = new CommandRunner(getLive(), () => 'result.clear_fault');
	let outcome: HTMLElement | undefined = $state();

	// A cleared fault removes the banner and its button. The outcome stays after the banner,
	// and the focus goes to it.
	async function onClearFault(): Promise<void> {
		await clearFault.run({ name: 'clear_fault' });
		if (!doc.safety.fault_latched) outcome?.focus();
	}
</script>

<div class="banners">
	{#if doc.safety.inhibited}
		<section class="banner danger" aria-labelledby="banner-inhibited">
			<h2 id="banner-inhibited">{t('inhibited.title')}</h2>
			<p role="alert">{t('inhibited.text')}</p>
		</section>
	{:else if doc.safety.fault_latched}
		<section class="banner danger" aria-labelledby="banner-fault">
			<h2 id="banner-fault">{t('fault.title')}</h2>
			<p role="alert">{t('fault.stopped', { cause: faultCause(doc.safety) })}</p>
			<div>
				<button
					type="button"
					disabled={stale || clearFault.busy}
					onclick={() => void onClearFault()}
				>
					{t('fault.clear')}
				</button>
			</div>
		</section>
	{/if}
	<div class="outcome" tabindex="-1" bind:this={outcome}>
		<CommandStatus runner={clearFault} {doc} />
	</div>
</div>

<style>
	.banners {
		display: grid;
		gap: 0.5rem;
	}

	/* No banner and no outcome: the live region stays in the page, with no gap of the grid. */
	.banners:not(:has(section, form, p:not(:empty))) {
		margin-bottom: -1rem;
	}

	.outcome:focus {
		outline: none;
	}

	.banner {
		display: grid;
		gap: 0.5rem;
		padding: 1rem;
		border: 1px solid var(--border);
		border-radius: 0.5rem;
	}

	.danger {
		background: var(--danger-bg);
		border-left: 0.5rem solid var(--danger);
	}
</style>
