<script lang="ts">
	import type { Schemas } from '../api/client';
	import { clock } from '../lib/clock.svelte';
	import { formatClock, formatDuration, formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';
	import { runEnd } from '../lib/run';
	import {
		ACTION_KEYS,
		MODE_KEYS,
		REASON_KEYS,
		REGULATION_KEYS,
		SENSOR_KEYS,
		TARGET_KEYS
	} from '../lib/labels';

	// The four values of the brief (CLAUDE.md): the mode, the action, the target with its source
	// and the reason for no heat. Only the fields of the device (C4), never a guess.
	// Review 4.1: the temperatures are together at the top (the chamber, the target and the
	// heater element). A value shows only when it tells something: with the mode Off, the
	// action "Off", "No target" and the reason "The mode is Off." repeat the mode, and with no
	// reason, nothing stops the heat.
	let { doc, receivedAt, stale }: { doc: Schemas['State']; receivedAt: number; stale: boolean } =
		$props();

	/** The text of a sensor: its temperature, or why it has no reading. */
	function reading(s: Schemas['Sensor']): string {
		if (s.status === 'ok' && s.temperature_c !== null) return formatTemperature(s.temperature_c);
		return t('sensor.no_reading', { why: t(SENSOR_KEYS[s.status === 'ok' ? 'uninit' : s.status]) });
	}

	/**
	 * The chamber value is the temperature that the controller regulates on, with its source:
	 * the printer value in AUTO with a printer that sends it, else the chamber sensor of the
	 * heater. Thus the value agrees with the target and the action ("At target, heater off").
	 */
	const regulation = $derived.by(() => {
		const r = doc.heater.regulation;
		const text =
			r.temperature_c !== null
				? formatTemperature(r.temperature_c)
				: r.source === 'chamber_sensor'
					? reading(doc.sensors.chamber)
					: t('regulation.no_reading');
		return { text, ok: r.temperature_c !== null, source: t(REGULATION_KEYS[r.source]) };
	});
	/** The chamber sensor of the heater is a second value when the printer value regulates. */
	const sensorRow = $derived(doc.heater.regulation.source !== 'chamber_sensor');

	const target = $derived.by(() => {
		const c = doc.target.effective_c;
		if (doc.target.source === 'none' || c === null || c <= 0) return null;
		return { value: formatTemperature(c), source: t(TARGET_KEYS[doc.target.source]) };
	});
	/** A mode with no heat: the target row tells nothing. */
	const noHeat = $derived(doc.mode === 'off' || doc.mode === 'fan_only');
	const action = $derived(t(ACTION_KEYS[doc.status.action]));
	const reason = $derived(
		// The reasons that only repeat the mode.
		doc.status.reason === null ||
			doc.status.reason === 'mode_off' ||
			doc.status.reason === 'mode_fan_only'
			? null
			: t(REASON_KEYS[doc.status.reason])
	);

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
	<!-- The action is a live region that is always in the page, also when its row is hidden.
		It has the label, and the visible row is hidden from a screen reader: it reads the action
		once. -->
	<p class="visually-hidden" role="status">{t('status.action_live', { action })}</p>
	<dl class="temperatures">
		<div>
			<dt>{t('status.chamber')}</dt>
			<dd>
				<span class={regulation.ok ? 'big' : 'value'}>{regulation.text}</span>
				<span class="source">{regulation.source}</span>
			</dd>
		</div>
		{#if sensorRow}
			<div>
				<dt>{t('regulation.chamber_sensor')}</dt>
				<dd><span class="value">{reading(doc.sensors.chamber)}</span></dd>
			</div>
		{/if}
		{#if target !== null || !noHeat}
			<div>
				<dt>{t('status.target')}</dt>
				<dd>
					{#if target === null}
						<span class="value">{t('status.no_target')}</span>
					{:else}
						<span class="value">{target.value}</span>
						<span class="source">{target.source}</span>
					{/if}
				</dd>
			</div>
		{/if}
		<div>
			<dt>{t('status.ptc')}</dt>
			<dd><span class="value">{reading(doc.sensors.ptc)}</span></dd>
		</div>
	</dl>
	<dl class="rows">
		<div>
			<dt>{t('status.mode')}</dt>
			<dd>{t(MODE_KEYS[doc.mode])}</dd>
		</div>
		{#if doc.status.action !== 'off'}
			<div aria-hidden="true">
				<dt>{t('status.action')}</dt>
				<dd>{action}</dd>
			</div>
		{/if}
		{#if reason !== null}
			<div>
				<dt>{t('status.reason')}</dt>
				<dd>{reason}</dd>
			</div>
		{/if}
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
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}

	.last-known {
		font-weight: 700;
	}

	dl {
		display: grid;
		margin: 0;
	}

	dd {
		margin: 0;
		font-weight: 600;
	}

	dt {
		color: var(--muted);
	}

	/* The temperatures side by side, each with its label over it. With large text or a narrow
	   phone, they wrap. */
	.temperatures {
		display: flex;
		flex-wrap: wrap;
		gap: 0.5rem 1rem;
		align-items: start;
	}

	/* A small basis: the three values fit in one row of a card, and a long source wraps under
	   its value. A value never gets narrower than its longest word. */
	.temperatures > div {
		flex: 1 1 7rem;
	}

	.temperatures dd {
		display: grid;
	}

	.value {
		font-size: 1.5rem;
		font-weight: 700;
		line-height: 1.2;
	}

	.big {
		font-size: 2.5rem;
		font-weight: 700;
		line-height: 1.1;
	}

	.source {
		font-size: 0.875rem;
		font-weight: 400;
		color: var(--muted);
	}

	.rows > div {
		display: grid;
		grid-template-columns: minmax(0, 7rem) minmax(0, 1fr);
		gap: 1rem;
		padding: 0.5rem 0;
		border-top: 1px solid var(--border);
	}
</style>
