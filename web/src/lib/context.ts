// The live state for the components (Svelte context). App.svelte sets it.
import { getContext, setContext } from 'svelte';
import type { LiveState } from './live';

const KEY = Symbol('live');

export function setLive(live: LiveState): void {
	setContext(KEY, live);
}

export function getLive(): LiveState {
	const live = getContext<LiveState | undefined>(KEY);
	if (live === undefined) throw new Error('no LiveState in the context');
	return live;
}
