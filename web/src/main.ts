import { mount } from 'svelte';
import App from './App.svelte';
import { applyTheme, readTheme } from './lib/theme';

// The theme of this browser, before the first render (F5).
applyTheme(readTheme(browserStorage()), document.documentElement);

function browserStorage(): Storage | undefined {
	try {
		return localStorage;
	} catch {
		return undefined;
	}
}

const target = document.getElementById('app');
if (target === null) {
	throw new Error('index.html has no element #app');
}
mount(App, { target });
