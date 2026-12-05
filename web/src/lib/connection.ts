// The connection to the heater, as the page shows it (roadmap S1, S2).
export type Connection =
	| { kind: 'connecting' }
	| { kind: 'online' }
	/** No event for 10 s: the values are the last known. `since` is the time of the last data. */
	| { kind: 'stale'; since: number }
	/** The last request failed. `since` is the time of the last data, or null if none came. */
	| { kind: 'offline'; since: number | null }
	/** The device needs a session to show its state (403 `auth_failed` or 429 `auth_locked`). */
	| { kind: 'sign_in'; since: number | null };
