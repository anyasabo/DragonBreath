// The time now, for texts that change with time ("No data for 25 s", the time left of a run).
// One timer for the page. Playwright controls it with page.clock.
export const clock = $state({ now: Date.now() });

setInterval(() => {
	clock.now = Date.now();
}, 1000);
