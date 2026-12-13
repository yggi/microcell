/**
 * The microcell control protocol's update commands on the wire (docs/control-protocol.md, "Updates"),
 * as lib/microcell_core/src/microcell/ota/receiver.h reads them. Pure.
 */

export const HEADER = [0xf0, 0x7d, 0x6d, 0x63] as const;

export const CMD = {
  BEGIN: 0x40,
  DATA: 0x41,
  DATA_ACK: 0x42,
  END: 0x43,
  ABORT: 0x44,
  CONFIRM: 0x45,
  STATUS_REQ: 0x46,
  STATUS: 0x47,
  BOOTLOADER: 0x48,
  NAK: 0x7e,
  ACK: 0x7f,
} as const;

/** Why the device said no, by the reason byte of its NAK. */
export const REASONS: Record<number, string> = {
  1: 'the device does not know this command (no updates in its firmware)',
  2: 'a malformed message',
  3: 'read-only',
  4: 'failed',
  5: 'not now: an update is already running, or none is',
  6: 'the image does not fit the spare slot, or is not the size announced',
  7: 'the image is for another model',
  8: 'a chunk out of order',
  9: 'the flash refused (is the running firmware still waiting to be confirmed?)',
  10: 'not an app image for this chip',
  11: 'the image is not the one announced (SHA-256)',
  12: 'not signed by a key this firmware trusts',
  13: 'updates are only taken on the configuration port',
  14: "the image is another device's firmware",
};

/** Bytes of image a DATA message carries at most, and how many may be in flight. */
export const CHUNK = 98;
export const WINDOW = 4;

/** 8-to-7: each group of up to 7 bytes as a byte of their top bits (bit i for byte i), then their low bits. */
export function pack7(data: Uint8Array): number[] {
  const out: number[] = [];
  for (let i = 0; i < data.length; i += 7) {
    const g = Math.min(7, data.length - i);
    let top = 0;
    for (let k = 0; k < g; k++) top |= (data[i + k] >> 7) << k;
    out.push(top);
    for (let k = 0; k < g; k++) out.push(data[i + k] & 0x7f);
  }
  return out;
}

export function unpack7(data: ArrayLike<number>): Uint8Array {
  const out: number[] = [];
  for (let i = 0; i < data.length; ) {
    const top = data[i++];
    const g = Math.min(7, data.length - i);
    if (top & 0x80 || g === 0) throw new Error('unpack7: malformed');
    for (let k = 0; k < g; k++, i++) out.push(data[i] | (((top >> k) & 1) << 7));
  }
  return Uint8Array.from(out);
}

export const u21 = (v: number) => [(v >> 14) & 0x7f, (v >> 7) & 0x7f, v & 0x7f];
export const u32 = (v: number) => [(v >>> 28) & 0x0f, (v >>> 21) & 0x7f, (v >>> 14) & 0x7f, (v >>> 7) & 0x7f, v & 0x7f];
export const rd21 = (p: ArrayLike<number>, at = 0) => ((p[at] & 0x7f) << 14) | ((p[at + 1] & 0x7f) << 7) | (p[at + 2] & 0x7f);
export const rd32 = (p: ArrayLike<number>, at = 0) =>
  (((p[at] & 0x0f) << 28) | ((p[at + 1] & 0x7f) << 21) | ((p[at + 2] & 0x7f) << 14) | ((p[at + 3] & 0x7f) << 7) | (p[at + 4] & 0x7f)) >>> 0;

/** One message: the header, the command, its payload, F7. */
export function frame(cmd: number, payload: ArrayLike<number> = []): Uint8Array {
  return Uint8Array.from([...HEADER, cmd, ...Array.from(payload), 0xf7]);
}

export const begin = (size: number, model: number, sha256: Uint8Array) =>
  frame(CMD.BEGIN, [...u32(size), model & 0x7f, ...pack7(sha256)]);

export const data = (seq: number, bytes: Uint8Array) => frame(CMD.DATA, [...u21(seq), ...pack7(bytes)]);

export const end = (signature: Uint8Array) => frame(CMD.END, pack7(signature));

/** A reply from the device, or null for any other message. */
export type Reply =
  | { kind: 'ack'; cmd: number }
  | { kind: 'nak'; cmd: number; reason: number; expected?: number }
  | { kind: 'data-ack'; next: number }
  | { kind: 'status'; status: Status };

export interface Status {
  /** 0 idle, 1 receiving, 2 written (rebooting). */
  readonly state: number;
  /** Whether the running app waits for its checks (and the host's confirmation). */
  readonly pending: boolean;
  readonly model: number;
  readonly received: number;
  readonly size: number;
  readonly slotSize: number;
  readonly nextSeq: number;
  readonly device: string;
  readonly version: string;
}

function strings(p: ArrayLike<number>, at: number, count: number): string[] {
  const out: string[] = [];
  let s = '';
  for (let i = at; i < p.length && out.length < count; i++) {
    if (p[i] === 0) {
      out.push(s);
      s = '';
    } else s += String.fromCharCode(p[i]);
  }
  return out;
}

export function parse(m: ArrayLike<number>): Reply | null {
  if (m.length < 6 || HEADER.some((b, i) => m[i] !== b) || m[m.length - 1] !== 0xf7) return null;
  const cmd = m[4];
  const p = Array.from(m).slice(5, m.length - 1);
  switch (cmd) {
    case CMD.ACK:
      return { kind: 'ack', cmd: p[0] };
    case CMD.NAK:
      return { kind: 'nak', cmd: p[0], reason: p[1], ...(p[1] === 8 && p.length >= 5 ? { expected: rd21(p, 2) } : {}) };
    case CMD.DATA_ACK:
      return { kind: 'data-ack', next: rd21(p) };
    case CMD.STATUS: {
      const [device = '', version = ''] = strings(p, 21, 2);
      return {
        kind: 'status',
        status: {
          state: p[0],
          pending: p[1] === 1,
          model: p[2],
          received: rd32(p, 3),
          size: rd32(p, 8),
          slotSize: rd32(p, 13),
          nextSeq: rd21(p, 18),
          device,
          version,
        },
      };
    }
    default:
      return null;
  }
}

/** The protocol's hello (01) and its reply (02): who a device is and what it runs, with or without updates. */
export const HELLO = 0x01;
export const HELLO_REPLY = 0x02;

export interface Hello {
  readonly device: string;
  readonly version: string;
}

/** A hello reply's device and firmware version (docs/control-protocol.md), or null for any other message. */
export function parseHello(m: ArrayLike<number>): Hello | null {
  if (m.length < 17 || HEADER.some((b, i) => m[i] !== b) || m[4] !== HELLO_REPLY || m[m.length - 1] !== 0xf7) return null;
  const [device = '', version = ''] = strings(Array.from(m).slice(15, m.length - 1), 0, 2);
  return device ? { device, version } : null;
}
