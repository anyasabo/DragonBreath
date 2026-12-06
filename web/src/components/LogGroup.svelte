<script lang="ts">
	import { LOCALE } from '../lib/locale';
	import { get, type Schemas } from '../api/client';
	import { errorText } from '../lib/command.svelte';
	import { t } from '../lib/i18n';
	import { entryTimes } from '../lib/logs';

	// The group "Event log" (F8): the notable events of GET /api/v3/logs, newest first, each
	// with a clock time, and the links to the pages of the firmware. The page loads the log
	// when the person asks: it is not live.
	let log: Schemas['Logs'] | null = $state(null);
	let receivedAt = 0;
	let error: string | null = $state(null);
	let busy = $state(false);

	async function load(): Promise<void> {
		busy = true;
		const r = await get('/api/v3/logs');
		busy = false;
		if (!r.ok) {
			error = errorText(r.status, r.error?.error ?? null);
			return;
		}
		error = null;
		receivedAt = Date.now();
		log = r.data;
	}

	const rows = $derived.by(() => {
		if (log === null) return [];
		const entries = log.entries;
		return entryTimes(log, receivedAt)
			.map((time, i) => ({ time, message: entries[i]?.message ?? '' }))
			.reverse();
	});
	const clock = new Intl.DateTimeFormat(LOCALE, {
		month: 'short',
		day: 'numeric',
		hour: 'numeric',
		minute: '2-digit',
		second: '2-digit'
	});

	const PAGES = [
		['/console', 'log.console'],
		['/diag', 'log.diag'],
		['/km-config', 'log.km_config'],
		['/metrics', 'log.metrics']
	] as const;
</script>

<section class="card" aria-labelledby="log-title">
	<h3 id="log-title" tabindex="-1">{t('log.title')}</h3>
	<p class="muted">{t('log.help')}</p>
	<div>
		<button type="button" disabled={busy} onclick={() => void load()}>
			{log === null ? t('log.show') : t('log.refresh')}
		</button>
	</div>
	{#if error !== null}
		<p role="alert">{t('log.load_failed', { error })}</p>
	{/if}
	{#if log !== null}
		{#if rows.length === 0}
			<p role="status">{t('log.empty')}</p>
		{:else}
			<table>
				<caption class="visually-hidden">{t('log.caption')}</caption>
				<thead>
					<tr><th scope="col">{t('log.time')}</th><th scope="col">{t('log.event')}</th></tr>
				</thead>
				<tbody>
					{#each rows as row, i (i)}
						<tr>
							<td><time datetime={row.time.toISOString()}>{clock.format(row.time)}</time></td>
							<!-- A log line is English text of the firmware (D41). -->
							<td lang="en">{row.message}</td>
						</tr>
					{/each}
				</tbody>
			</table>
		{/if}
	{/if}
	<h4>{t('log.pages')}</h4>
	<ul>
		{#each PAGES as [href, key] (href)}
			<li><a class="alone" {href}>{t(key)}</a></li>
		{/each}
	</ul>
</section>

<style>
	section {
		display: grid;
		gap: 0.75rem;
	}

	table {
		width: 100%;
		border-collapse: collapse;
	}

	th,
	td {
		padding: 0.375rem 0.5rem 0.375rem 0;
		text-align: left;
		vertical-align: top;
		border-bottom: 1px solid var(--border);
	}

	th:first-child,
	td:first-child {
		width: 1%;
		white-space: nowrap;
		font-variant-numeric: tabular-nums;
	}

	td:last-child {
		overflow-wrap: anywhere;
	}

	ul {
		display: grid;
		gap: 0.5rem;
		margin: 0;
		padding-left: 1.25rem;
	}
</style>
