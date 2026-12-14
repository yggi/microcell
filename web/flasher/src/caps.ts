/**
 * What this browser can do for the flasher: a page it may use them from, Web MIDI with SysEx (to
 * find and update a device), Web Serial (to flash one whole), and the releases. Each check says
 * what to do when it fails.
 */
export type CapState = 'ok' | 'ask' | 'warn' | 'fail';

export interface Cap {
  readonly id: 'secure' | 'midi' | 'serial' | 'releases';
  readonly label: string;
  readonly state: CapState;
  readonly detail: string;
}

export interface Env {
  readonly isSecureContext: boolean;
  readonly hasMidi: boolean;
  /** The MIDI permission with SysEx, where the browser tells it. */
  readonly midiPermission?: PermissionState;
  readonly hasSerial: boolean;
  readonly userAgent: string;
}

export function browserEnv(): Env {
  return {
    isSecureContext: globalThis.isSecureContext ?? false,
    hasMidi: typeof navigator !== 'undefined' && 'requestMIDIAccess' in navigator,
    hasSerial: typeof navigator !== 'undefined' && 'serial' in navigator,
    userAgent: typeof navigator !== 'undefined' ? navigator.userAgent : '',
  };
}

/** The MIDI permission (with SysEx) as the browser has it, or undefined when it won't say. */
export async function midiPermission(): Promise<PermissionState | undefined> {
  try {
    const s = await navigator.permissions.query({ name: 'midi', sysex: true } as unknown as PermissionDescriptor);
    return s.state;
  } catch {
    return undefined;
  }
}

const browserHint = (ua: string) =>
  /firefox/i.test(ua) ? 'Firefox' : /edg\//i.test(ua) ? 'Edge' : /chrome|chromium|crios/i.test(ua) ? 'Chrome' : /safari/i.test(ua) ? 'Safari' : 'this browser';

/** The checks for a browser; `releases` is how many releases were found, or an error. */
export function checks(env: Env, releases: number | Error | undefined, midiOpen: boolean): Cap[] {
  const browser = browserHint(env.userAgent);
  const android = /android/i.test(env.userAgent);
  const out: Cap[] = [];
  out.push(
    env.isSecureContext
      ? { id: 'secure', label: 'A secure page', state: 'ok', detail: 'Served over https (or from this computer), so the browser lends it MIDI and serial.' }
      : { id: 'secure', label: 'A secure page', state: 'fail', detail: 'Open the flasher over https (or from localhost): browsers keep MIDI and serial from other pages.' },
  );
  if (!env.hasMidi)
    out.push({ id: 'midi', label: 'Web MIDI', state: 'fail', detail: `${browser} has no Web MIDI: use Chrome or Edge. Without it the device can only be flashed whole over USB serial.` });
  else if (midiOpen || env.midiPermission === 'granted')
    out.push({ id: 'midi', label: 'Web MIDI', state: 'ok', detail: 'Allowed, with SysEx: the device can be found and updated over its USB cable.' });
  else if (env.midiPermission === 'denied')
    out.push({ id: 'midi', label: 'Web MIDI', state: 'fail', detail: 'Blocked for this site. Allow MIDI in the site’s settings (the icon left of the address), then check again.' });
  else out.push({ id: 'midi', label: 'Web MIDI', state: 'ask', detail: 'Needs your permission to talk to MIDI devices, with SysEx (how the device answers).' });
  out.push(
    env.hasSerial
      ? { id: 'serial', label: 'Web Serial', state: 'ok', detail: 'Available: a device can be flashed whole over USB, and found by its serial port when MIDI can’t.' }
      : {
          id: 'serial',
          label: 'Web Serial',
          state: 'warn',
          detail: android
            ? 'Not on this phone: updates over MIDI work, a full flash needs Chrome or Edge on a computer.'
            : `${browser} has no Web Serial: updates over MIDI work, a full flash needs Chrome or Edge on a computer.`,
        },
  );
  if (releases === undefined) out.push({ id: 'releases', label: 'Firmware', state: 'ask', detail: 'Reading the published firmware…' });
  else if (releases instanceof Error) out.push({ id: 'releases', label: 'Firmware', state: 'fail', detail: `The published firmware can’t be read: ${releases.message}` });
  else if (releases === 0) out.push({ id: 'releases', label: 'Firmware', state: 'fail', detail: 'No firmware is published yet.' });
  else out.push({ id: 'releases', label: 'Firmware', state: 'ok', detail: `${releases} build${releases === 1 ? '' : 's'} published.` });
  return out;
}

/** Whether the flasher can go on: a secure page, the releases, and MIDI or serial. */
export function canGoOn(cs: readonly Cap[]): boolean {
  const s = (id: Cap['id']) => cs.find((c) => c.id === id)?.state;
  return s('secure') === 'ok' && s('releases') === 'ok' && (s('midi') === 'ok' || s('serial') === 'ok');
}
