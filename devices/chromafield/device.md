---
device: chromafield
name: ChromaField
tagline: An LED matrix or strip that turns MIDI into light, a melodic foreground over a percussive background.
role: light
status: running
order: 3
look:
  hue: lime
  ink: violet
icon:
  - "................"
  - ".-.-.-.#.-.-.-.."
  - "................"
  - ".-.-.#.+.#.-.-.."
  - "................"
  - ".-.#.+.o.+.#.-.."
  - "................"
  - ".#.+.o.o.o.+.#.."
  - "................"
  - ".-.#.+.o.+.#.-.."
  - "................"
  - ".-.-.#.+.#.-.-.."
  - "................"
  - ".-.-.-.#.-.-.-.."
  - "................"
  - "................"
facts:
  - label: Light
    value: WS2812 in any W x H up to 4096 LEDs, down to a single strip
  - label: MIDI
    value: DIN, USB on the S3, or WebMIDI
  - label: Network
    value: its web UI at chromafield.local, or the ChromaField-Setup access point
links:
  - label: README
    href: README.md
  - label: Control protocol
    href: ../../docs/control-protocol.md
---

ChromaField takes notes and drums and renders them as a two-layer field. The **melodic foreground** (21 physics parameters) and the **percussive background** (14) are each steered from a morph pad, and six snapshots can be saved. In auto-channel mode the engine learns a style for each MIDI channel: bass, pad, arp, drums.

## Any shape

Any matrix from 8 × 8 to 64 × 64, or a strip: motion speed, blob size and brightness are normalised to a 20 × 20 reference, so the same scenes look alike at every size. On a strip the effects that need height have one-dimensional twins: the oscilloscope becomes travelling crests, rockets streak in from the ends. The wiring (origin corner, scan axis, serpentine, colour order) is set at run time.

At boot a rainbow sweeps the whole field for three seconds, so every LED is tested on every hue, then crossfades into the live engine. The rhythm layer pushes the output's gamma, so the whole field pumps with the kick.

## MIDI

USB shows two ports: *ChromaField* for music and *ChromaField Config* for control. Bank 0 holds the snapshots, bank 1 the melody's presets, bank 2 the rhythm's. It was the first device to declare its controls once, and cell-universe reads them from its manifest.
