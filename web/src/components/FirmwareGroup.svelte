<script lang="ts">
	import { onDestroy } from 'svelte';
	import { get, type Schemas } from '../api/client';
	import { RequestRunner, errorText } from '../lib/command.svelte';
	import { getLive } from '../lib/context';
	import { DeviceValues } from '../lib/draft';
	import { t } from '../lib/i18n';
	import {
		isNewer,
		releaseUrl,
		storeCheck,
		storedCheck,
		toRelease,
		validRepo,
		type Release
	} from '../lib/release';
	import { patchSettings, type Settings, type SettingsPatch } from '../lib/settings';
	import { uploadFirmware, type UpdateResponse } from '../lib/upload';
	import CommandStatus from './CommandStatus.svelte';
	import ConfirmDialog from './ConfirmDialog.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The group "Firmware" (F6): the release check on GitHub (D10) and the upload of a
	// firmware file. After the upload, the page waits until the heater answers with a new
	// boot_id, then loads again with the new firmware.
	let {
		settings,
		info,
		onsaved
	}: { settings: Settings; info: Schemas['Info'] | null; onsaved: (s: Settings) => void } =
		$props();

	// The setting of the release check.
	// The fields show the values of the device: at the start, and for each value that a save
	// or a load changes. The other fields keep their edits (DeviceValues).
	const device = new DeviceValues();
	let check = $state(true);
	$effect.pre(() => {
		device.take('update_check', settings.ui.update_check.value, (v) => (check = v));
	});
	const dirty = $derived(check !== settings.ui.update_check.value);
	function build(): SettingsPatch {
		return { ui: { update_check: check } };
	}

	function storage(): Storage | undefined {
		try {
			return localStorage;
		} catch {
			return undefined;
		}
	}

	// The release check: at most once a day, only for a release build with the setting on.
	type Latest =
		{ kind: 'off' | 'development' | 'checking' | 'failed' } | { kind: 'release'; release: Release };
	let latest = $state<Latest>({ kind: 'checking' });
	let asked: string | null = null;
	$effect(() => {
		if (info === null) return;
		if (info.build !== 'release' || !validRepo(info.update.repo)) {
			latest = { kind: 'development' };
			return;
		}
		if (!settings.ui.update_check.value) {
			// A later "on" asks again: also after a check that was in flight or failed.
			asked = null;
			latest = { kind: 'off' };
			return;
		}
		const repo = info.update.repo;
		const stored = storedCheck(storage(), repo, Date.now());
		if (stored !== null) {
			latest = { kind: 'release', release: stored.release };
			return;
		}
		if (asked === repo) return;
		asked = repo;
		latest = { kind: 'checking' };
		void askGitHub(repo);
	});

	async function askGitHub(repo: string): Promise<void> {
		const abort = new AbortController();
		const timer = setTimeout(() => {
			abort.abort();
		}, 10_000);
		try {
			const r = await fetch(releaseUrl(repo), {
				headers: { Accept: 'application/vnd.github+json' },
				credentials: 'omit',
				referrerPolicy: 'no-referrer',
				signal: abort.signal
			});
			const release = r.ok ? toRelease(await r.json()) : null;
			if (release === null) {
				latest = { kind: 'failed' };
				return;
			}
			storeCheck(storage(), { repo, at: Date.now(), release });
			latest = { kind: 'release', release };
		} catch {
			latest = { kind: 'failed' };
		} finally {
			clearTimeout(timer);
		}
	}

	const release = $derived(latest.kind === 'release' ? latest.release : null);
	const newer = $derived(
		release !== null && info !== null ? isNewer(release.tag, info.firmware) : null
	);

	// The upload.
	const live = getLive();
	let file: File | null = $state(null);
	let fileError: string | null = $state(null);
	let fileInput: HTMLInputElement | undefined = $state();
	let progress: number | null = $state(null);
	let waiting: string | null = $state(null);
	let ask: (() => Promise<boolean>) | undefined = $state();
	let stopped = false;
	onDestroy(() => {
		stopped = true;
	});

	const runner = new RequestRunner<UpdateResponse>(live, {
		onResult: (r) => {
			progress = null;
			if (r.ok) void waitForRestart(bootBefore, r.data.version ?? null);
		},
		errorText: (status, code) =>
			status === 400 ? t('firmware.invalid_image') : errorText(status, code)
	});
	let bootBefore: string | null = null;

	async function update(): Promise<void> {
		fileError = null;
		if (file === null) {
			fileError = t('firmware.no_file');
			fileInput?.focus();
			return;
		}
		if (ask === undefined || !(await ask())) return;
		const body = file;
		bootBefore = live.snapshot.doc?.boot_id ?? null;
		progress = 0;
		await runner.send(
			() =>
				uploadFirmware(body, (f) => {
					progress = f;
				}),
			t('firmware.written')
		);
		progress = null;
	}

	/** Poll the state until the heater answers with a new boot_id, for at most 3 minutes. */
	async function waitForRestart(before: string | null, version: string | null): Promise<void> {
		waiting = t('firmware.waiting');
		const end = Date.now() + 180_000;
		while (!stopped && Date.now() < end) {
			await new Promise((r) => setTimeout(r, 2000));
			const abort = new AbortController();
			const timer = setTimeout(() => {
				abort.abort();
			}, 5000);
			const r = await get('/api/v3/state', abort.signal);
			clearTimeout(timer);
			if (!r.ok || r.data.boot_id === before) continue;
			const now = await get('/api/v3/info');
			if (now.ok && version !== null && now.data.firmware !== version) {
				waiting = t('firmware.other_version', { firmware: now.data.firmware, version });
				return;
			}
			location.reload();
			return;
		}
		if (!stopped) waiting = t('firmware.no_answer');
	}
