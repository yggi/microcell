# Pebble

Six touch pads and a knob on protocell's board: each pad a chord, played by cells' arpeggiator through one saw voice, the knob on its filter.
It is also the first device with no `main.cpp`: [`device.microcell`](device.microcell) is the whole of it, and everything else here but the tests is written from that by [tools/declare](../../tools/declare/README.md).

Its sound, its pads and its controls are tested on the computer (`test/`). It has not run on hardware.

## Wiring

The board is protocell's ([its wiring](../protocell/README.md#wiring)), so a protocell becomes a Pebble by adding a knob.

| GPIO | To |
| --- | --- |
| 1, 2, 3, 4 | the amplifier's GAIN, DIN, BCLK, LRC, as on protocell |
| 7, 8, 9, 11, 12, 13 | the pads: a wire, a piece of foil or a coin each |
| 10 | the middle of a 10 kOhm potentiometer, its ends to 3V3 and GND |

With nothing on GPIO 10 the filter wanders, as an open pin reads anything. Without a knob, take `knob` out of the file and write a slider in its place: `lpf=free(3000, 300..6000)`.

Each chord in semitones from C3: C minor `0 3 7`, B flat `-2 2 5`, A flat `-4 0 3`, G `-5 -1 2`, F minor `-7 -4 0`, E flat `3 7 10`.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -t upload -t monitor
pio test -e native
```

Flashing it replaces protocell's firmware, its partitions and what it kept (slots, songs, settings); a full flash of protocell brings that back without what it kept. Hold BOOT while plugging the board in, then upload.

## On the board

The USB-C is MIDI (**Pebble** to play, **Pebble Config** for cell-universe) and a serial port with a console:

| | |
| --- | --- |
| `press 1` | touches the first pad for two seconds: a sound with nothing wired |
| `pins` | what each pad and the knob read |
| `set`, `set rate 8` | every control, or one set |
| `load` | what the sound costs, blocks that came late, and what the arpeggiator took |
| `piece`, `mem`, `log` | the piece's two halves and what is wrong with them, the memory, the log |

MIDI notes play too, through the same arpeggiator. The tempo is its own: it doesn't follow a clock from USB yet.

## Changing it

Edit [`device.microcell`](device.microcell), run `npm run write` in `tools/declare` and commit what it writes. A slider moved while it plays is heard at once where it is a filter or a send (Knob, Space); the others (Release, Rate, Gate, Order, Octaves, Latch) build their half of the piece again when they rest.
