import { describe, expect, it } from 'vitest';
import { DeviceValues } from './draft';

describe('DeviceValues', () => {
	it('sets a field only when the value of the device changes', () => {
		const d = new DeviceValues();
		const set: number[] = [];
		d.take('a', 1, (v) => set.push(v));
		d.take('a', 1, (v) => set.push(v));
		d.take('a', 2, (v) => set.push(v));
		d.take('b', 2, (v) => set.push(v));
		expect(set).toEqual([1, 2, 2]);
	});
});