</script>

<SettingsGroup
	id="firmware"
	title={t('firmware.title')}
	{dirty}
	{build}
	submit={patchSettings}
	{onsaved}
	onfielderror={() => undefined}
>
	{#snippet description()}
		<div class="latest" role="status">
			{#if latest.kind === 'development'}
				<p>{t('release.development')}</p>
			{:else if latest.kind === 'off'}
				<p>{t('release.off')}</p>
			{:else if latest.kind === 'checking'}
				<p>{t('release.checking')}</p>
			{:else if latest.kind === 'failed'}
				<p>{t('release.failed')}</p>
			{:else if release !== null && newer === true}
				<p><strong>{t('release.newer', { tag: release.tag })}</strong></p>
				<p>{release.name}</p>
				{#if release.notes !== ''}
					<pre class="notes">{release.notes}</pre>
				{/if}
				{#if release.url !== null}
					<p><a href={release.url} rel="noreferrer">{t('release.open')}</a></p>
				{/if}
			{:else if release !== null && newer === false}
				<p>{t('release.latest', { tag: release.tag })}</p>
			{:else if release !== null}
				<p>
					{t('release.unknown', { tag: release.tag, firmware: info?.firmware ?? '' })}
				</p>
			{/if}
		</div>
	{/snippet}
	<label class="check">
		<input type="checkbox" bind:checked={check} />
		{t('firmware.update_check')}
	</label>
	<p class="muted">{t('firmware.update_check_help')}</p>
	{#snippet after()}
		<fieldset>
			<legend>{t('firmware.upload')}</legend>
			<div class="field">
				<label for="firmware-file">{t('firmware.file')}</label>
				<input
					id="firmware-file"
					type="file"
					accept=".bin,application/octet-stream"
					bind:this={fileInput}
					aria-invalid={fileError !== null}
					aria-describedby={fileError === null ? undefined : 'firmware-file-error'}
					onchange={(e) => {
						file = e.currentTarget.files?.[0] ?? null;
						fileError = null;
					}}
				/>
				{#if fileError !== null}
					<p id="firmware-file-error" class="error">{fileError}</p>
				{/if}
			</div>
			<div>
				<button
					type="button"
					disabled={runner.busy || waiting !== null}
					onclick={() => void update()}
				>
					{t('firmware.update')}
				</button>
			</div>
			{#if progress !== null}
				<label class="progress">
					{t('firmware.uploading', { percent: Math.round(progress * 100) })}
					<progress max="1" value={progress}></progress>
				</label>
			{/if}
			<CommandStatus {runner} />
			{#if waiting !== null}
				<p role="status">{waiting}</p>
			{/if}
		</fieldset>
	{/snippet}
</SettingsGroup>

<ConfirmDialog bind:ask title={t('firmware.confirm')} confirm={t('firmware.update')}>
	<p>{t('firmware.confirm_text', { file: file?.name ?? '' })}</p>
	<p>{t('firmware.stock_warning')}</p>
</ConfirmDialog>

<style>
	.latest {
		display: grid;
		gap: 0.5rem;
	}

	.notes {
		margin: 0;
		max-height: 12rem;
		overflow: auto;
		white-space: pre-wrap;
		font: inherit;
	}

	.field,
	.progress {
		display: grid;
		gap: 0.25rem;
	}

	.field label {
		font-weight: 600;
	}
</style>
