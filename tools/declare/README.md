# A device, declared

A device says what it is in one file in its folder, in one of two forms:

- **`device.microcell`**: YAML between two lines of `---`, and under it, where there is one, a piece of [cells](https://github.com/yggi/cells).
- **`device.cells`**: a piece of cells alone.

`tools/declare` turns either into the device's **plain form** (`device.json`: every default filled in, every list written out, nothing left to look up), and writes the rest from the plain form alone:

```
device.microcell ─┐                            ┌─> src/declared.h                 controls, inputs, default routes, identity
                  ├─ device.mjs ─> device.json ┤   src/declared_board.h           what the board gives its drivers
device.cells ─────┘                     emit.mjs   platformio.ini                 an env a board, and those for updates and tests
                                               │   tools/release/targets.json     what CI builds
                                               └─> src/piece.h, src/device.cpp    with a piece: its bytecode, and the whole program
```

A device with a piece has no `main.cpp`: the library's runtime (`microcell/device/run.h`) plays it. [Pebble](../../devices/pebble/README.md) is one. ChipCell, SoundPal and ChromaField have no piece: what they do with their declaration stays C++.

```bash
cd tools/declare && npm ci
npm run write     # after a change to a declaration, a part, an engine's yaml or boards.yaml; commit what it writes
npm run check     # fails where a written file is stale
npm test          # and where the plain form and the compiled firmware disagree about the manifest
node declare.mjs --manifest soundpal/s3-supermini   # what a host will be told, without compiling
```

What is written is committed, so PlatformIO builds a device without Node, and a change shows in review as what it does to the firmware. A piece needs cells at microcell's pin, which the first run fetches (`tools/cells_vectors/fetch.sh`).

## Why `.microcell`

A `.cells` file is exactly what every cells tool reads, so it can be opened in Cell studio as it is. With YAML on top it couldn't, so a file with YAML on top has another name.

## Parts, and one way to take them

The library's parts are in `lib/microcell_core/parts/`, one file each: front matter that says what driver a part is and which argument holds its pins, over a fragment of cells that says what it plays. Both forms take a part with `from`, and both are resolved by cells:

| YAML | cells |
|---|---|
| `knob: {from: pot, pin: 10}` | `&knob from pot(pin=10)` |
| `pads: {from: touch_keys, pins: [7, 8], plays: [[0, 3, 7], 5]}` | `&pads from touch_keys(pins=&(7 8), plays=&([0,3,7] 5))` |
| `arp: {from: arpeggiator, of: "&pads"}` | `&arp from arpeggiator &pads` |
| `lead: {from: synthlead, through: [arpeggiator]}` | `&lead from synthlead through arpeggiator` |
| `device: {from: protocell_board, model: 8}` | `&pebble from protocell_board(model=8) [ … ]` |

The YAML lines are written out as the cells lines beside them, under `inputs:` for what has pins and `voices:` for what plays, and added to the piece. So there is one resolver and one library: `from` finds microcell's parts and cells' own fragments alike, and a name made on one side is read on the other (`&knob`, above, in the piece's filter). The same device written both ways has the same plain form (a test holds Pebble to that).

Only YAML says what a piece has no word for: the prose, an input's label, a MIDI controller for a slider (`controls: {space: {cc: 91}}`), a route of one's own, a second board.

## What a piece may be

What is heard is `[keys * a voice]`, with numbers and one slider beside them, through a board's part. The tool takes it apart for the two halves a device runs:

- **The voice** and what it reads become an instrument. A filter or a send on `free(…)` or on a pot moves while notes sound; any other slider builds the instrument anew.
- **What the keys pass first**, by `through` on the voice or a line `from` them, becomes an event processor: cells' arpeggiator, sequencer, transpose and the rest.
- **The bar's** `free(…, unit=bpm)` is the tempo, **the mix's** the volume.

Each slider becomes a control, named by its `label=`. Its address is given once: it keeps the one in the committed `device.json`, a new one gets the next never used, and one that goes is kept under `retired`.

Not yet: two sets of keys, a level of its own in the mix, a tempo from USB MIDI's clock.

## What it refuses

- **A word it doesn't know**, at any level, with the words it does; a mistake in a piece, by its line in the file.
- **A default outside its range**, an option that isn't one, a route from or to something that isn't there.
- **A pin that can't do it** (`chips.mjs`, from ESP-IDF's GPIO tables; read, not measured): taken twice, the flash's or the USB port's, not brought out by the board, touch or a voltage where the chip has none, a voltage on ADC2 beside Wi-Fi.
- **A pin with a catch** (read at boot, or the boot log's) without a `note` that says why it is fine.
- **An address that moves.** The new plain form is compared with the committed one: a control keeps its `nrpn`, and in YAML one that goes is named under `retired`, `0x051: light.gamma`, so that its number is not used again.

## Where things are

| | |
|---|---|
| `devices/<device>/device.microcell`, `device.cells` | the declaration, edited by hand |
| `devices/<device>/device.json` | the plain form, written |
| `lib/microcell_core/parts/*.microcell` | the parts a device takes with `from` |
| `lib/microcell_core/engines/*.yaml` | an engine's controls and factory names, for `engines: [chip]` |
| `boards.yaml` | the boards: chip, PlatformIO's name, USB, flash, the pins brought out |
| `chips.mjs` | what each chip's pins can do |
| `file.mjs` | the two forms read |
| `cells.mjs`, `piece.mjs` | cells at microcell's pin; YAML's `from` as cells, and a piece taken apart |
| `device.mjs` | the two joined into one plain form |
| `yaml.mjs` | its YAML checked and filled in |
| `manifest.mjs` | the plain form to the manifest a host reads |
| `emit.mjs` | the plain form to C++, `platformio.ini` and the release's targets |
