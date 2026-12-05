// The end of a timed run (Manual or Dry). The device sends the seconds left (`run.remaining_s`)
// at the time when the page received the document.
export interface RunEnd {
	/** The clock time of the end, in ms since the epoch. */
	end: number;
	/** The seconds left now, at least 0. */
	left: number;
}

export function runEnd(receivedAt: number, remainingS: number | null, now: number): RunEnd | null {
	if (remainingS === null) return null;
	const end = receivedAt + remainingS * 1000;
	return { end, left: Math.max(0, (end - now) / 1000) };
}
