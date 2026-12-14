/**
 * Setting a device up over its configuration port (docs/control-protocol.md, "Setup"): what it is
 * made of, its network, a new network and host name, and waiting while it joins. A page on https
 * can't reach http://<host>.local, so the device itself says whether it got on the network.
 */
import { ask } from './discover';
import type { Link } from './update';
import { REASONS, SETUP, frame, netSet, parse, parseAbout, parseNet, validHost, type About, type Net } from './wire';

export class SetupError extends Error {}

/** The device's chip, flash and MAC, or null when its firmware predates setup. */
export const about = (link: Link, ms = 700): Promise<About | null> => ask(link, frame(SETUP.ABOUT_REQ), parseAbout, ms);

/** Its network as it stands, or null when its firmware predates setup. */
export const net = (link: Link, ms = 700): Promise<Net | null> => ask(link, frame(SETUP.NET_REQ), parseNet, ms);

const NET_REASONS: Record<number, string> = {
  1: 'its firmware can’t be set up over MIDI',
  2: 'the device refused a name or a password: host names are a–z, 0–9 and “-”, passwords 8 to 63 characters',
  4: 'the device could not keep the settings',
  13: 'this is not its configuration port',
};

/** Hands over a host name, a network and its password (empty keeps each), and returns once it took them. */
export async function setNet(link: Link, host: string, network: string, password: string, ms = 1500): Promise<void> {
  if (host && !validHost(host)) throw new SetupError(`“${host}” can’t be a host name: use a–z, 0–9 and “-”, up to 31, not starting or ending with “-”.`);
  if (password && (password.length < 8 || new TextEncoder().encode(password).length > 63)) throw new SetupError('A Wi-Fi password has 8 to 63 characters.');
  const r = await ask(
    link,
    netSet(host, network, password),
    (m) => {
      const p = parse(m);
      if (p?.kind === 'ack' && p.cmd === SETUP.NET_SET) return { ok: true as const };
      if (p?.kind === 'nak' && p.cmd === SETUP.NET_SET) return { ok: false as const, reason: p.reason };
      return null;
    },
    ms,
  );
  if (!r) throw new SetupError('The device didn’t answer.');
  if (!r.ok) throw new SetupError(NET_REASONS[r.reason] ?? REASONS[r.reason] ?? `refused (${r.reason})`);
}

export interface JoinEvents {
  state?(n: Net): void;
}

/**
 * Asks for its network every `every` ms until it joined, fell back to its setup network after
 * trying, or `timeout` passed; the last answer.
 */
export async function waitJoined(link: Link, ev: JoinEvents = {}, timeout = 25000, every = 1000,
  wait = (ms: number) => new Promise((r) => setTimeout(r, ms))): Promise<Net | null> {
  let last: Net | null = null;
  let tried = false;
  for (let t = 0; t <= timeout; t += every) {
    const n = await net(link);
    if (n) {
      last = n;
      ev.state?.(n);
      if (n.state === 'joining') tried = true;
      if (n.state === 'joined' && n.ip) return n;
      if (n.state === 'setup-network' && tried) return n;
    }
    await wait(every);
  }
  return last;
}

/** The links a device's own page has, best first: its name on the network, then its address. */
export function pageLinks(n: Net): { label: string; href: string }[] {
  const out: { label: string; href: string }[] = [];
  if (n.host) out.push({ label: `${n.host}.local`, href: `http://${n.host}.local/` });
  if (n.ip && n.ip !== '0.0.0.0') out.push({ label: n.ip, href: `http://${n.ip}/` });
  return out;
}

