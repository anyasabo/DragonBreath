<script lang="ts">
	import type { Schemas } from '../api/client';
	import { CommandRunner } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import CommandStatus from './CommandStatus.svelte';
	import { clock } from '../lib/clock.svelte';
	import { formatClock, formatDuration, formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import { runEnd } from '../lib/run';
	import { ACTION_KEYS, MODE_KEYS, REASON_KEYS, SENSOR_KEYS, TARGET_KEYS } from '../lib/labels';

	// The four values of the brief (CLAUDE.md): the mode, the action, the target with its source
	// and the reason for no heat. Only the fields of the device (C4), never a guess.
	let { doc, receivedAt, stale }: { doc: Schemas['State']; receivedAt: number; stale: boolean } =
		$props();

	const chamber = $derived(doc.sensors.chamber);

	// "Turn off" is in all modes and also works with stale data: a stale client can always stop
	// the heat (C7: `off` needs no revision).
	const turnOff = new CommandRunner(getLive(), () => 'result.off');

	const target = $derived.by(() => {
		const c = doc.target.effective_c;
		if (doc.target.source === 'none' || c === null || c <= 0) return t('status.no_target');
		return t(TARGET_KEYS[doc.target.source], { target: formatTemperature(c) });
	});

	/** The end of a timed run: the device sends the seconds left when the page received it. */
	const runText = $derived.by(() => {
		const r = runEnd(receivedAt, doc.run.remaining_s, clock.now);
		if (r === null) return null;
		return t('status.run_end_value', {
			time: formatClock(new Date(r.end)),
			left: formatDuration(r.left)
		});
	});
</script>

<section aria-labelledby="status-title" class="card">
	<h2 id="status-title">{t('status.title')}</h2>
	{#if stale}
		<p class="last-known">{t('status.last_known')}</p>
	{/if}
	<p class="chamber">
		<span class="muted">{t('status.chamber')}</span>
		{#if chamber.status === 'ok' && chamber.temperature_c !== null}
			<span class="big">{formatTemperature(chamber.temperature_c)}</span>
		{:else}
			<span class="no-reading">
				{t('sensor.no_reading', {
					why: t(SENSOR_KEYS[chamber.status === 'ok' ? 'uninit' : chamber.status])
				})}
			</span>
		{/if}
	</p>
	<dl>
		<div>
			<dt>{t('status.mode')}</dt>
			<dd>{t(MODE_KEYS[doc.mode])}</dd>
		</div>
		<div>
			<dt>{t('status.action')}</dt>
			<dd><span role="status">{t(ACTION_KEYS[doc.status.action])}</span></dd>
		</div>
		<div>
			<dt>{t('status.target')}</dt>
			<dd>{target}</dd>
		</div>
		<div>
			<dt>{t('status.reason')}</dt>
			<dd>
				{doc.status.reason === null ? t('status.reason_none') : t(REASON_KEYS[doc.status.reason])}
			</dd>
		</div>
		{#if runText !== null}
			<div>
				<dt>{t('status.run_ends')}</dt>
				<dd>{runText}</dd>
			</div>
		{/if}
		{#if doc.run.next_mode !== null}
			<div>
				<dt>{t('status.after_run')}</dt>
				<dd>
					{doc.run.next_mode === 'auto'
						? t('status.after_run_auto')
						: t(MODE_KEYS[doc.run.next_mode])}
				</dd>
			</div>
		{/if}
	</dl>
	<div class="off">
		<!-- Never disabled: `off` is idempotent, and a hung request must not block it. -->
		<button type="button" onclick={() => void turnOff.run({ name: 'off' })}>
			{t('status.turn_off')}
		</button>
		<CommandStatus runner={turnOff} {doc} />
	</div>
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}

	.off {
		display: grid;
		gap: 0.5rem;
		justify-items: start;
	}

	.last-known {
		font-weight: 700;
	}

	.chamber {
		display: grid;
	}

	.big {
		font-size: 2.5rem;
		font-weight: 700;
		line-height: 1.1;
	}

	.no-reading {
		font-weight: 700;
	}

	dl {
		display: grid;
		margin: 0;
	}

	dl > div {
		display: grid;
		grid-template-columns: minmax(0, 7rem) minmax(0, 1fr);
		gap: 1rem;
		padding: 0.5rem 0;
		border-top: 1px solid var(--border);
	}

	dt {
		color: var(--muted);
	}

	dd {
		margin: 0;
		font-weight: 600;
	}
</style>
