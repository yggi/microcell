/**
 * A full flash over USB serial (Web Serial and Espressif's esptool-js, Apache-2.0): bootloader,
 * partition table, otadata and app at their offsets, each region checked by MD5 after it is
 * written. The way back when an update can't help: the ROM's download mode can't be overwritten.
 * Before writing, the device's settings (nvs) and partition table are read and kept.
 */
import { ESPLoader, Transport, type IEspLoaderTerminal } from 'esptool-js';
import { bootSlot, imageDevice, otadataOf, parsePartitions, PARTITIONS_OFFSET, TABLE_BYTES, type Partition } from './image';
import { md5 } from './md5';
import type { ReleaseFile, Target } from './release';

/** esptool's names for the chips release.json names. */
const CHIP_NAMES: Record<string, string> = { esp32s3: 'ESP32-S3', esp32c3: 'ESP32-C3', esp32s2: 'ESP32-S2', esp32: 'ESP32', esp32p4: 'ESP32-P4', esp32c6: 'ESP32-C6' };

/** release.json's name for a chip esptool names (`ESP32-S3 (QFN56) (revision v0.2)` → esp32s3). */
export function chipId(esptoolName: string): string {
  const head = esptoolName.toUpperCase();
  const hit = Object.entries(CHIP_NAMES).sort((a, b) => b[1].length - a[1].length).find(([, n]) => head.startsWith(n));
  return hit ? hit[0] : esptoolName.toLowerCase().replace(/[^a-z0-9]/g, '');
}

/** USB vendors a microcell board's serial port comes from: Espressif's own USB, Silicon Labs, WCH, FTDI. */
export const SERIAL_VENDORS = [0x303a, 0x10c4, 0x1a86, 0x0403];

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
  const s = await SerialSession.open(port, ev.log);
  try {
    const r = await s.flash(plan, ev);
    await s.restart();
    return r;
  } finally {
    await s.close();
  }
}

/** What the ROM and the flash say about a device in download mode. */
export interface SerialFacts {
  /** As esptool says it (`ESP32-S3 (QFN56) (revision v0.2)`). */
  readonly description: string;
  /** As release.json names it (`esp32s3`). */
  readonly chip: string;
  /** major × 100 + minor, where esptool reads it. */
  readonly revision?: number;
  readonly flashBytes?: number;
  readonly mac: string;
  readonly table: readonly Partition[];
  /** The app slot it boots. */
  readonly running?: Partition;
  /** The device the running app is for (its tag), where it carries one. */
  readonly device?: string;
}

/**
 * One connection to a device in download mode, from identifying it to flashing it, so the person
 * picks its port once. The ROM's flasher stub runs; `restart` leaves download mode.
 */
export class SerialSession {
  private constructor(
    private readonly transport: Transport,
    private readonly loader: ESPLoader,
    readonly description: string,
  ) {}

  static async open(port: SerialPort, log?: (line: string) => void): Promise<SerialSession> {
    const terminal: IEspLoaderTerminal = { clean() {}, writeLine: (s: string) => log?.(s), write: (s: string) => log?.(s) };
    const transport = new Transport(port, false);
    const loader = new ESPLoader({ transport, baudrate: 460800, romBaudrate: 115200, terminal });
    try {
      const description = await loader.main('default_reset');
      return new SerialSession(transport, loader, description);
    } catch (e) {
      await transport.disconnect().catch(() => undefined);
      throw e;
    }
  }

  /** The chip's revision (major × 100 + minor), where esptool reads it. */
  async revision(): Promise<number | undefined> {
    const l = this.loader;
    return l.chip.getChipRevision ? await l.chip.getChipRevision(l).catch(() => undefined) : undefined;
  }

  /** Chip, flash, MAC, partition table, the slot it boots and the device that app is for. */
  async identify(progress?: (done: number, total: number) => void): Promise<SerialFacts> {
    const l = this.loader;
    const rev = l.chip.getChipRevision ? await l.chip.getChipRevision(l).catch(() => undefined) : undefined;
    const size = await l.detectFlashSize().catch(() => undefined);
    const flashBytes = size && /^\d+MB$/.test(size) ? parseInt(size) * 1024 * 1024 : undefined;
    const mac = await l.chip.readMac(l);
    const table = parsePartitions(await l.readFlash(PARTITIONS_OFFSET, TABLE_BYTES));
    const od = otadataOf(table);
    const running = table.length ? bootSlot(table, od ? await l.readFlash(od.offset, Math.min(od.size, 0x2000)) : undefined) : undefined;
    let device: string | undefined;
    if (running) {
      const read = (at: number, n: number) => l.readFlash(running.offset + at, n);
      device = (await imageDevice(read, running.size, progress).catch(() => null)) ?? undefined;
    }
    return { description: this.description, chip: chipId(this.description), revision: rev, flashBytes, mac, table, running, device };
  }

  async flash(plan: Plan, ev: FlashEvents = {}): Promise<FlashResult> {
    const l = this.loader;
    const chip = this.description;
    const want = CHIP_NAMES[plan.chip] ?? plan.chip;
    if (!chip.toUpperCase().startsWith(want.toUpperCase())) throw new Error(`this is an ${chip}; the firmware is for an ${want}`);

    const nvs = plan.nvs ? await l.readFlash(plan.nvs.offset, plan.nvs.size) : undefined;
    const table = plan.files.find((f) => f.role === 'partitions')!;
    const current = await l.readFlash(table.address, 0xc00);
    const tableChanged = !sameTable(current, table.data);
    ev.log?.(tableChanged ? 'The partition table changes with this firmware.' : 'The partition table stays as it is.');

    await l.writeFlash({
      fileArray: plan.files.map((f) => ({ data: f.data, address: f.address })),
      flashMode: 'keep',
      flashFreq: 'keep',
      flashSize: 'keep',
      eraseAll: false,
      compress: true,
      reportProgress: (i, written, total) => ev.progress?.(plan.files[i].role, written, total),
      calculateMD5Hash: md5,
    });
    return { chip, nvs, tableChanged };
  }

  /** Out of download mode into the firmware. */
  async restart(): Promise<void> {
    await this.loader.after('hard_reset');
  }

  async close(): Promise<void> {
    await this.transport.disconnect().catch(() => undefined);
  }
}
