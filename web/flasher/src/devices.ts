/**
 * The microcell family as the flasher names it: each device's id (its hello and release.json), its
 * identity model (the Universal Device Inquiry, docs/control-protocol.md), and a line on what it is.
 * A device is found by its hello first; these fill in what a release doesn't say.
 */
export interface DeviceInfo {
  readonly id: string;
  readonly name: string;
  /** Its identity model, where it has one. */
  readonly model?: number;
  readonly blurb: string;
  /** Chips its boards carry, as release.json names them. */
  readonly chips: readonly string[];
  /** Its own network for setting it up when it can't join one (devices/<id>/src/board_*.h). */
  readonly setupNetwork?: string;
}

export const DEVICES: readonly DeviceInfo[] = [
  { id: 'chromafield', name: 'ChromaField', model: 1, chips: ['esp32s3', 'esp32c3'], setupNetwork: 'ChromaField-Setup',
    blurb: 'A field of light that plays to MIDI: melody and rhythm layers on an LED matrix.' },
  { id: 'chipcell', name: 'ChipCell', model: 2, chips: ['esp32s3', 'esp32c3'], setupNetwork: 'ChipCell-Setup',
    blurb: 'A four-voice retro chip synth: melody and rhythm engines, line out or piezo.' },
  { id: 'soundpal_color', name: 'SoundPal Color', model: 3, chips: ['esp32s3'], setupNetwork: 'SoundPal-Setup',
    blurb: 'A handheld: five touch pads, a joystick and an encoder playing ChipCell’s voices, with a field of light.' },
  { id: 'companion', name: 'KeyCompanion', model: 5, chips: ['esp32s3'],
    blurb: 'The keyboard companion: a Launchkey’s pages, sequencer and gear profiles.' },
  { id: 'fifth', name: 'fifth', chips: ['esp32p4'],
    blurb: 'The brain on an M5Stack Tab5; today its hardware test.' },
];

export const deviceById = (id: string | undefined) => DEVICES.find((d) => d.id === id);
export const deviceByModel = (model: number | undefined) => DEVICES.find((d) => d.model !== undefined && d.model === model);
/** A device by its name or its port's (`ChromaField Config` → chromafield). */
export function deviceByPortName(port: string): DeviceInfo | undefined {
  const base = port.replace(/\s+config$/i, '').replace(/\s*\d+$/, '').trim().toLowerCase();
  return DEVICES.find((d) => d.name.toLowerCase() === base || d.id === base);
}
