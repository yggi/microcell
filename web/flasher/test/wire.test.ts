import { describe, expect, it } from 'vitest';
import { CHUNK, parse, pack7, rd21, rd32, u21, u32, unpack7 } from '../src/wire';

describe('wire', () => {
  it('packs every length 8-to-7 and back, a chunk within a 128-byte message', () => {
    for (let n = 1; n <= CHUNK; n++) {
      const data = Uint8Array.from({ length: n }, (_, i) => (i * 37 + 200) & 0xff);
      const p = pack7(data);
      expect(p.length).toBe(n + Math.ceil(n / 7));
      expect(p.every((b) => b < 0x80)).toBe(true);
      expect(unpack7(p)).toEqual(data);
    }
    expect(5 + 3 + pack7(new Uint8Array(CHUNK)).length + 1).toBeLessThanOrEqual(128);
  });

  it('reads back the numbers it writes', () => {
    for (const v of [0, 1, 127, 128, 0x1fffff]) expect(rd21(u21(v))).toBe(v);
    for (const v of [0, 1, 0x7fffffff, 0xffffffff, 1310720]) expect(rd32(u32(v))).toBe(v);
  });

  it('ignores messages that are not the protocol', () => {
    expect(parse([0xf0, 0x7e, 0x00, 0x06, 0x02, 0xf7])).toBeNull();
    expect(parse([0xf0, 0x7d, 0x6d, 0x63, 0x7f, 0x40, 0xf7])).toEqual({ kind: 'ack', cmd: 0x40 });
  });
});
