import { describe, expect, it } from 'vitest';
import { deviceOf, identify, offerFor } from '../src/discover';
import { frame, u21, u32 } from '../src/wire';
import type { Link } from '../src/update';

const text = (s: string) => [...s].map((c) => c.charCodeAt(0));
/** A hello reply as control_protocol.h writes it: version, hash, length, management channel, device, firmware. */
const hello = (device: string, version: string) => frame(0x02, [1, ...u32(0x0ed2b3bf), ...u21(11000), 0, ...text(device), 0, ...text(version), 0]);
const status = (device: string, version: string, pending = false) =>
  frame(0x47, [0, pending ? 1 : 0, 1, ...u32(0), ...u32(0), ...u32(1966080), ...u21(0), ...text(device), 0, ...text(version), 0]);

/** A port that answers each command it knows at once, and nothing else. */
function scripted(answers: Record<number, Uint8Array>): Link {
  const ls = new Set<(m: Uint8Array) => void>();
  return {
    send(m) {
      const a = answers[m[4]];
      if (a) queueMicrotask(() => ls.forEach((l) => l(a)));
    },
    listen(fn) {
      ls.add(fn);
      return () => ls.delete(fn);
    },
  };
}
const names = { ChromaField: 'chromafield', ChipCell: 'chipcell' };

describe('finding a device over MIDI', () => {
  it('a device with updates: its hello and its status', async () => {
    const f = await identify('p', 'ChromaField Config', scripted({ 0x01: hello('chromafield', '0.0.0-next.12'), 0x46: status('chromafield', '0.0.0-next.12') }), names, 50);
    expect(f?.hello).toEqual({ device: 'chromafield', version: '0.0.0-next.12' });
    expect(f?.status?.slotSize).toBe(1966080);
    expect(offerFor(f!, '0.1.0')).toMatchObject({ kind: 'update', words: 'chromafield runs 0.0.0-next.12.' });
  });

  it('firmware from before updates: it greets, its status refused, so a full flash', async () => {
    const f = await identify('p', 'ChromaField Config', scripted({ 0x01: hello('chromafield', '0.2.0'), 0x46: frame(0x7e, [0x46, 1]) }), names, 50);
    expect(f?.status).toBeUndefined();
    expect(offerFor(f!, '0.1.0')).toMatchObject({ kind: 'full', words: expect.stringMatching(/runs 0\.2\.0, from before updates/) });
  });

  it('older firmware still: no answer, guessed from its port’s name; any other port left out', async () => {
    const f = await identify('p', 'ChromaField Config', scripted({}), names, 30);
    expect(f && deviceOf(f)).toBe('chromafield');
    expect(offerFor(f!, '0.1.0').kind).toBe('full');
    expect(await identify('p', 'Circuit Tracks', scripted({}), names, 30)).toBeNull();
  });

  it('keeps a new firmware waiting for its checks; nothing found means a full flash', async () => {
    const f = await identify('p', 'ChipCell Config', scripted({ 0x01: hello('chipcell', '0.1.0'), 0x46: status('chipcell', '0.1.0', true) }), names, 50);
    expect(offerFor(f!, '0.1.0').kind).toBe('keep');
    expect(offerFor(undefined, '0.1.0').kind).toBe('full');
  });
});
