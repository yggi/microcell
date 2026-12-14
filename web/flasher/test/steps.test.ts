import { describe, expect, it } from 'vitest';
import { fitBoards, unfit } from '../src/boards';
import { canGoOn, checks, type Env } from '../src/caps';
import { deviceByPortName } from '../src/devices';
import { bootSlot, findTag, imageDevice, otadataEntry, parsePartitions } from '../src/image';
import { confirmation } from '../src/plan';
import type { Target } from '../src/release';
import { chipId } from '../src/serial';

const target = (device: string, board: string, chip: string, flash: string, extra: Partial<Target> = {}): Target => ({
  device, name: device, model: 2, board, chip, flash_size: flash,
  app: { slot_size: 0x140000, headroom: 200000, idf: 'v5.3' },
  partitions: [
    { label: 'nvs', type: 1, subtype: 2, offset: 0x9000, size: 0x5000 },
    { label: 'otadata', type: 1, subtype: 0, offset: 0xe000, size: 0x2000 },
    { label: 'app0', type: 0, subtype: 0x10, offset: 0x10000, size: 0x140000 },
    { label: 'app1', type: 0, subtype: 0x11, offset: 0x150000, size: 0x140000 },
  ],
  files: ([['bootloader', 0x0, 20000], ['partitions', 0x8000, 3072], ['otadata', 0xe000, 8192], ['app', 0x10000, 1100000]] as const).map(([role, offset, size]) => ({
    role, offset, size, path: `${role}.bin`, asset: role, sha256: '',
    ...(role === 'app' ? { signature: { key: 'dev', ecdsa_p256: '00' } } : {}),
  })),
  ...extra,
});

describe('step 1: the browser', () => {
  const env: Env = { isSecureContext: true, hasMidi: true, hasSerial: true, userAgent: 'Mozilla/5.0 Chrome/140' };
  it('goes on with MIDI or serial, a secure page and releases', () => {
    expect(canGoOn(checks(env, 3, true))).toBe(true);
    expect(checks(env, 3, false).find((c) => c.id === 'midi')?.state).toBe('ask');
    expect(canGoOn(checks({ ...env, hasMidi: false }, 3, false))).toBe(true);
    expect(canGoOn(checks({ ...env, hasMidi: false, hasSerial: false }, 3, false))).toBe(false);
    expect(canGoOn(checks({ ...env, isSecureContext: false }, 3, true))).toBe(false);
    expect(canGoOn(checks(env, new Error('404'), true))).toBe(false);
  });
  it('says what to do on a phone or in Firefox', () => {
    const android = checks({ ...env, hasSerial: false, userAgent: 'Mozilla/5.0 (Linux; Android 15) Chrome/140' }, 1, true);
    expect(android.find((c) => c.id === 'serial')).toMatchObject({ state: 'warn', detail: expect.stringMatching(/phone/) });
    const ff = checks({ ...env, hasMidi: false, hasSerial: false, userAgent: 'Firefox/140' }, 1, false);
    expect(ff.find((c) => c.id === 'midi')?.detail).toMatch(/Firefox has no Web MIDI/);
    expect(checks({ ...env, midiPermission: 'denied' }, 1, false).find((c) => c.id === 'midi')?.state).toBe('fail');
  });
});

describe('step 2: identifying the device', () => {
  it('reads a port’s name', () => {
    expect(deviceByPortName('ChipCell Config')?.id).toBe('chipcell');
    expect(deviceByPortName('SoundPal Color')?.id).toBe('soundpal_color');
    expect(deviceByPortName('Circuit Tracks')).toBeUndefined();
  });
  it('names chips as release.json does', () => {
    expect(chipId('ESP32-S3 (QFN56) (revision v0.2)')).toBe('esp32s3');
    expect(chipId('ESP32-C3 (QFN32) (revision v0.4)')).toBe('esp32c3');
    expect(chipId('ESP32-P4 (revision v1.3)')).toBe('esp32p4');
    expect(chipId('ESP32 (revision v3.1)')).toBe('esp32');
  });

  const table = () => {
    const b = new Uint8Array(0xc00).fill(0xff);
    const v = new DataView(b.buffer);
    const rows: [number, number, number, number, string][] = [[1, 2, 0x9000, 0x5000, 'nvs'], [1, 0, 0xe000, 0x2000, 'otadata'], [0, 0x10, 0x10000, 0x140000, 'app0'], [0, 0x11, 0x150000, 0x140000, 'app1']];
    rows.forEach(([type, sub, off, size, label], i) => {
      const at = i * 32;
      b[at] = 0xaa; b[at + 1] = 0x50; b[at + 2] = type; b[at + 3] = sub;
      v.setUint32(at + 4, off, true); v.setUint32(at + 8, size, true);
      b.fill(0, at + 12, at + 32);
      b.set(new TextEncoder().encode(label), at + 12);
    });
    return b;
  };
  it('reads the partition table and which slot otadata boots', () => {
    const t = parsePartitions(table());
    expect(t.map((p) => p.label)).toEqual(['nvs', 'otadata', 'app0', 'app1']);
    expect(bootSlot(t, undefined)?.label).toBe('app0');
    const od = new Uint8Array(0x2000).fill(0xff);
    expect(bootSlot(t, od)?.label).toBe('app0'); // erased: the first slot
    od.set(otadataEntry(1), 0);
    od.set(otadataEntry(2), 0x1000);
    expect(bootSlot(t, od)?.label).toBe('app1');
    od.set(otadataEntry(3), 0);
    expect(bootSlot(t, od)?.label).toBe('app0');
    const bad = otadataEntry(4);
    bad[28] ^= 1; // its CRC doesn't match: ignored
    od.set(bad, 0x1000);
    expect(bootSlot(t, od)?.label).toBe('app0');
    od.set(otadataEntry(4, 4), 0x1000); // invalid: ignored
    expect(bootSlot(t, od)?.label).toBe('app0');
  });

  it('finds the device an app is for by its tag, read-only data first', async () => {
    expect(findTag(new TextEncoder().encode('xxMCIMG1:chromafield\0yy'))).toBe('chromafield');
    expect(findTag(new TextEncoder().encode('MCIMG1:<device>'))).toBeNull();
    // an image: header, a code segment, then a rodata segment with the tag across two pieces
    const img = new Uint8Array(0x30000);
    const v = new DataView(img.buffer);
    img[0] = 0xe9; img[1] = 2;
    v.setUint32(24, 0x42000000, true); v.setUint32(28, 0x10000, true); // code (an S3's IROM), 64 KB
    const ro = 24 + 8 + 0x10000;
    v.setUint32(ro, 0x3c000020, true); v.setUint32(ro + 4, 0x18000, true);
    const tagAt = ro + 8 + 0x8000 - 3; // straddles the 32 KB piece
    img.set(new TextEncoder().encode('MCIMG1:chipcell\0'), tagAt);
    const reads: number[] = [];
    const read = async (at: number, n: number) => (reads.push(at), img.slice(at, at + n));
    expect(await imageDevice(read, img.length)).toBe('chipcell');
    expect(reads.some((a) => a >= 24 + 8 && a < ro)).toBe(false); // the code segment never read
  });
});

