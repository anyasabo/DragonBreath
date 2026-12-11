<script lang="ts">
	import { sectionHref } from '../lib/route';
	import { tick } from 'svelte';
	import type { Schemas } from '../api/client';
	import { banners, cleanRestart, firstHeatAction } from '../lib/attention';
	import { CommandRunner } from '../lib/command.svelte';
	import type { Connection } from '../lib/connection';
	import { getLive } from '../lib/context';
	import { faultCause } from '../lib/fault';
	import { formatClock } from '../lib/format';
	import { t } from '../lib/i18n';
	import { BOOT_RESULT_KEYS, MODE_KEYS, RESET_REASON_KEYS } from '../lib/labels';
	import { hideRestart, modeView, ui } from '../lib/ui.svelte';
	import CommandStatus from './CommandStatus.svelte';

	// The banners of things that need attention (S10), at the top of the dashboard. Each has a
	// text and one control. A banner never sends a heat command: "Set up AUTO" only opens the
	// AUTO panel. `role="alert"` for a fault, `role="status"` for the others.
	let {
		doc,
		stale,
		connection,
		receivedAt
	}: { doc: Schemas['State']; stale: boolean; connection: Connection; receivedAt: number } =
		$props();

	const live = getLive();
	const clearFault = new CommandRunner(live, () => 'result.clear_fault');
	let outcome: HTMLElement | undefined = $state();

	const list = $derived(
		banners(doc).filter((b) => b !== 'restart' || ui.hiddenRestart !== doc.boot_id)
	);
	// The sign-in form tells its own state: no stale banner with it.
	const showStale = $derived(stale && connection.kind !== 'sign_in');
	const restartAt = $derived(formatClock(new Date(receivedAt - doc.boot.uptime_s * 1000)));
	const firstHeat = $derived(firstHeatAction(doc.first_heat));

	// With stale data, a banner tells the last known state in the past tense, with its time.
	const at = $derived(formatClock(new Date(receivedAt)));
	const staleText = $derived(
		connection.kind === 'offline'
			? t('banner.offline', { time: at })
			: t('banner.stale', { time: at })
	);
	const printText = $derived.by(() => {
		const mode = t(MODE_KEYS[doc.mode]);
		const material = doc.printer.material;
		if (stale) {
			return material === null
				? t('banner.print_stale', { time: at, mode })
				: t('banner.print_material_stale', { time: at, material, mode });
		}
		return material === null
			? t('banner.print', { mode })
			: t('banner.print_material', { material, mode });
	});
	const faultText = $derived(
		stale
			? t('fault.stopped_stale', { time: at, cause: faultCause(doc.safety) })
			: t('fault.stopped', { cause: faultCause(doc.safety) })
	);
	const restartText = $derived(
		`${t('banner.restart', {
			time: restartAt,
			cause: t(RESET_REASON_KEYS[doc.boot.reset_reason])
		})} ${t(BOOT_RESULT_KEYS[doc.boot.boot_mode_result])}`
	);
	const firstHeatText = $derived(
		firstHeat === 'no_rise' ? t('banner.no_rise') : t('banner.wrong_roles')
	);
	/** The text of the banners that are not alerts, for the one live region. */
	const announce = $derived(
		[
			showStale ? staleText : '',
			list.includes('print') ? printText : '',
			list.includes('restart') ? restartText : '',
			list.includes('first_heat') ? firstHeatText : ''
		]
			.filter((x) => x !== '')
			.join(' ')
	);

	// A cleared fault removes the banner and its button: this command, a sign-in, or a state
	// from the stream after an other client cleared it. If the focus was in the banner, it goes
	// to the outcome (after the banners) if it has a text, else to the heading of the place.
	// Else it goes to <body>, and a keyboard or screen reader user loses the place.
	let faultShown = false;
	$effect(() => {
		const shown = list.includes('fault');
		if (faultShown && !shown && document.activeElement === document.body) {
			const text = outcome?.textContent.trim() ?? '';
			(text !== '' ? outcome : document.getElementById('dashboard-title'))?.focus();
		}
		faultShown = shown;
	});

	// Show the AUTO panel and put the focus on its tab. Nothing is sent (D13).
	async function setUpAuto(): Promise<void> {
		modeView.selected = 'auto';
		await tick();
		document.getElementById('mode-tab-auto')?.focus();
	}
