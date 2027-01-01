# A device, declared

A device says what it is in one file, `devices/<device>/device.yaml`: its boards and pins, its controls and their pinned addresses, the signals its hands make, where those go, and the engines it carries.
`tools/declare` turns that into the device's **plain form** (`device.json`: every default filled in, every list written out, nothing left to look up), and writes the rest from the plain form alone:

```
device.yaml ──yaml.mjs──> device.json ──emit.mjs──> src/declared.h         controls, inputs, default routes, identity
                                                    src/declared_board.h   what the board gives its drivers
                                                    platformio.ini         an env a board, and those for updates and tests
                                                    tools/release/targets.json   what CI builds
```

So another way to write a device is one more module beside `yaml.mjs` that ends in the same plain form.
What the device does with all that stays C++: its `main.cpp` and the library.

ChipCell, SoundPal and ChromaField are declared this way. The others write their tables by hand.

```bash
cd tools/declare && npm ci
npm run write     # after a change to a device.yaml, an engine's yaml or boards.yaml; commit what it writes
npm run check     # fails where a written file is stale
npm test          # and where the plain form and the compiled firmware disagree about the manifest
node declare.mjs --manifest soundpal/s3-supermini   # what a host will be told, without compiling
```

What is written is committed, so PlatformIO builds a device without Node, and a change shows in review as what it does to the firmware.

## What it refuses

- **A word it doesn't know**, at any level, with the words it does.
- **A default outside its range**, an option that isn't one, a route from or to something that isn't there.
- **A pin that can't do it** (`chips.mjs`, from ESP-IDF's GPIO tables; read, not measured): taken twice, the flash's or the USB port's, not brought out by the board, touch or a voltage where the chip has none, a voltage on ADC2 beside Wi-Fi.
- **A pin with a catch** (read at boot, or the boot log's) without a `note` that says why it is fine.
- **An address that moves.** The new plain form is compared with the committed one: a control keeps its `nrpn`, and one that goes is named under `retired`, `0x051: light.gamma`, so that its number is not used again.

## Where things are

| | |
|---|---|
| `devices/<device>/device.yaml` | the declaration, edited by hand |
| `devices/<device>/device.json` | the plain form, written |
| `lib/microcell_core/engines/*.yaml` | an engine's controls and factory names, for `engines: [chip]` |
| `boards.yaml` | the boards: chip, PlatformIO's name, USB, flash, the pins brought out |
| `chips.mjs` | what each chip's pins can do |
| `yaml.mjs` | YAML to the plain form, and the checks |
| `manifest.mjs` | the plain form to the manifest a host reads |
| `emit.mjs` | the plain form to C++, `platformio.ini` and the release's targets |
