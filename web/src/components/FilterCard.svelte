<script lang="ts">
	import type { Schemas } from '../api/client';
	import { CommandRunner } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import CommandStatus from './CommandStatus.svelte';

	// The filter (S9): the blower runs with no heat. It is apart from the mode: "Turn off" does
	// not change it (pb_policy_set_fan). The device starts it only while the heater is idle, else
	// it answers 409 `busy`. A toggle button: the label stays, aria-pressed and the text "Filter:
	// on" tell the state.
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const runner = new CommandRunner(getLive(), (c) =>
		c.name === 'filter' && c.on ? 'result.filter_on' : 'result.filter_off'
	);
	const on = $derived(doc.fan.filter);
</script>

<section aria-labelledby="filter-title" class="card">
	<h2 id="filter-title">{t('filter.title')}</h2>
	<p>{t('filter.explain')}</p>
	<p class="state">{on ? t('filter.on') : t('filter.off')}</p>
	<div class="control">
		<button
			type="button"
			aria-pressed={on}
			disabled={stale || runner.busy}
			onclick={() => void runner.run({ name: 'filter', on: !on })}
		>
			{t('filter.run')}
		</button>
		<CommandStatus {runner} {doc} />
	</div>
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}

	.control {
		display: grid;
		justify-items: start;
		gap: 0.5rem;
	}

	.state {
		font-weight: 700;
	}

	button[aria-pressed='true'] {
		border: 2px solid var(--accent);
		font-weight: 700;
	}
</style>
