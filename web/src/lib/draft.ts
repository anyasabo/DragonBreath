// The draft of a settings group (review after F5). Each group copies the values of the
// device into its fields. A save of another group, or a load after a restart, gives a new
// settings document: then only the fields whose device value changed get the new value.
// The other fields keep the edits of the person.

export class DeviceValues {
	#seen = new Map<string, unknown>();

	/** Call `set` with the value of the device if it is new for this key. */
	take<T>(key: string, value: T, set: (value: T) => void): void {
		if (this.#seen.has(key) && Object.is(this.#seen.get(key), value)) return;
		this.#seen.set(key, value);
		set(value);
	}
}
