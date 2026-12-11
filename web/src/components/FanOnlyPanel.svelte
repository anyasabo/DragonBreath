<script lang="ts">
	import type { Schemas } from '../api/client';
	import { t } from '../lib/i18n';
	import { FAN_REASON_KEYS } from '../lib/labels';
	import StartButton from './StartButton.svelte';

	// Fan only (S9): a mode, as the fan_only mode of a Home Assistant climate entity. The fan runs
	// and the heater does not heat. The air always goes through the filter, so the name tells
	// what changes (review 3.7). "Turn off" stops it (ModeCard). The line "Fan: …" tells the true
	// state of the fan and why it runs (review 1.3), also the cool-down after heat, which no
	// command stops (pb_policy.h, pb_policy_set_fan_only()).
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();
</script>

<div class="panel">
	<p>{t('fan.explain')}</p>
	<p class="state">{t('fan.state', { state: t(FAN_REASON_KEYS[doc.fan.reason]) })}</p>
	<StartButton
		label={t('fan.start')}
		mode="fan_only"
		{doc}
		disabled={stale}
		build={() => ({ name: 'fan_only' as const })}
		doneKey="result.fan_on"
		show={doc.mode !== 'fan_only'}
	/>
</div>

<style>
	.panel {
		display: grid;
		gap: 0.75rem;
	}

	.state {
		font-weight: 700;
	}
</style>
