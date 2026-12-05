import { gunzipSync } from 'node:zlib';
import { describe, expect, test } from 'vitest';
import { gzipPage } from './gzip.ts';

describe('gzipPage', () => {
	test('gives the page back after gunzip', () => {
		const html = '<!doctype html><p>DragonBreath</p>'.repeat(50);
		expect(gunzipSync(gzipPage(html)).toString('utf8')).toBe(html);
	});

	test('has no file name and no time, so the bytes are reproducible', () => {
		const gz = gzipPage('<p>x</p>');
		expect(gz.readUInt8(3) & 0x08).toBe(0); // FLG.FNAME
		expect(gz.readUInt32LE(4)).toBe(0); // MTIME
		expect(gzipPage('<p>x</p>').equals(gz)).toBe(true);
	});
});
