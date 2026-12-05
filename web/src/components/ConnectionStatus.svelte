<script lang="ts">
	import type { Connection } from '../lib/connection';
	import { clock } from '../lib/clock.svelte';
	import { formatSeconds } from '../lib/format';
	import { t } from '../lib/i18n';

	let { connection }: { connection: Connection } = $props();

	// Only the kind is a live region: a screen reader announces a change of the kind, not the
	// age that changes each second.
	const KIND_KEYS = {
		connecting: 'connection.connecting',
		online: 'connection.online',
		stale: 'connection.stale',
		offline: 'connection.offline',
		sign_in: 'connection.sign_in'
	} as const;
	const age = $derived(
		connection.kind === 'stale'
			? t('connection.age', { age: formatSeconds((clock.now - connection.since) / 1000) })
			: ''
	);
</script>

<p class="connection">
	{t('connection.label')}
	<span role="status">{t(KIND_KEYS[connection.kind])}</span>{age}
</p>

<style>
	.connection {
		color: var(--muted);
	}
</style>
