<script lang="ts">
	import { send, type Schemas } from '../api/client';
	import type { RequestResult } from '../lib/command.svelte';
	import { checkNumber } from '../lib/fields';
	import { formatCelsius } from '../lib/format';
	import { t } from '../lib/i18n';
	import { settingErrorText } from '../lib/settings';
	import NumberField from './NumberField.svelte';
	import SettingsGroup from './SettingsGroup.svelte';

	// The filament zones (F3): the chamber target of each filament type, for a printer that
	// sends no chamber target. One Save sends one PUT /api/v3/zones: the changed targets, a
	// new custom zone, and the custom zones to remove. The device changes all or nothing.
	type Zones = Schemas['Zones'];
	type ZonesPut = Schemas['ZonesPut'];
	// `onreload`: load the zones again. After a failed flash write, the device can have
	// applied a part of the body (pb_api_v3.c), so the page must not keep its old list.
	let {
		zones,
		onsaved,
		onreload
	}: { zones: Zones; onsaved: (z: Zones) => void; onreload: () => void } = $props();

	const NAME_MAX = 11;
	/** One draft row for each zone of the device, in the order of the device. */
	interface Row {
		zone: Schemas['Zone'];
		target: number | null;
		remove: boolean;
	}
	let rows: Row[] = $state([]);
	let newName = $state('');
	let newTarget: number | null = $state(null);
	let errors: Record<string, string> = $state({});
	const inputs: Record<string, HTMLInputElement> = $state({});
	let nameInput: HTMLInputElement | undefined = $state();
	/** The names of the zones of the last body, in order, for an error `zones[N].target_c`. */
	let sent: string[] = [];
	/** The names of the removed zones of the last body, for an error `remove[N]`. */
	let sentRemove: string[] = [];
	const NEW = '\u0000new';

	// The fields show the values of the device: at the start and after each save.
	$effect.pre(() => {
		rows = zones.zones.map((zone) => ({ zone, target: zone.target_c, remove: false }));
		newName = '';
		newTarget = null;
		errors = {};
	});

	const rule = $derived({ min: 0, max: zones.max_c, integer: true });
	const dirty = $derived(
		rows.some((r) => r.target !== r.zone.target_c || r.remove) ||
			newName.trim() !== '' ||
			newTarget !== null
	);

	function build(): ZonesPut | null {
		errors = {};
		const set: { name: string; target_c: number }[] = [];
		for (const { zone: z, target, remove } of rows) {
			if (remove) continue;
			const c = checkNumber(target, rule, formatCelsius);
			if (!c.ok) errors[z.name] = c.error;
			else if (c.value !== z.target_c) set.push({ name: z.name, target_c: c.value });
		}
		const name = newName.trim();
		if (name !== '' || newTarget !== null) {
			const c = checkNumber(newTarget, rule, formatCelsius);
			if (name === '') {
				errors[`${NEW}name`] = t('zones.name_needed');
			} else if (new TextEncoder().encode(name).length > NAME_MAX) {
				errors[`${NEW}name`] = t('setting.too_long', { limit: NAME_MAX });
			} else if (rows.some((r) => !r.remove && r.zone.name.toLowerCase() === name.toLowerCase())) {
				errors[`${NEW}name`] = t('zones.exists');
			}
			if (!c.ok) errors[NEW] = c.error;
			else set.push({ name, target_c: c.value });
		}
		const first = Object.keys(errors)[0];
		if (first !== undefined) {
			(first === `${NEW}name` ? nameInput : inputs[first])?.focus();
			return null;
		}
		const gone = rows.filter((r) => r.zone.custom && r.remove).map((r) => r.zone.name);
		sent = set.map((z) => z.name);
		sentRemove = gone;
		return {
			...(set.length > 0 ? { zones: set } : {}),
			...(gone.length > 0 ? { remove: gone } : {})
		};
	}

	function submit(body: ZonesPut): Promise<RequestResult<Zones>> {
		return send('put', '/api/v3/zones', body);
	}

	// `zones[N].target_c` names an entry of the body. `remove[N]` names a removed zone.
	function onfielderror(error: Schemas['Error']): void {
		const field = error.field ?? '';
		const removed = /^remove\[(\d+)\]/.exec(field);
		if (removed !== null) {
			const name = sentRemove[Number(removed[1])];
			if (name === undefined) return;
			errors = { [name]: settingErrorText(error, formatCelsius) };
			inputs[name]?.focus();
			return;
		}
		const m = /^zones\[(\d+)\]/.exec(field);
		const name = m === null ? undefined : sent[Number(m[1])];
		if (name === undefined) return;
		const text = settingErrorText(error, formatCelsius);
		if (error.field?.endsWith('.name') === true) {
			errors = { [`${NEW}name`]: text };
			nameInput?.focus();
			return;
		}
		const key = rows.some((r) => r.zone.name === name) ? name : NEW;
		errors = { [key]: text };
		inputs[key]?.focus();
	}
</script>

<SettingsGroup
	id="zones"
	title={t('zones.title')}
	{dirty}
	{build}
	{submit}
	{onsaved}
	{onfielderror}
	onfailed={(status) => {
		if (status >= 500) onreload();
	}}
>
	{#snippet description()}
		<p class="muted">
			{t('zones.help', { max: formatCelsius(zones.max_c) })}
		</p>
	{/snippet}
	<div class="zones">
		{#each rows as row (row.zone.name)}
			{@const z = row.zone}
			<div class="zone">
				<NumberField
					label={z.name}
					hint={z.custom
						? t('zones.custom')
						: t('zones.default', { value: formatCelsius(z.default_c) })}
					min={0}
					max={zones.max_c}
					step={1}
					disabled={row.remove}
					error={errors[z.name] ?? null}
					bind:value={row.target}
					bind:input={inputs[z.name]}
				/>
				{#if z.custom}
					<label class="check">
						<input type="checkbox" bind:checked={row.remove} />
						{t('zones.remove', { name: z.name })}
					</label>
				{/if}
			</div>
		{/each}
	</div>
	{#if zones.zones.filter((z) => z.custom).length < zones.custom_max}
		<fieldset>
			<legend>{t('zones.add')}</legend>
			<div class="field">
				<label for="zone-new-name">{t('zones.new_name')}</label>
				<input
					id="zone-new-name"
					type="text"
					maxlength={NAME_MAX}
					autocomplete="off"
					bind:value={newName}
					bind:this={nameInput}
					aria-invalid={errors[`${NEW}name`] !== undefined}
					aria-describedby={errors[`${NEW}name`] === undefined ? undefined : 'zone-new-name-error'}
				/>
				{#if errors[`${NEW}name`] !== undefined}
					<p id="zone-new-name-error" class="error">{errors[`${NEW}name`]}</p>
				{/if}
			</div>
			<NumberField
				label={t('zones.new_target')}
				hint={t('field.range', { min: formatCelsius(0), max: formatCelsius(zones.max_c) })}
				min={0}
				max={zones.max_c}
				step={1}
				error={errors[NEW] ?? null}
				bind:value={newTarget}
				bind:input={inputs[NEW]}
			/>
		</fieldset>
	{/if}
</SettingsGroup>

<style>
	.zones {
		display: grid;
		grid-template-columns: repeat(auto-fill, minmax(min(10rem, 100%), 1fr));
		gap: 1rem;
	}

	.zone,
	.field {
		display: grid;
		gap: 0.25rem;
		align-content: start;
	}

	.field label {
		font-weight: 600;
	}

	.field input {
		width: min(12rem, 100%);
	}
</style>
