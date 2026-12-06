// The load of GET /api/v1/provisioning for the groups of F7, and the text of a v1 error.
import { get, type Schemas } from '../api/client';
import { errorText } from './command.svelte';
import { t } from './i18n';
import { toProductDoc, type ProductDoc } from './provisioning';

const isObject = (v: unknown): v is Record<string, unknown> =>
	typeof v === 'object' && v !== null && !Array.isArray(v);

/**
 * The text of a failed v1 request. A v1 error has an English message of the device, not a
 * code: the page shows it after a sentence of the catalog.
 */
export function v1ErrorText(status: number, error: unknown): string {
	if (status === 403) return t('network.sign_in');
	const message = isObject(error) && typeof error.error === 'string' ? error.error : null;
	if (message !== null && status >= 400 && status < 500) {
		return t('network.refused', { message });
	}
	return errorText(status, null);
}

/** The provisioning document of the device: one load, shared by the two groups. */
export class Provisioning {
	doc: Schemas['V1Provisioning'] | null = $state(null);
	product: ProductDoc | null = $state(null);
	error: string | null = $state(null);
	busy = $state(false);

	async load(): Promise<void> {
		if (this.busy) return;
		this.busy = true;
		const r = await get('/api/v1/provisioning');
		this.busy = false;
		if (!r.ok) {
			this.error = v1ErrorText(r.status, r.error);
			return;
		}
		this.error = null;
		this.doc = r.data;
		this.product = r.data.product_setup === undefined ? null : toProductDoc(r.data.product_setup);
	}
}
