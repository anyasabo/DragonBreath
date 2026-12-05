// The catalog key of each API code. Each key is a literal, so the unused-key test sees it,
// and the Record type fails svelte-check when the API adds a code.
import type { Schemas } from '../api/client';
import type { MessageKey } from './i18n';

export const ACTION_KEYS = {
	off: 'action.off',
	idle: 'action.idle',
	waiting: 'action.waiting',
	heating: 'action.heating',
	holding: 'action.holding',
	drying: 'action.drying',
	cooling_down: 'action.cooling_down',
	filtering: 'action.filtering',
	fault: 'action.fault'
} as const satisfies Record<Schemas['Action'], MessageKey>;
