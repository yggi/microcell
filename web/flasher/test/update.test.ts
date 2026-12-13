import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { afterEach, describe, expect, it } from 'vitest';
import { UpdateError, Updater, type Image } from '../src/update';
import { FakeDevice } from './fake';

const FAST = { reply: 300, finish: 2000, retries: 5 };

function image(n: number, opts: { device?: string; chip?: number; model?: number; zeroSig?: boolean } = {}): Image {
  const b = Uint8Array.from({ length: n }, (_, i) => (i * 131 + 7) & 0xff);
  b[0] = 0xe9;
  b[12] = opts.chip ?? 9;
  b[13] = 0;
  const tag = new TextEncoder().encode(`MCIMG1:${opts.device ?? 'chipcell'}\0`);
  b.set(tag, n >> 1);
  const sha256 = new Uint8Array(createHash('sha256').update(b).digest());
  const signature = opts.zeroSig ? new Uint8Array(64) : Uint8Array.from({ length: 64 }, (_, i) => i + 1);
  return { bytes: b, sha256, signature, model: opts.model ?? 2 };
}

let devices: FakeDevice[] = [];
function device(args: string[] = []): FakeDevice {
  const d = new FakeDevice(args);
  devices.push(d);
  return d;
}
afterEach(() => {
  devices.forEach((d) => d.close());
  devices = [];
});

describe('an update against the firmware’s own receiver', () => {
  it('streams a whole image that the device writes byte for byte, then reboots', async () => {
    const d = device();
    const u = new Updater(d, FAST);
    const img = image(25_000);
    const seen: number[] = [];
    await u.update(img, (sent) => seen.push(sent));
    await d.rebooted;
    expect(new Uint8Array(readFileSync(d.slotFile))).toEqual(img.bytes);
    expect(seen.at(-1)).toBe(img.bytes.length);
  });

  it('survives lost chunks by resending from where the device says', async () => {
    const d = device(['--drop', '7']);
    const u = new Updater(d, FAST);
    const img = image(10_000);
    await u.update(img);
    await d.rebooted;
    expect(new Uint8Array(readFileSync(d.slotFile))).toEqual(img.bytes);
  });

  it('survives heavier loss too', async () => {
    const d = device(['--drop', '3']);
    const img = image(6_000);
    await new Updater(d, FAST).update(img);
    await d.rebooted;
    expect(new Uint8Array(readFileSync(d.slotFile))).toEqual(img.bytes);
  });

  it('reads the status', async () => {
    const u = new Updater(device(['--slot', '4096']), FAST);
    const s = await u.status();
    expect(s).toMatchObject({ state: 0, pending: false, model: 2, slotSize: 4096, device: 'chipcell', version: '0.0.1' });
  });

  it.each([
    ['another model', image(2000, { model: 1 }), 7],
    ['another chip', image(2000, { chip: 5 }), 10],
    ["another device's firmware", image(2000, { device: 'chromafield' }), 14],
    ['an untrusted signature', image(2000, { zeroSig: true }), 12],
  ])('refuses %s with the reason', async (_, img, reason) => {
    const u = new Updater(device(), FAST);
    await expect(u.update(img)).rejects.toMatchObject({ reason });
    // and the device is idle again, ready for a good one
    await u.update(image(2000));
  });

  it('refuses an image bigger than the spare slot before sending any of it', async () => {
    const u = new Updater(device(['--slot', '4096']), FAST);
    await expect(u.update(image(5000))).rejects.toBeInstanceOf(UpdateError);
  });

  it('is refused off the configuration port', async () => {
    const d = device();
    d.port = 0;
    await expect(new Updater(d, FAST).update(image(2000))).rejects.toMatchObject({ reason: 13 });
  });

  it('confirms and asks for the bootloader', async () => {
    const u = new Updater(device(), FAST);
    await u.confirm();
    await u.bootloader();
  });
});