</script>

<!-- One live region that is always in the page: a region that appears with its text is not
	announced by many screen readers. A fault is an alert, so it is not in this region. -->
<p class="visually-hidden" role="status">{announce}</p>
{#if list.length > 0 || showStale}
	<section class="banners" aria-label={t('banner.area')}>
		{#if showStale}
			<section class="banner notice" aria-labelledby="banner-stale">
				<h2 id="banner-stale">{t('banner.stale_title')}</h2>
				<p>{staleText}</p>
				<div>
					<button
						type="button"
						onclick={() => {
							live.retryNow();
						}}
					>
						{t('banner.retry')}
					</button>
				</div>
			</section>
		{/if}
		{#each list as b (b)}
			{#if b === 'inhibited'}
				<section class="banner danger" aria-labelledby="banner-inhibited">
					<h2 id="banner-inhibited">{t('inhibited.title')}</h2>
					<p role="alert">
						{stale ? t('inhibited.text_stale', { time: at }) : t('inhibited.text')}
					</p>
				</section>
			{:else if b === 'fault'}
				<section class="banner danger" aria-labelledby="banner-fault">
					<h2 id="banner-fault">{t('fault.title')}</h2>
					<p role="alert">{faultText}</p>
					<div>
						<button
							type="button"
							disabled={stale || clearFault.busy}
							onclick={() => void clearFault.run({ name: 'clear_fault' })}
						>
							{t('fault.clear')}
						</button>
					</div>
				</section>
			{:else if b === 'print'}
				<section class="banner notice" aria-labelledby="banner-print">
					<h2 id="banner-print">
						{stale ? t('banner.print_title_stale') : t('banner.print_title')}
					</h2>
					<p>{printText}</p>
					<div>
						<button type="button" onclick={() => void setUpAuto()}>
							{t('banner.set_up_auto')}
						</button>
					</div>
				</section>
			{:else if b === 'restart'}
				<!-- Information after a clean restart, a notice after a crash (review 4.7). -->
				<section
					class="banner {cleanRestart(doc.boot.reset_reason) ? 'info' : 'notice'}"
					aria-labelledby="banner-restart"
				>
					<h2 id="banner-restart">{t('banner.restart_title')}</h2>
					<p>{restartText}</p>
					<div>
						<button
							type="button"
							onclick={() => {
								hideRestart(doc.boot_id);
								// The button goes away: the focus goes to the heading of the place,
								// not to <body> (WCAG 2.4.3).
								document.getElementById('dashboard-title')?.focus();
							}}
						>
							{t('banner.hide')}
						</button>
					</div>
				</section>
			{:else}
				<section class="banner notice" aria-labelledby="banner-first-heat">
					<h2 id="banner-first-heat">{t('banner.first_heat_title')}</h2>
					<p>{firstHeatText}</p>
					<p><a class="alone" href={sectionHref('sensors')}>{t('banner.first_heat_link')}</a></p>
				</section>
			{/if}
		{/each}
	</section>
{/if}
<div class="outcome" tabindex="-1" bind:this={outcome}>
	<CommandStatus runner={clearFault} {doc} />
</div>

<style>
	.banners {
		display: grid;
		gap: 0.5rem;
	}

	/* No outcome: the live region stays in the page (not display: none, so that a later result
	   is announced), out of the grid of main, so that it adds no gap. */
	.outcome:not(:has(form, p:not(:empty))) {
		position: absolute;
		width: 1px;
		height: 1px;
		overflow: hidden;
		clip-path: inset(50%);
	}

	.outcome:focus {
		outline: none;
	}

	.banner {
		display: grid;
		gap: 0.5rem;
		padding: 1rem;
		background: var(--surface);
		border: 1px solid var(--border);
		border-left: 0.5rem solid var(--border);
		border-radius: 0.5rem;
	}

	.notice {
		background: var(--notice-bg);
	}

	.info {
		background: var(--info-bg);
		border-left-color: var(--accent);
	}

	.danger {
		background: var(--danger-bg);
		border-left-color: var(--danger);
	}
</style>
