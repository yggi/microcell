/**
 * An update from start to kept: the device's status read, the app streamed, the reboot waited for,
 * the new app confirmed, and its own checks waited for. Says what happened at each step.
 */
import type { Status } from './wire';
import { Updater, UpdateError, type Image, type Link } from './update';

export interface FlowEvents {
  say(line: string): void;
  progress?(sent: number, total: number): void;
}

export interface Reconnect {
  /** The link to the device once it is back after its reboot. */
  (): Promise<Link>;
}

export async function updateAndKeep(link: Link, reconnect: Reconnect, image: Image, version: string, ev: FlowEvents,
  wait = (ms: number) => new Promise((r) => setTimeout(r, ms))): Promise<Status> {
  const u = new Updater(link);
  let before: Status;
  try {
    before = await u.status();
    if (before.model !== image.model) throw new UpdateError(`this is a ${before.device}; the firmware is for another model`);
    if (before.pending) throw new UpdateError(`the running firmware (${before.version}) is still waiting to be confirmed: confirm it or let it roll back first`);
    ev.say(`${before.device} ${before.version}: sending ${version} (${image.bytes.length} bytes)…`);
    await u.update(image, ev.progress);
  } finally {
    u.close();
  }
  ev.say('Written and checked by the device; it is rebooting into it…');

  const after = new Updater(await reconnect());
  try {
    const s = await after.status();
    if (s.version !== version) {
      throw new UpdateError(`it came back on ${s.version}, not ${version}: the new firmware did not start and the old one is running`);
    }
    if (!s.pending) {
      ev.say(`${version} is running and already kept.`);
      return s;
    }
    await after.confirm();
    ev.say(`${version} is running; confirmed. Waiting for its own checks…`);
    for (let i = 0; i < 15; i++) {
      await wait(2000);
      const k = await after.status();
      if (!k.pending) {
        ev.say(`${version} passed its checks and is kept.`);
        return k;
      }
    }
    throw new UpdateError(`${version} has not passed its checks after 30 s; it will roll back to ${before.version}`);
  } finally {
    after.close();
  }
}
