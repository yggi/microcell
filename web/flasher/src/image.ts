/**
 * What a device's flash says about it, read over serial: its partition table, which app slot
 * otadata boots, and the device an app is for (the tag `MCIMG1:<device>` every microcell firmware
 * carries, ota/receiver_esp.h). Pure: the reads are the caller's.
 */

export interface Partition {
  readonly label: string;
  readonly type: number;
  readonly subtype: number;
  readonly offset: number;
  readonly size: number;
}

export const PARTITIONS_OFFSET = 0x8000;
export const TABLE_BYTES = 0xc00;

/** ESP-IDF's partition table: 32-byte entries, magic AA 50, ended by FF FF or an MD5 entry (EB EB). */
export function parsePartitions(b: Uint8Array): Partition[] {
  const out: Partition[] = [];
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength);
  for (let at = 0; at + 32 <= b.length; at += 32) {
    if (b[at] !== 0xaa || b[at + 1] !== 0x50) break;
    const label = new TextDecoder().decode(b.subarray(at + 12, at + 28)).replace(/\0.*$/s, '');
    out.push({ label, type: b[at + 2], subtype: b[at + 3], offset: v.getUint32(at + 4, true), size: v.getUint32(at + 8, true) });
  }
  return out;
}

export const appSlots = (t: readonly Partition[]) => t.filter((p) => p.type === 0).sort((a, b) => a.offset - b.offset);
export const otaSlots = (t: readonly Partition[]) => t.filter((p) => p.type === 0 && p.subtype >= 0x10 && p.subtype <= 0x1f).sort((a, b) => a.subtype - b.subtype);
export const otadataOf = (t: readonly Partition[]) => t.find((p) => p.type === 1 && p.subtype === 0);

/** CRC-32 as esp_rom_crc32_le(UINT32_MAX, …) computes it over an otadata entry's sequence. */
function crc32le(bytes: Uint8Array): number {
  let crc = 0; // ~UINT32_MAX
  for (const byte of bytes) {
    crc ^= byte;
    for (let k = 0; k < 8; k++) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  return ~crc >>> 0;
}

/**
 * The app slot otadata boots: the valid entry with the higher sequence picks OTA slot
 * (seq − 1) mod slots; with none valid, the first app partition (factory, else ota_0).
 */
export function bootSlot(table: readonly Partition[], otadata: Uint8Array | undefined): Partition | undefined {
  const ota = otaSlots(table);
  let best = 0;
  if (otadata && ota.length) {
    for (const at of [0, 0x1000]) {
      if (at + 32 > otadata.length) continue;
      const v = new DataView(otadata.buffer, otadata.byteOffset + at, 32);
      const seq = v.getUint32(0, true);
      const state = v.getUint32(24, true);
      if (seq === 0xffffffff || seq === 0) continue;
      if (v.getUint32(28, true) !== crc32le(otadata.subarray(at, at + 4))) continue;
      if (state === 4 /* ESP_OTA_IMG_INVALID */ || state === 3 /* ABORTED */) continue;
      best = Math.max(best, seq);
    }
  }
  if (best) return ota[(best - 1) % ota.length];
  return appSlots(table)[0];
}

/** Test hook: an otadata entry as ESP-IDF writes it. */
export function otadataEntry(seq: number, state = 2): Uint8Array {
  const b = new Uint8Array(32).fill(0xff);
  const v = new DataView(b.buffer);
  v.setUint32(0, seq, true);
  v.setUint32(24, state, true);
  v.setUint32(28, crc32le(b.subarray(0, 4)), true);
  return b;
}

/** An app image's segments: where each is mapped and where its bytes are in the image. */
export interface Segment {
  readonly load: number;
  readonly at: number;
  readonly size: number;
}

/** The segment headers of an app image, read header by header with `read(offset, size)`. */
export async function segments(read: (at: number, size: number) => Promise<Uint8Array>, limit: number): Promise<Segment[]> {
  const head = await read(0, 24);
  if (head[0] !== 0xe9) throw new Error('no app image in the running slot');
  const count = head[1];
  const out: Segment[] = [];
  let at = 24;
  for (let i = 0; i < count && at + 8 <= limit; i++) {
    const h = await read(at, 8);
    const v = new DataView(h.buffer, h.byteOffset, 8);
    const seg = { load: v.getUint32(0, true), at: at + 8, size: v.getUint32(4, true) };
    if (seg.at + seg.size > limit) break;
    out.push(seg);
    at = seg.at + seg.size;
  }
  return out;
}

/**
 * Read-only data first, where the tag lives (an S3's or C3's data mapping at 0x3C…; their code is
 * at 0x42…), then the rest in order (a P4 maps code and data in one window at 0x40…).
 */
export const searchOrder = (s: readonly Segment[]): Segment[] => {
  const rodata = (x: Segment) => x.load >= 0x3c000000 && x.load < 0x3f000000;
  return [...s.filter(rodata), ...s.filter((x) => !rodata(x))];
};

const TAG = new TextEncoder().encode('MCIMG1:');

/** The device id after `MCIMG1:` in `b`, or null. */
export function findTag(b: Uint8Array): string | null {
  outer: for (let i = 0; i + TAG.length < b.length; i++) {
    for (let k = 0; k < TAG.length; k++) if (b[i + k] !== TAG[k]) continue outer;
    let id = '';
    for (let j = i + TAG.length; j < b.length && j < i + TAG.length + 32; j++) {
      if (b[j] === 0) return id || null;
      const c = String.fromCharCode(b[j]);
      if (!/[a-z0-9_]/.test(c)) break;
      id += c;
    }
  }
  return null;
}

/**
 * The device an app image is for: its segments read, the read-only ones first, in pieces of `piece`
 * bytes overlapping by the tag's length, until the tag is found. Null when it carries none.
 */
export async function imageDevice(read: (at: number, size: number) => Promise<Uint8Array>, slotSize: number,
  progress?: (done: number, total: number) => void, piece = 0x8000): Promise<string | null> {
  const segs = searchOrder(await segments(read, slotSize));
  const total = segs.reduce((n, s) => n + s.size, 0);
  let done = 0;
  for (const s of segs) {
    for (let at = 0; at < s.size; at += piece) {
      const n = Math.min(piece + 40, s.size - at);
      const id = findTag(await read(s.at + at, n));
      done += Math.min(piece, s.size - at);
      progress?.(done, total);
      if (id) return id;
    }
  }
  return null;
}
