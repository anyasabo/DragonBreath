<script lang="ts">
	import type { Connection } from '../lib/connection';
	import { clock } from '../lib/clock.svelte';
	import { formatSeconds } from '../lib/format';
	import { t } from '../lib/i18n';

	let { connection }: { connection: Connection } = $props();

	const text = $derived.by(() => {
		switch (connection.kind) {
			case 'connecting':
				return t('connection.connecting');
			case 'online':
				return t('connection.online');
			case 'stale':
				return t('connection.stale', {
					age: formatSeconds((clock.now - connection.since) / 1000)
				});
			case 'offline':
				return t('connection.offline');
			case 'sign_in':
				return t('connection.sign_in');
		}
	});
</script>

<p class="connection">{t('connection.status', { state: text })}</p>

<style>
	.connection {
		color: var(--muted);
	}
</style>
