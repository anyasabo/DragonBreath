<script lang="ts">
	import type { Schemas } from '../api/client';
	import {
		chamberAxis,
		chamberSegments,
		summary,
		targetSteps,
		timeDomain,
		timeTicks,
		type Sample
	} from '../lib/chart';
	import { clock } from '../lib/clock.svelte';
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
	const domain = $derived(timeDomain(samples, clock.now));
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
	/**
	 * A label at an edge of the plot ends at its tick, so that it stays on the screen. A large
	 * text size (WCAG 1.4.4) makes a centered label wider than the free space at the edge.
	 */
	const tickAnchor = (time: number): 'start' | 'middle' | 'end' => {
		const f = (time - domain.from) / Math.max(domain.to - domain.from, 1);
		return f > 0.9 ? 'end' : f < 0.1 ? 'start' : 'middle';
	};

	const last = $derived.by(() => {
		const s = samples.findLast((v) => v.chamber !== null);
		return s === undefined || s.chamber === null ? null : { t: s.t, chamber: s.chamber };
	});

	const segments = $derived(chamberSegments(samples));
	/** The chamber line. A sample with no reading or a gap in the data breaks the line. */
	const chamberPath = $derived(
		segments
			.map((seg) =>
				seg
					.map((p, i) => `${i === 0 ? 'M' : 'L'}${x(p.t).toFixed(1)},${y(p.chamber).toFixed(1)}`)
					.join('')
			)
			.join('')
	);
	/** A part of the chamber line with one sample has no length: it is a dot. */
	const chamberDots = $derived(segments.flatMap((seg) => (seg.length === 1 ? seg : [])));

	/** A part of the target line this short is also a mark of the legend width. */
	const MIN_MARK_PX = 12;
	/** The target as a step line: it holds its value until the next sample, and until now. */
	const targetPath = $derived(
		targetSteps(samples, domain.to)
			.map((seg) => {
				const first = seg[0];
				const end = seg.at(-1);
				if (first === undefined || end === undefined) return '';
				const line = seg
					.map((p, i) => `${i === 0 ? 'M' : 'L'}${x(p.t).toFixed(1)},${y(p.c).toFixed(1)}`)
					.join('');
				// The first sample of a target ends at the right side: the line has almost no
				// length yet, so a short mark shows the value.
				if (x(end.t) - x(first.t) >= MIN_MARK_PX) return line;
				const ey = y(end.c).toFixed(1);
				return `M${(x(end.t) - MIN_MARK_PX).toFixed(1)},${ey}H${x(end.t).toFixed(1)}`;
			})
			.join('')
	);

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
						<text x={x(tick)} y={HEIGHT - 6} text-anchor={tickAnchor(tick)}>
							{formatClock(new Date(tick))}
						</text>
					</g>
				{/each}
				{#if targetPath !== ''}
					<path class="target" d={targetPath} />
				{/if}
				<path class="chamber" d={chamberPath} />
				{#each chamberDots as p (p.t)}
					<circle class="chamber" cx={x(p.t)} cy={y(p.chamber)} r="4" />
				{/each}
				<!-- The last value: a dot, also when the line has only one sample. -->
				{#if last !== null}
					<circle class="chamber" cx={x(last.t)} cy={y(last.chamber)} r="4" />
				{/if}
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

	circle.chamber {
		fill: var(--chart-chamber);
	}

	path.target {
		stroke: var(--chart-target);
		stroke-dasharray: 6 4;
	}

	.legend {
		display: flex;
		flex-wrap: wrap;
		gap: 0.25rem 1.5rem;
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
