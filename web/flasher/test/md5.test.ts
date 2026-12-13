import { createHash } from 'node:crypto';
import { describe, expect, it } from 'vitest';
import { md5 } from '../src/md5';

describe('md5', () => {
  it('matches RFC 1321 and node for many lengths', () => {
    expect(md5(new TextEncoder().encode(''))).toBe('d41d8cd98f00b204e9800998ecf8427e');
    expect(md5(new TextEncoder().encode('abc'))).toBe('900150983cd24fb0d6963f7d28e17f72');
    for (const n of [55, 56, 63, 64, 65, 1000, 100_003]) {
      const b = Uint8Array.from({ length: n }, (_, i) => (i * 31) & 0xff);
      expect(md5(b)).toBe(createHash('md5').update(b).digest('hex'));
    }
  });
});
