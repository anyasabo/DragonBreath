<script lang="ts">
	import type { Schemas } from '../api/client';
	import { chamberAxis, summary, timeDomain, timeTicks, type Sample } from '../lib/chart';
	import { formatClock, formatTemperature } from '../lib/format';
	import { t } from '../lib/i18n';

	// The live chart (S11): a plain SVG. The chamber (a solid line) and the target (a dashed
	// step line) on one axis. The PTC is much hotter, so it is a number, not a line. The text
	// summary gives the same data to a screen reader: the SVG is hidden from it.
	let { doc, samples }: { doc: Schemas['State']; samples: readonly Sample[] } = $props();

	const TREND_KEYS = {
		rising: 'chart.rising',
		falling: 'chart.falling',
		steady: 'chart.steady'
	} as const;
	const HEIGHT = 180;
	const PAD = { left: 40, right: 8, top: 8, bottom: 24 };

	let width = $state(0);
	const axis = $derived(chamberAxis(samples));
	const domain = $derived(timeDomain(samples));
	const plotW = $derived(Math.max(width - PAD.left - PAD.right, 1));
	const plotH = HEIGHT - PAD.top - PAD.bottom;

	const x = (time: number): number =>
		PAD.left + ((time - domain.from) / Math.max(domain.to - domain.from, 1)) * plotW;
	const y = (c: number): number => PAD.top + (1 - (c - axis.min) / (axis.max - axis.min)) * plotH;

	const yTicks = $derived.by(() => {
		const step = axis.max - axis.min > 20 ? 10 : 5;
		const out: number[] = [];
		for (let c = Math.ceil(axis.min / step) * step; c <= axis.max; c += step) out.push(c);
		return out;
	});
	const xTicks = $derived(timeTicks(domain.from, domain.to));

	/** The chamber line. A sample with no reading breaks the line. */
	const chamberPath = $derived.by(() => {
		let d = '';
		let open = false;
		for (const s of samples) {
			if (s.chamber === null) {
				open = false;
				continue;
			}
			d += `${open ? 'L' : 'M'}${x(s.t).toFixed(1)},${y(s.chamber).toFixed(1)}`;
			open = true;
		}
		return d;
	});

	/** The target as a step line: it holds its value until the next sample. */
	const targetPath = $derived.by(() => {
		let d = '';
		let prev: number | null = null;
		for (const s of samples) {
			const px = x(s.t).toFixed(1);
			if (s.target === null) {
				prev = null;
				continue;
			}
			d +=
				prev === null
					? `M${px},${y(s.target).toFixed(1)}`
					: `L${px},${y(prev).toFixed(1)}L${px},${y(s.target).toFixed(1)}`;
			prev = s.target;
		}
		return d;
	});

	const text = $derived.by(() => {
		const sum = summary(samples);
		if (sum === null) return t('chart.no_reading');
		const values =
			sum.min === sum.max
				? formatTemperature(sum.min)
				: t('chart.range', { min: formatTemperature(sum.min), max: formatTemperature(sum.max) });
		return t('chart.summary', {
			since: formatClock(new Date(sum.since)),
			values,
			trend: t(TREND_KEYS[sum.trend])
		});
	});

	const ptc = $derived(
		doc.sensors.ptc.status === 'ok' && doc.sensors.ptc.temperature_c !== null
			? formatTemperature(doc.sensors.ptc.temperature_c)
			: t('chart.ptc_none')
	);
</script>

<section aria-labelledby="chart-title" class="card">
	<h2 id="chart-title">{t('chart.title')}</h2>
	<p>{text}</p>
	<div class="plot" bind:clientWidth={width}>
		{#if width > 0}
			<svg {width} height={HEIGHT} aria-hidden="true">
				{#each yTicks as c (c)}
					<g class="grid">
						<line x1={PAD.left} x2={width - PAD.right} y1={y(c)} y2={y(c)} />
						<text x={PAD.left - 6} y={y(c)} dy="0.35em" text-anchor="end">
							{formatTemperature(c)}
						</text>
					</g>
				{/each}
				{#each xTicks as tick (tick)}
					<g class="time-tick">
						<text x={x(tick)} y={HEIGHT - 6} text-anchor="middle">
							{formatClock(new Date(tick))}
						</text>
					</g>
				{/each}
				{#if targetPath !== ''}
					<path class="target" d={targetPath} />
				{/if}
				<path class="chamber" d={chamberPath} />
			</svg>
		{/if}
	</div>
	<ul class="legend">
		<li><span class="swatch chamber"></span>{t('status.chamber')}</li>
		<li><span class="swatch target"></span>{t('status.target')}</li>
	</ul>
	<p>{t('chart.ptc', { value: ptc })}</p>
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}

	.plot {
		min-width: 0;
	}

	svg {
		display: block;
		overflow: visible;
	}

	.grid line {
		stroke: var(--border);
		stroke-width: 1;
		opacity: 0.5;
	}

	text {
		fill: var(--muted);
		font-size: 0.75rem;
	}

	path {
		fill: none;
		stroke-width: 2.5;
		stroke-linejoin: round;
	}

	path.chamber {
		stroke: var(--chart-chamber);
	}

	path.target {
		stroke: var(--chart-target);
		stroke-dasharray: 6 4;
	}

	.legend {
		display: flex;
		gap: 1.5rem;
		margin: 0;
		padding: 0;
		list-style: none;
	}

	.legend li {
		display: flex;
		align-items: center;
		gap: 0.5rem;
	}

	/* The key: a solid line for the chamber, a dashed line for the target. Not color alone. */
	.swatch {
		width: 1.5rem;
		border-top: 3px solid var(--chart-chamber);
	}

	.swatch.target {
		border-top: 3px dashed var(--chart-target);
	}
</style>