describe('step 3: which board', () => {
  const ts = [target('chipcell', 's3-devkitc', 'esp32s3', '8MB'), target('chipcell', 's3-supermini', 'esp32s3', '4MB'), target('chipcell', 'c3-devkitm', 'esp32c3', '4MB')];
  it('tells boards apart by chip and flash', () => {
    expect(fitBoards(ts, { chip: 'esp32s3', flashBytes: 4 << 20 })[0]).toMatchObject({ target: { board: 's3-supermini' }, sure: true });
    expect(fitBoards(ts, { chip: 'esp32s3', flashBytes: 8 << 20 })[0].target.board).toBe('s3-devkitc');
    expect(fitBoards(ts, { chip: 'esp32c3', flashBytes: 4 << 20 })[0].target.board).toBe('c3-devkitm');
    const f = fitBoards(ts, { chip: 'esp32s3', flashBytes: 4 << 20 });
    expect(unfit(f.find((x) => x.target.board === 's3-devkitc')!, { chip: 'esp32s3', flashBytes: 4 << 20 })).toBe(true);
    expect(fitBoards(ts, {})[0].sure).toBe(false);
  });
  it('picks a Tab5 build by the P4’s revision', () => {
    const p4 = [target('fifth', 'tab5', 'esp32p4', '16MB'), target('fifth', 'tab5x', 'esp32p4', '16MB')];
    expect(fitBoards(p4, { chip: 'esp32p4', flashBytes: 16 << 20, revision: 103 })[0].target.board).toBe('tab5');
    expect(fitBoards(p4, { chip: 'esp32p4', flashBytes: 16 << 20, revision: 301 })[0].target.board).toBe('tab5x');
    expect(unfit({ target: p4[0], why: '', sure: false }, { revision: 301 })).toBe(true);
  });
});

describe('step 4: what will be overwritten', () => {
  const t = target('chipcell', 's3-supermini', 'esp32s3', '4MB');
  it('an update writes the spare slot and keeps the rest', () => {
    const c = confirmation('update', '0.2.0', 'release', t, { name: 'ChipCell', where: '“ChipCell Config”', version: '0.1.0', chip: 'esp32s3', flashBytes: 4 << 20, slotSize: 0x140000 });
    expect(c.headline).toBe('Flashing chipcell 0.2.0 for s3-supermini (app 1.05 MB, signed with the dev key) to ChipCell on “ChipCell Config” (running 0.1.0, esp32s3, 4 MB flash) over USB MIDI (an update).');
    expect(c.rows.map((r) => [r.what, r.fate])).toEqual([
      ['The spare app slot', 'overwritten'], ['The running firmware 0.1.0', 'kept'], ['Settings, programs and Wi-Fi', 'untouched'], ['Bootloader and partition table', 'untouched'],
    ]);
    expect(c.warnings).toEqual([]);
  });
  it('a full flash lists each region, keeps nvs, and says when the table changes', () => {
    const c = confirmation('full', '0.0.0-next.40', 'next', t, {
      name: 'ChromaField', where: 'serial port 303a:1001', chip: 'ESP32-S3', flashBytes: 4 << 20,
      table: [{ label: 'nvs', type: 1, subtype: 2, offset: 0x9000, size: 0x5000 }, { label: 'app0', type: 0, subtype: 0x10, offset: 0x10000, size: 0x1e0000 }],
    });
    expect(c.rows.map((r) => [r.what, r.where, r.fate])).toEqual([
      ['Bootloader', '0x0, 20 KB', 'overwritten'],
      ['Partition table', '0x8000', 'overwritten'],
      ['Boot selection (otadata)', '0xe000', 'overwritten'],
      ['The app slot app0', '0x10000, 1.05 MB', 'overwritten'],
      ['Settings, programs and Wi-Fi', 'nvs at 0x9000', 'saved first'],
    ]);
    expect(c.warnings).toEqual([expect.stringMatching(/development build/), expect.stringMatching(/partition table changes/)]);
    expect(confirmation('full', '0.2.0', 'release', target('chipcell', 's3-devkitc', 'esp32s3', '8MB'), { name: 'ChipCell', where: 'x', flashBytes: 4 << 20 }).warnings).toEqual([
      'This build is for 8MB of flash; the device has 4 MB.',
    ]);
  });
});
