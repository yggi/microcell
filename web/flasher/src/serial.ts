/**
 * A full flash over USB serial (Web Serial and Espressif's esptool-js, Apache-2.0): bootloader,
 * partition table, otadata and app at their offsets, each region checked by MD5 after it is
 * written. The way back when an update can't help: the ROM's download mode can't be overwritten.
 * Before writing, the device's settings (nvs) and partition table are read and kept.
 */
import { ESPLoader, Transport, type IEspLoaderTerminal } from 'esptool-js';
import { md5 } from './md5';
import type { ReleaseFile, Target } from './release';

/** esptool's names for the chips release.json names. */
const CHIP_NAMES: Record<string, string> = { esp32s3: 'ESP32-S3', esp32c3: 'ESP32-C3', esp32s2: 'ESP32-S2', esp32: 'ESP32' };

export interface Plan {
  readonly chip: string;
  readonly files: readonly { role: ReleaseFile['role']; address: number; data: Uint8Array }[];
  /** Where the settings are, read before writing and kept. */
  readonly nvs?: { offset: number; size: number };
}

/** What a full flash of a target writes: each of its files at its offset, and where nvs is. */
export function planFullFlash(t: Target, data: Record<string, Uint8Array>): Plan {
  const files = (['bootloader', 'partitions', 'otadata', 'app'] as const).map((role) => {
    const f = t.files.find((f) => f.role === role);
    if (!f) throw new Error(`${t.device}/${t.board}: no ${role} in the release`);
    const d = data[role];
    if (!d || d.length !== f.size) throw new Error(`${role}: not fetched, or not ${f.size} bytes`);
    return { role, address: f.offset, data: d };
  });
  const nvs = t.partitions?.find((p) => p.label === 'nvs');
  return { chip: t.chip, files, nvs: nvs ? { offset: nvs.offset, size: nvs.size } : undefined };
}

/** Whether the partition table on the device is the one the release writes (the first 0xC00 bytes). */
export function sameTable(onDevice: Uint8Array, release: Uint8Array): boolean {
  const n = Math.min(0xc00, release.length);
  for (let i = 0; i < n; i++) if (onDevice[i] !== release[i]) return false;
  return true;
}

export interface FlashResult {
  readonly chip: string;
  /** The settings as they were before (nvs), for keeping. */
  readonly nvs?: Uint8Array;
  /** Whether the partition table changed (settings stay where nvs is, but say so). */
  readonly tableChanged: boolean;
}

export interface FlashEvents {
  log?(line: string): void;
  progress?(role: string, written: number, total: number): void;
}

export async function fullFlash(port: SerialPort, plan: Plan, ev: FlashEvents = {}): Promise<FlashResult> {
  const terminal: IEspLoaderTerminal = {
    clean() {},
    writeLine: (s: string) => ev.log?.(s),
    write: (s: string) => ev.log?.(s),
  };
  const transport = new Transport(port, false);
  const loader = new ESPLoader({ transport, baudrate: 460800, romBaudrate: 115200, terminal });
  try {
    const chip = await loader.main('default_reset');
    const want = CHIP_NAMES[plan.chip] ?? plan.chip;
    if (!chip.toUpperCase().startsWith(want.toUpperCase())) throw new Error(`this is an ${chip}; the firmware is for an ${want}`);

    const nvs = plan.nvs ? await loader.readFlash(plan.nvs.offset, plan.nvs.size) : undefined;
    const table = plan.files.find((f) => f.role === 'partitions')!;
    const current = await loader.readFlash(table.address, 0xc00);
    const tableChanged = !sameTable(current, table.data);
    ev.log?.(tableChanged ? 'The partition table changes with this firmware.' : 'The partition table stays as it is.');

    await loader.writeFlash({
      fileArray: plan.files.map((f) => ({ data: f.data, address: f.address })),
      flashMode: 'keep',
      flashFreq: 'keep',
      flashSize: 'keep',
      eraseAll: false,
      compress: true,
      reportProgress: (i, written, total) => ev.progress?.(plan.files[i].role, written, total),
      calculateMD5Hash: md5,
    });
    await loader.after('hard_reset');
    return { chip, nvs, tableChanged };
  } finally {
    await transport.disconnect().catch(() => undefined);
  }
}
