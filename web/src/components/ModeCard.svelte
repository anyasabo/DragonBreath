<script lang="ts">
	import { untrack } from 'svelte';
	import { send, type Schemas } from '../api/client';
	import { commandBody, RequestRunner } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { t } from '../lib/i18n';
	import { FAN_REASON_KEYS, MODE_KEYS } from '../lib/labels';
	import { modeView, type StartMode } from '../lib/ui.svelte';
	import AutoPanel from './AutoPanel.svelte';
	import CommandStatus from './CommandStatus.svelte';
	import DryPanel from './DryPanel.svelte';
	import ManualPanel from './ManualPanel.svelte';

	// The mode card (S5, review 1.1). The top of the card is the true state: the device mode,
	// with "Turn off" next to it, because the person looks here to change the mode. Below it, the
	// tabs AUTO, Manual and Dry only show the panel of a mode and send nothing (WCAG 3.2.2): each
	// panel has one start button. "Turn off" is the one control that stops a mode.
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();

	const MODES: StartMode[] = ['auto', 'heat', 'dry'];
	const id = $props.id();

	// "Turn off" also works with stale data: a stale client can always stop the heat (C7: `off`
	// needs no revision). It shows while there is something to stop.
	//
	// "Turn off" stops the mode and also fan only (review 1.2). The command `off` does not change
	// fan only (pb_policy.c set_off_locked() keeps requested_fan_percent), and the person who
	// taps "Turn off" expects the fan to stop too. Thus the page sends `filter` off after `off`,
	// if the state after `off` still has fan only. A stop of fan only is always accepted and
	// needs no revision (pb_policy_set_fan()). The fan can still run after that: the cooldown
	// after heat, the fan band of a warm bed, or a fault. The result then tells it, so that
	// "Turned off." is never false while the fan runs.
	const live = getLive();
	const turnOff = new RequestRunner<Schemas['CommandResponse']>(live, {
		stateOf: (data) => data.state
	});
	const canTurnOff = $derived(stale || doc.mode !== 'off' || doc.fan.filter);

	function offText(state: Schemas['State']): string {
		// The reason, not `fan.on`: `fan.on` is the fan level of the last control tick, and it
		// can be one tick behind the response (pb_api_v3_json.c fan_reason()).
		return state.fan.reason !== 'off'
			? t('result.off_fan', { state: t(FAN_REASON_KEYS[state.fan.reason]) })
			: t('result.off');
	}

	async function turnOffAll(): Promise<void> {
		// One body for each command: a send after a sign-in repeats the same request IDs.
		const off = commandBody({ name: 'off' });
		const fanOff = commandBody({ name: 'filter', on: false });
		await turnOff.send(
			async () => {
				const r = await send('post', '/api/v3/command', off);
				if (!r.ok || !r.data.state.fan.filter) return r;
				live.apply(r.data.state);
				return send('post', '/api/v3/command', fanOff);
			},
			(data) => offText(data.state)
		);
	}

	// The tab follows the device mode until a person selects a tab. A change of the device mode
	// selects its tab again. With the mode Off, the AUTO tab shows.
	let shownMode = untrack(() => doc.mode);
	$effect.pre(() => {
		if (doc.mode !== shownMode) {
			shownMode = doc.mode;
			modeView.selected = null;
		}
	});
	const selected: StartMode = $derived(
		modeView.selected ?? (doc.mode === 'off' ? 'auto' : doc.mode)
	);

	// The tabs pattern of the ARIA Authoring Practices: one tab stop, the arrow keys, Home and
	// End move the focus and select the tab.
	const tabs: Partial<Record<StartMode, HTMLButtonElement>> = $state({});
	function onTabKey(e: KeyboardEvent, i: number): void {
		const last = MODES.length - 1;
		const next =
			e.key === 'ArrowRight'
				? (i + 1) % MODES.length
				: e.key === 'ArrowLeft'
					? (i + last) % MODES.length
					: e.key === 'Home'
						? 0
						: e.key === 'End'
							? last
							: null;
		if (next === null) return;
		e.preventDefault();
		const m = MODES[next] ?? 'auto';
		modeView.selected = m;
		tabs[m]?.focus();
	}

	// "Turn off" goes away with the mode. If the focus was on it, the focus goes to its result,
	// not to <body> (WCAG 2.4.3).
	let outcome: HTMLElement | undefined = $state();
	let offShown = untrack(() => canTurnOff);
	$effect(() => {
		const shown = canTurnOff;
		if (offShown && !shown && document.activeElement === document.body) outcome?.focus();
		offShown = shown;
	});
