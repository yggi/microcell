import { afterEach, describe, expect, it } from 'vitest';
import { createHash } from 'node:crypto';
import { updateAndKeep } from '../src/flow';
import type { Image } from '../src/update';
import { FakeDevice } from './fake';

let devices: FakeDevice[] = [];
afterEach(() => {
  devices.forEach((d) => d.close());
  devices = [];
});
const device = (args: string[]) => {
  const d = new FakeDevice(args);
  devices.push(d);
  return d;
};

function image(): Image {
  const b = Uint8Array.from({ length: 3000 }, (_, i) => (i * 3) & 0xff);
  b[0] = 0xe9;
  b[12] = 9;
  b[13] = 0;
  b.set(new TextEncoder().encode('MCIMG1:chipcell\0'), 1000);
  return { bytes: b, sha256: new Uint8Array(createHash('sha256').update(b).digest()), signature: new Uint8Array(64).fill(1), model: 2 };
}

const noWait = async () => undefined;

describe('an update from start to kept', () => {
  it('sends, waits for the reboot, confirms, and sees it kept', async () => {
    const lines: string[] = [];
    const s = await updateAndKeep(device([]), async () => device(['--version', '0.2.0', '--pending', '1']), image(), '0.2.0', { say: (l) => lines.push(l) }, noWait);
    expect(s).toMatchObject({ version: '0.2.0', pending: false });
    expect(lines.at(-1)).toMatch(/kept/);
  });

  it('says so when the device came back on the old firmware', async () => {
    await expect(
      updateAndKeep(device([]), async () => device(['--version', '0.0.1']), image(), '0.2.0', { say: () => {} }, noWait),
    ).rejects.toThrow(/came back on 0.0.1/);
  });

  it('refuses to start while the running firmware awaits confirmation', async () => {
    await expect(
      updateAndKeep(device(['--pending', '1']), async () => device([]), image(), '0.2.0', { say: () => {} }, noWait),
    ).rejects.toThrow(/waiting to be confirmed/);
  });
});
