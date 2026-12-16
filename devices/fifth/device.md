---
device: fifth
name: fifth
tagline: The DAW-less brain on an M5Stack Tab5. Companion's engine with a five-inch touchscreen as its face.
role: brain
status: running
order: 5
look:
  hue: amber
  ink: blue
icon:
  - "................"
  - "................"
  - "................"
  - "################"
  - "#xxxxxxxxxxxxxx#"
  - "#x++x++x++x++xx#"
  - "#xxxxxxxxxxxxxx#"
  - "#xo+o+o+o+o+o+x#"
  - "#xxxxxxxxxxxxxx#"
  - "#x++x++x++x++xx#"
  - "#xxxxxxxxxxxxxx#"
  - "################"
  - "################"
  - "................"
  - "................"
  - "................"
facts:
  - label: Screen
    value: 5 inch 1280 x 720 touchscreen
  - label: Ports
    value: three MIDI buses, USB-A host for the Launchkey, USB-C to cell-universe
  - label: Storage
    value: sets and patterns as JSON on the SD card
links:
  - label: README
    href: README.md
  - label: The proposal
    href: https://claude.ai/artifact/Yau6GC9yAj77bWMFyjKqbq
---

fifth grows out of companion: the Launchkey stays the hands, the Tab5 adds a screen, a USB host with room for a hub, a USB MIDI port to cell-universe, a stereo codec and a 6 to 24 V input. One image holds two modes: **the brain** and **the hardware test**.

## The brain

Companion's engine (clock, eight tracks, keys, the Cells loop, the gear on three buses, the Launchkey's pages) with the screen as its face. The face is data in cell-universe's DeviceFace shape, so cell-universe draws the same pages. A key a page: *Play*, *Sound*, *Tone*, *Steps*, *Euclid*, *Cells*, *Mixer*, *L6max*, *FX*, *Keys* and *Routes*.

Each control tells a tap from a hold and a drag. Knobs follow the finger, curves are played by their handles, and a touch helper shows the control large above the finger while it is held. Steps take their gate, tie and note from a drag.

## Sets

A set is everything the brain plays, as one JSON file on the card. Load, save over, save as new with an on-screen keyboard; the set playing is auto-saved every five seconds and loaded at boot.

## The hardware test

Hold the screen while fifth starts and it checks every part the brain needs, one by one. All 17 checks passed on a Tab5 on 2026-12-14; the brain, its face, sets and the app ran on 2026-12-15.