</script>

<section aria-labelledby="mode-title" class="card" id="mode-card">
	<h2 id="mode-title">{t('mode.title')}</h2>
	<div class="active" role="group" aria-labelledby="{id}-active">
		<p>
			<span id="{id}-active" class="muted">{t('mode.active_label')}</span>
			<span class="name">{t(MODE_KEYS[doc.mode])}</span>
		</p>
		{#if canTurnOff}
			<!-- Never disabled: `off` is idempotent, and a hung request must not block it. -->
			<button type="button" onclick={() => void turnOffAll()}>
				{t('status.turn_off')}
			</button>
		{/if}
		<div class="outcome" tabindex="-1" bind:this={outcome}>
			<CommandStatus runner={turnOff} {doc} />
		</div>
	</div>
	<h3 id="{id}-start">{t('mode.start')}</h3>
	<div class="tabs" role="tablist" aria-labelledby="{id}-start">
		{#each MODES as m, i (m)}
			<button
				type="button"
				role="tab"
				id="mode-tab-{m}"
				aria-selected={selected === m}
				aria-controls="{id}-panel"
				tabindex={selected === m ? 0 : -1}
				bind:this={tabs[m]}
				onclick={() => {
					modeView.selected = m;
				}}
				onkeydown={(e) => {
					onTabKey(e, i);
				}}
			>
				{t(MODE_KEYS[m])}
				{#if doc.mode === m}
					<span class="mark">{t('mode.active')}</span>
				{/if}
			</button>
		{/each}
	</div>
	<div id="{id}-panel" role="tabpanel" aria-labelledby="mode-tab-{selected}">
		{#if selected === 'auto'}
			<AutoPanel {doc} {stale} />
		{:else if selected === 'heat'}
			<ManualPanel {doc} {stale} />
		{:else}
			<DryPanel {doc} {stale} />
		{/if}
	</div>
</section>

<style>
	section {
		display: grid;
		gap: 1rem;
	}

	/* The device mode: a strong border at the left and large text, as the banners. */
	.active {
		display: grid;
		gap: 0.5rem;
		justify-items: start;
		padding: 0.75rem 1rem;
		border: 1px solid var(--border);
		border-left: 0.5rem solid var(--accent);
		border-radius: 0.375rem;
	}

	.active p {
		display: grid;
	}

	.name {
		font-size: 1.5rem;
		font-weight: 700;
		line-height: 1.2;
	}

	/* No outcome: the live region stays in the page, out of the grid, so that it adds no gap. */
	.outcome:not(:has(p:not(:empty))) {
		position: absolute;
		width: 1px;
		height: 1px;
		overflow: hidden;
		clip-path: inset(50%);
	}

	.outcome:focus {
		outline: none;
	}

	/* The tabs: a line under the row, and the selected tab has a thick underline and bold text,
	   as the places of the top bar. Not color alone. */
	.tabs {
		display: flex;
		flex-wrap: wrap;
		gap: 0.25rem;
		border-bottom: 1px solid var(--border);
	}

	[role='tab'] {
		border: 0;
		border-bottom: 3px solid transparent;
		border-radius: 0.375rem 0.375rem 0 0;
		background: none;
	}

	[role='tab'][aria-selected='true'] {
		border-bottom-color: var(--accent);
		font-weight: 700;
	}

	.mark {
		font-size: 0.875rem;
		font-weight: 400;
		color: var(--muted);
	}
</style>
