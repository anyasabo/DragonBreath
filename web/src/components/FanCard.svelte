<script lang="ts">
	import type { Schemas } from '../api/client';
	import { CommandRunner } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import { FAN_REASON_KEYS } from '../lib/labels';
	import CommandStatus from './CommandStatus.svelte';

	// Fan only (S9): the fan runs with no heat (the command `filter`). The air always goes
	// through the filter, so the name tells what changes: the fan runs, the heater does not
	// heat. "Turn off" also stops it (ModeCard). The device starts it only while the heater is
	// idle, else it answers 409 `busy` (pb_policy_set_fan). The label tells the action, and the
	// line "Fan: …" tells the true state of the fan and why it runs (review 1.3).
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const runner = new CommandRunner(getLive(), (c) =>
		c.name === 'filter' && c.on ? 'result.fan_on' : 'result.fan_off'
	);
	const on = $derived(doc.fan.filter);
</script>

<section aria-labelledby="fan-title" class="card">
	<h2 id="fan-title">{t('fan.title')}</h2>
	<p>{t('fan.explain')}</p>
	<p class="state">{t('fan.state', { state: t(FAN_REASON_KEYS[doc.fan.reason]) })}</p>
	<div class="control">
		<!-- Not disabled while it sends: a disabled button loses the focus. A tap while it sends
			does nothing. -->
		<button
			type="button"
			disabled={stale}
			aria-disabled={runner.busy}
			onclick={() => {
				if (!runner.busy) void runner.run({ name: 'filter', on: !on });
			}}
		>
			{on ? t('fan.stop') : t('fan.start')}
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
</style>
