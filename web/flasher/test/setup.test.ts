import { afterEach, describe, expect, it } from 'vitest';
import { identify } from '../src/discover';
import { about, net, pageLinks, setNet, SetupError, waitJoined } from '../src/setup';
import { FakeDevice } from './fake';

let dev: FakeDevice | null = null;
afterEach(() => {
  dev?.close();
  dev = null;
});
const fast = { wait: () => Promise.resolve() };

describe('setting a device up over the cable (the firmware’s own setup_sysex.h)', () => {
  it('says its chip, flash and MAC, and its network', async () => {
    dev = new FakeDevice(['--flash', String(8 * 1024 * 1024), '--network', 'home', '--host', 'studio']);
    expect(await about(dev)).toEqual({ chip: 'esp32s3', revision: 2, flashBytes: 8 * 1024 * 1024, mac: 'dc:54:75:c1:02:ff' });
    expect(await net(dev)).toEqual({ state: 'joined', rssi: -58, host: 'studio', network: 'home', joined: 'home', ip: '192.168.1.23' });
    expect(pageLinks((await net(dev))!).map((l) => l.href)).toEqual(['http://studio.local/', 'http://192.168.1.23/']);
  });

  it('is found with its setup by the flasher’s search', async () => {
    dev = new FakeDevice(['--device', 'chipcell', '--version', '0.1.0']);
    const f = await identify('p', 'ChipCell Config', dev, {});
    expect(f?.about?.chip).toBe('esp32s3');
    expect(f?.net?.state).toBe('off');
  });

  it('takes a host name and a network, joins, and says so', async () => {
    dev = new FakeDevice();
    await setNet(dev, 'my-cell', 'Café 5G', 'pässword!');
    const states: string[] = [];
    const n = await waitJoined(dev, { state: (n) => states.push(n.state) }, 5000, 10, fast.wait);
    expect(states[0]).toBe('joining');
    expect(n).toMatchObject({ state: 'joined', host: 'my-cell', network: 'Café 5G', joined: 'Café 5G', ip: '192.168.1.23' });
  });

  it('says when it couldn’t join and opened its own network', async () => {
    dev = new FakeDevice();
    await setNet(dev, '', 'home', 'wrongpass');
    const n = await waitJoined(dev, {}, 5000, 10, fast.wait);
    expect(n).toMatchObject({ state: 'setup-network', host: 'chipcell', network: 'home', joined: 'ChipCell-Setup', ip: '192.168.4.1' });
  });

  it('refuses a bad host name or a short password before sending, and the device refuses too', async () => {
    dev = new FakeDevice();
    await expect(setNet(dev, 'My Cell', '', '')).rejects.toThrow(SetupError);
    await expect(setNet(dev, '', 'home', 'short')).rejects.toThrow(/8 to 63/);
    const old = new FakeDevice(['--setup', '0']);
    try {
      expect(await about(old, 200)).toBeNull();
      await expect(setNet(old, 'cell', '', '')).rejects.toThrow(/can’t be set up/);
    } finally {
      old.close();
    }
  });
});
