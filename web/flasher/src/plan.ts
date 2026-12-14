/**
 * What a flash will do, in words, before it is done: which firmware goes to which device by which
 * way, what is overwritten, and what stays. Pure, so the confirmation is tested as it reads.
 */
import { otaSlots, type Partition } from './image';
import type { Target } from './release';

export type Method = 'update' | 'full';

export interface Subject {
  /** The device as it is called (`ChipCell`). */
  readonly name: string;
  /** Where it was found (`“ChipCell Config” over USB MIDI`, `serial port 303a:1001`). */
  readonly where: string;
  readonly version?: string;
  readonly chip?: string;
  readonly flashBytes?: number;
  /** Its partition table, where it was read (over serial). */
  readonly table?: readonly Partition[];
  /** The spare slot's size an update writes, where the device said it. */
  readonly slotSize?: number;
}

export interface Row {
  readonly what: string;
  readonly where: string;
  readonly fate: 'overwritten' | 'kept' | 'untouched' | 'saved first';
  readonly note: string;
}

export interface Confirmation {
  readonly headline: string;
  readonly rows: readonly Row[];
  readonly warnings: readonly string[];
}

const hex = (n: number) => `0x${n.toString(16)}`;
export const size = (n: number) => (n >= 1024 * 1024 ? `${(n / 1024 / 1024).toFixed(2)} MB` : `${Math.round(n / 1024)} KB`);

export function confirmation(method: Method, version: string, channel: string, t: Target, d: Subject): Confirmation {
  const app = t.files.find((f) => f.role === 'app');
  const signed = app?.signature ? `, signed with the ${app.signature.key} key` : '';
  const build = `${t.name} ${version}${channel === 'release' ? '' : ' (a development build)'} for ${t.board}`;
  const running = d.version ? `running ${d.version}` : 'its firmware unknown';
  const hw = [d.chip, d.flashBytes ? `${d.flashBytes / 1024 / 1024} MB flash` : ''].filter(Boolean).join(', ');
  const how = method === 'update' ? 'over USB MIDI (an update)' : 'over USB serial (a full flash)';
  const headline = `Flashing ${build} (app ${app ? size(app.size) : '?'}${signed}) to ${d.name} on ${d.where} (${running}${hw ? `, ${hw}` : ''}) ${how}.`;

  const warnings: string[] = [];
  if (channel !== 'release') warnings.push('This is a development build: it is signed with the dev key, which only development firmware trusts.');
  if (d.version && d.version === version) warnings.push(`The device runs ${version} already; this writes it again.`);

  if (method === 'update') {
    const spare = d.slotSize ? ` (${size(d.slotSize)})` : '';
    return {
      headline,
      warnings,
      rows: [
        { what: 'The spare app slot', where: `the slot not running${spare}`, fate: 'overwritten', note: `Gets ${version}; the device checks its SHA-256, its signature and that it is a ${t.name} firmware before booting it.` },
        { what: `The running firmware${d.version ? ` ${d.version}` : ''}`, where: 'the running slot', fate: 'kept', note: 'Boots again by itself if the new one fails its checks or isn’t confirmed within 60 s.' },
        { what: 'Settings, programs and Wi-Fi', where: 'nvs', fate: 'untouched', note: 'An update writes only the app.' },
        { what: 'Bootloader and partition table', where: `${hex(0)}, ${hex(0x8000)}`, fate: 'untouched', note: 'Only a full flash changes them.' },
      ],
    };
  }

  const rows: Row[] = [];
  const nvs = t.partitions?.find((p) => p.label === 'nvs');
  const file = (role: string) => t.files.find((f) => f.role === role);
  const boot = file('bootloader');
  const table = file('partitions');
  const otadata = file('otadata');
  if (boot) rows.push({ what: 'Bootloader', where: `${hex(boot.offset)}, ${size(boot.size)}`, fate: 'overwritten', note: 'The ROM’s download mode can’t be overwritten, so a full flash can always be done again.' });
  if (table) {
    let note = 'Read first and compared: the log says whether it changes.';
    if (d.table?.length && t.partitions?.length) {
      const same = d.table.length === t.partitions.length && d.table.every((p, i) => p.offset === t.partitions![i].offset && p.size === t.partitions![i].size);
      note = same ? 'The same layout the device has now.' : 'A new layout: the slots move. Settings stay where nvs is.';
      if (!same) warnings.push('The partition table changes with this firmware: the device’s slots are laid out anew.');
    }
    rows.push({ what: 'Partition table', where: `${hex(table.offset)}`, fate: 'overwritten', note });
  }
  if (otadata) rows.push({ what: 'Boot selection (otadata)', where: `${hex(otadata.offset)}`, fate: 'overwritten', note: 'Reset to boot the first app slot.' });
  const first = t.partitions ? otaSlots(t.partitions)[0] : undefined;
  if (app)
    rows.push({
      what: `The app slot${first ? ` ${first.label}` : ''}`,
      where: `${hex(app.offset)}, ${size(app.size)}`,
      fate: 'overwritten',
      note: `Gets ${version}. The firmware running now is replaced, and there is no going back to it but by flashing it again.`,
    });
  if (nvs) rows.push({ what: 'Settings, programs and Wi-Fi', where: `nvs at ${hex(nvs.offset)}`, fate: 'saved first', note: 'Not written; read first and offered for download, in case.' });
  if (d.flashBytes && t.flash_size && /^\d+MB$/.test(t.flash_size) && parseInt(t.flash_size) * 1024 * 1024 > d.flashBytes)
    warnings.push(`This build is for ${t.flash_size} of flash; the device has ${d.flashBytes / 1024 / 1024} MB.`);
  return { headline, rows, warnings };
}
