/**
 * Finding microcell devices on MIDI without asking which port: each port pair is greeted (hello, 01),
 * and a device that answers is asked for its update status (46). A device that greets but has no
 * status runs firmware from before updates; a port named like a device that doesn't greet runs
 * older firmware still. Either is flashed whole over USB once.
 */
import { frame, HELLO, parse, parseHello, CMD, type Hello, type Status } from './wire';
import type { Link } from './update';

export interface Found<P = unknown> {
  readonly port: P;
  readonly name: string;
  /** What its hello said, where it answered. */
  readonly hello?: Hello;
  /** Its update status, where its firmware takes updates. */
  readonly status?: Status;
  /** The device its port's name suggests, where it didn't answer (`ChromaField Config` → chromafield). */
  readonly guess?: string;
}

/** The first message on a link that `match` takes, or null after `ms`. */
export function ask<T>(link: Link, message: Uint8Array, match: (m: Uint8Array) => T | null, ms: number): Promise<T | null> {
  return new Promise((resolve) => {
    const stop = link.listen((m) => {
      const v = match(m);
      if (v === null) return;
      clearTimeout(t);
      stop();
      resolve(v);
    });
    const t = setTimeout(() => {
      stop();
      resolve(null);
    }, ms);
    link.send(message);
  });
}

/** One port asked who it is; `devices` maps a device's name (as in release.json) to its id, for a guess. */
export async function identify<P>(port: P, name: string, link: Link, devices: Readonly<Record<string, string>>, ms = 700): Promise<Found<P> | null> {
  const hello = await ask(link, frame(HELLO), parseHello, ms);
  if (hello) {
    const status = await ask(
      link,
      frame(CMD.STATUS_REQ),
      (m) => {
        const r = parse(m);
        return r?.kind === 'status' ? r.status : r?.kind === 'nak' && r.cmd === CMD.STATUS_REQ ? false : null;
      },
      ms,
    );
    return { port, name, hello, ...(status ? { status } : {}) };
  }
  const base = name.replace(/\s+config$/i, '').trim().toLowerCase();
  const guess = Object.entries(devices).find(([n]) => n.toLowerCase() === base)?.[1];
  return guess ? { port, name, guess } : null;
}

/** What a found device's id is, however it was found. */
export const deviceOf = (f: Found): string | undefined => f.status?.device ?? f.hello?.device ?? f.guess;

/** What the page offers for a device: an update over MIDI, keeping what runs, or a full flash over USB. */
export type Offer =
  | { readonly kind: 'update'; readonly words: string }
  | { readonly kind: 'keep'; readonly words: string }
  | { readonly kind: 'full'; readonly words: string };

export function offerFor(f: Found | undefined, version: string | undefined): Offer {
  if (!f) return { kind: 'full', words: 'No microcell device answered over MIDI. Flash it whole over USB below, or plug it in and look again.' };
  if (f.status?.pending)
    return { kind: 'keep', words: `${f.status.device} runs ${f.status.version}, new and waiting for its checks: keep it, or let it go back to what it ran.` };
  if (f.status) {
    const same = version !== undefined && f.status.version === version;
    return { kind: 'update', words: `${f.status.device} runs ${f.status.version}.${same ? ' That is this release already; updating writes it again.' : ''}` };
  }
  if (f.hello)
    return { kind: 'full', words: `${f.hello.device} runs ${f.hello.version}, from before updates over MIDI: flash it whole over USB once; after that it updates from here.` };
  return { kind: 'full', words: `${f.name} doesn't answer the microcell protocol, so its firmware is older still: flash it whole over USB once.` };
}
