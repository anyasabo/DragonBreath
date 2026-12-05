<script lang="ts">
	import type { Schemas } from '../api/client';
	import { t } from '../lib/i18n';
	import StartButton from './StartButton.svelte';

	// AUTO (S7): "Arm AUTO" arms the mode. AUTO heats when the printer prints with a target.
	let { doc, stale }: { doc: Schemas['State']; stale: boolean } = $props();
</script>

<div class="panel">
	<StartButton
		label={t('auto.arm')}
		mode="auto"
		{doc}
		disabled={stale}
		build={() => ({ name: 'auto' })}
		doneKey="result.auto"
	/>
</div>
