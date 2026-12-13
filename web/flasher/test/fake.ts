// The fake device (test/fake_device.cpp, the firmware's own receiver) as a Link.
import { execFileSync, spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { mkdtempSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import type { Link } from '../src/update';

const here = resolve(import.meta.dirname);
let exe: string | null = null;

export function buildFake(): string {
  if (exe && existsSync(exe)) return exe;
  const dir = mkdtempSync(join(tmpdir(), 'mc-fake-'));
  exe = join(dir, 'fake_device');
  execFileSync('g++', ['-std=c++17', '-O1', `-I${resolve(here, '../../../lib/microcell_core/src')}`, join(here, 'fake_device.cpp'), '-o', exe]);
  return exe;
}

export class FakeDevice implements Link {
  readonly slotFile: string;
  readonly rebooted: Promise<void>;
  private proc: ChildProcessWithoutNullStreams;
  private listeners = new Set<(m: Uint8Array) => void>();
  port = 1;

  constructor(args: string[] = []) {
    this.slotFile = join(mkdtempSync(join(tmpdir(), 'mc-slot-')), 'slot.bin');
    this.proc = spawn(buildFake(), [this.slotFile, ...args]);
    let buf = '';
    let rebooted!: () => void;
    this.rebooted = new Promise((r) => (rebooted = r));
    this.proc.stdout.on('data', (chunk: Buffer) => {
      buf += chunk.toString();
      let nl: number;
      while ((nl = buf.indexOf('\n')) >= 0) {
        const line = buf.slice(0, nl).trim();
        buf = buf.slice(nl + 1);
        if (line === '#reboot') rebooted();
        else if (line) {
          const m = Uint8Array.from(line.match(/../g)!.map((h) => parseInt(h, 16)));
          for (const l of this.listeners) l(m);
        }
      }
    });
  }

  send(m: Uint8Array): void {
    this.proc.stdin.write(`${this.port} ${Buffer.from(m).toString('hex')}\n`);
  }

  listen(fn: (m: Uint8Array) => void): () => void {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  close(): void {
    this.proc.stdin.end();
    this.proc.kill();
  }
}
