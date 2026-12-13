/** Web MIDI as a Link: a device's configuration port, its input and output paired by name. */
import type { Link } from './update';

export interface Port {
  readonly name: string;
  readonly input: MIDIInput;
  readonly output: MIDIOutput;
}

export async function midiAccess(): Promise<MIDIAccess> {
  if (!navigator.requestMIDIAccess) throw new Error('This browser has no Web MIDI (use Chrome or Edge).');
  return navigator.requestMIDIAccess({ sysex: true });
}

/** Every input that has an output of the same name, the configuration ports first. */
export function ports(access: MIDIAccess): Port[] {
  const outs = [...access.outputs.values()];
  const found: Port[] = [];
  for (const input of access.inputs.values()) {
    const output = outs.find((o) => o.name === input.name);
    if (output && input.name) found.push({ name: input.name, input, output });
  }
  const config = (p: Port) => (/config/i.test(p.name) ? 0 : 1);
  return found.sort((a, b) => config(a) - config(b) || a.name.localeCompare(b.name));
}

/** The port of this name once it is there (after the device rebooted), or an error after `timeout`. */
export function waitForPort(access: MIDIAccess, name: string, timeout = 20000): Promise<Port> {
  return new Promise((resolve, reject) => {
    const look = () => {
      const p = ports(access).find((p) => p.name === name && p.input.state === 'connected');
      if (!p) return false;
      access.removeEventListener('statechange', look);
      clearTimeout(t);
      resolve(p);
      return true;
    };
    const t = setTimeout(() => {
      access.removeEventListener('statechange', look);
      reject(new Error(`${name} did not come back within ${timeout / 1000} s`));
    }, timeout);
    if (!look()) access.addEventListener('statechange', look);
  });
}

/** The port of this name gone (the device rebooting) and back again. */
export async function waitForReturn(access: MIDIAccess, name: string, timeout = 30000): Promise<Port> {
  await new Promise<void>((resolve) => {
    const gone = () => !ports(access).some((p) => p.name === name && p.input.state === 'connected');
    if (gone()) return resolve();
    const h = () => {
      if (!gone()) return;
      access.removeEventListener('statechange', h);
      clearTimeout(t);
      resolve();
    };
    // A device that reboots faster than the browser notices: carry on after 5 s.
    const t = setTimeout(() => {
      access.removeEventListener('statechange', h);
      resolve();
    }, 5000);
    access.addEventListener('statechange', h);
  });
  return waitForPort(access, name, timeout);
}

export class MidiLink implements Link {
  constructor(private readonly port: Port) {}

  send(message: Uint8Array): void {
    this.port.output.send(message);
  }

  listen(fn: (message: Uint8Array) => void): () => void {
    const h = (e: MIDIMessageEvent) => {
      if (e.data && e.data[0] === 0xf0) fn(e.data);
    };
    this.port.input.addEventListener('midimessage', h);
    return () => this.port.input.removeEventListener('midimessage', h);
  }
}
