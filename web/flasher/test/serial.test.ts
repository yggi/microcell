import { describe, expect, it } from 'vitest';
import type { Target } from '../src/release';
import { planFullFlash, sameTable } from '../src/serial';

const t: Target = {
  device: 'chipcell', name: 'ChipCell', model: 2, board: 's3-supermini', chip: 'esp32s3', flash_size: '4MB',
  app: { slot_size: 1310720, headroom: 1, idf: 'v5.3' },
  partitions: [
    { label: 'nvs', type: 1, subtype: 2, offset: 0x9000, size: 0x5000 },
    { label: 'app0', type: 0, subtype: 0x10, offset: 0x10000, size: 0x140000 },
  ],
  files: (
    [['bootloader', 0x0, 3], ['partitions', 0x8000, 4], ['otadata', 0xe000, 5], ['app', 0x10000, 6]] as const
  ).map(([role, offset, size]) => ({ role, offset, size, path: `${role}.bin`, asset: role, sha256: '' })),
};
const data = { bootloader: new Uint8Array(3), partitions: new Uint8Array(4), otadata: new Uint8Array(5), app: new Uint8Array(6) };

describe('a full flash', () => {
  it('writes every file at its offset and keeps nvs first', () => {
    const p = planFullFlash(t, data);
    expect(p.files.map((f) => [f.role, f.address])).toEqual([['bootloader', 0], ['partitions', 0x8000], ['otadata', 0xe000], ['app', 0x10000]]);
    expect(p.nvs).toEqual({ offset: 0x9000, size: 0x5000 });
    expect(p.chip).toBe('esp32s3');
  });

  it('refuses a missing or short file', () => {
    expect(() => planFullFlash(t, { ...data, app: new Uint8Array(5) })).toThrow(/app/);
  });

  it('tells a changed partition table', () => {
    const a = Uint8Array.from({ length: 0xc00 }, (_, i) => i & 0xff);
    expect(sameTable(a, a.slice())).toBe(true);
    const b = a.slice();
    b[100] ^= 1;
    expect(sameTable(a, b)).toBe(false);
  });
});
