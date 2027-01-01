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
  /** Its host name until one is set (`chipcell` for chipcell.local); none: it has no page of its own. */
  readonly host?: string;
  /**
   * What it says over USB MIDI: the control protocol (hello, and updates where `updates`), only its
   * ports (named by `name`), or nothing (no USB MIDI: found by its serial port alone).
   */
  readonly usb: 'protocol' | 'ports' | 'none';
  /** It takes updates over MIDI (its firmware has MC_OTA_UPDATES). */
  readonly updates: boolean;
  /** How to put it in the ROM's download mode by hand, where not BOOT and RESET. */
  readonly downloadMode?: string;
}

/** The usual way into download mode: a dev board's two buttons. */
export const BOOT_RESET = 'hold its BOOT button, tap RESET (or plug it in while holding BOOT), then let go';
export const downloadModeOf = (d: DeviceInfo | undefined) => d?.downloadMode ?? BOOT_RESET;

export const DEVICES: readonly DeviceInfo[] = [
  { id: 'chromafield', name: 'ChromaField', model: 1, chips: ['esp32s3', 'esp32c3'], setupNetwork: 'ChromaField-Setup', host: 'chromafield', usb: 'protocol', updates: true,
    blurb: 'A field of light that plays to MIDI: melody and rhythm layers on an LED matrix.' },
  { id: 'chipcell', name: 'ChipCell', model: 2, chips: ['esp32s3', 'esp32c3'], setupNetwork: 'ChipCell-Setup', host: 'chipcell', usb: 'protocol', updates: true,
    blurb: 'A four-voice retro chip synth: melody and rhythm engines, line out or piezo.' },
  { id: 'soundpal', name: 'SoundPal', model: 3, chips: ['esp32s3'], setupNetwork: 'SoundPal-Setup', host: 'soundpal', usb: 'protocol', updates: true,
    blurb: 'A handheld: five touch pads, a joystick and an encoder playing ChipCell’s voices, with a field of light.' },
  // AtomS3R: its configuration port is DIN, its USB a serial port; download mode by M5Stack's AtomS3R
  // page (read, not yet done here): hold the reset button about 2 s, until the green LED lights.
  { id: 'companion', name: 'KeyCompanion', model: 5, chips: ['esp32s3'], usb: 'none', updates: false, setupNetwork: 'AtomCompanion', host: 'keycompanion',
    downloadMode: 'hold its reset button (on the side) for about 2 seconds, until the green LED lights, then let go',
    blurb: 'The keyboard companion: a Launchkey’s pages, sequencer and gear profiles.' },
  // Tab5: devices/fifth/README.md. Its USB-C carries MIDI ports "fifth" and "fifth Config" (the
  // control protocol, as ChromaField's) and a serial port; updates are a full flash for now.
  { id: 'fifth', name: 'fifth', model: 6, chips: ['esp32p4'], usb: 'protocol', updates: false,
    downloadMode: 'hold its power button until the green LED blinks, then let go; the screen stays dark',
    blurb: 'The brain on an M5Stack Tab5: companion’s pages, sequencer and gear on a touchscreen, with its hardware test.' },
  // The classic Cheap Yellow Display (devices/cellphone/README.md): a CH340 serial bridge, no USB MIDI;
  // its BOOT and RST buttons, and esptool resets it by DTR/RTS as a dev board.
  { id: 'cellphone', name: 'cell-phone', chips: ['esp32'], usb: 'none', updates: false,
    blurb: 'The groove phone on a Cheap Yellow Display: 8-bit apps that are sound toys, each playing on in the background.' },
  // The Guition ESP32-4848S040 (devices/voxcell/README.md): an S3 behind a CH340 serial bridge (its own
  // USB pins carry the touch bus and the panel), so no USB MIDI; BOOT and RST, and esptool resets it by DTR/RTS.
  { id: 'voxcell', name: 'vox-cell', chips: ['esp32s3'], usb: 'none', updates: false,
    blurb: 'An ambient synth on a square 4-inch touch panel; for now the board’s hardware test.' },
  // A Waveshare ESP32-S3-Zero with a MAX98357A (devices/protocell/README.md): no Wi-Fi, so no host and no network of its own.
  { id: 'protocell', name: 'protocell', model: 7, chips: ['esp32s3'], usb: 'protocol', updates: true,
    blurb: 'The reference device for sound engines and cells: an ESP32-S3-Zero, an I2S amplifier and nothing else.' },
  // protocell's board with pads and a knob (devices/pebble/README.md).
  { id: 'pebble', name: 'Pebble', model: 8, chips: ['esp32s3'], usb: 'protocol', updates: true,
    blurb: 'Six touch pads and a knob on protocell’s board: chords as arpeggios, from one declaration.' },
];

export const deviceById = (id: string | undefined) => DEVICES.find((d) => d.id === id);
export const deviceByModel = (model: number | undefined) => DEVICES.find((d) => d.model !== undefined && d.model === model);
/** A device by its name or its port's (`ChromaField Config` → chromafield). */
export function deviceByPortName(port: string): DeviceInfo | undefined {
  const base = port.replace(/\s+config$/i, '').replace(/\s*\d+$/, '').trim().toLowerCase();
  return DEVICES.find((d) => d.name.toLowerCase() === base || d.id === base);
}
