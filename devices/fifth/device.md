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
    value: four MIDI buses, USB-A host for the Launchkey, USB-C to cell-universe
  - label: Storage
    value: sets, patterns and patches as JSON on the SD card
links:
  - label: README
    href: README.md
  - label: The proposal
    href: https://claude.ai/artifact/Yau6GC9yAj77bWMFyjKqbq
screenshots:
  - src: screenshots/play.png
    caption: Play. The track's keys and its steps, the transport along the top.
  - src: screenshots/touch.png
    caption: Touch. A scale's notes under the fingers, how high they lie the cutoff.
  - src: screenshots/shape.png
    caption: Touch, shaping. Cutoff across and resonance up, a motion looping over a bar.
  - src: screenshots/steps.png
    caption: Steps. A step's gate, tie and note from a drag.
  - src: screenshots/euclid.png
    caption: Euclid. Sixteen drum lanes of pulses, the chosen one's steps under them.
  - src: screenshots/sound.png
    caption: Sound. A track's program, by bank and family.
  - src: screenshots/mixer.png
    caption: Mixer. Eight tracks' levels, pans, mutes and solos.
  - src: screenshots/magnify.png
    caption: Magnify. The tempo's slider, large while a finger is on it.
  - src: screenshots/fx.png
    caption: FX. The voice's reverb and chorus, and the effects a touch plays.
  - src: screenshots/cells.png
    caption: Cells. The loop's bars, the one playing lit.
  - src: screenshots/sets.png
    caption: Sets. Everything the brain plays as one file on the card.
  - src: screenshots/patches.png
    caption: Patches. A track's sound saved and loaded, each instrument's default first.
---

fifth grows out of companion: the Launchkey stays the hands, the Tab5 adds a screen, a USB host with room for a hub, a USB MIDI port to cell-universe, a stereo codec and a 6 to 24 V input. One image holds two modes: **the brain** and **the hardware test**.

## The brain

Companion's engine (clock, eight tracks, keys, the Cells loop, the gear on its buses, the Launchkey's pages) with the screen as its face. The face is data in cell-universe's DeviceFace shape, so cell-universe draws the same pages. A key a page: *Play*, *Touch*, *Sound*, *Tone*, *Steps*, *Euclid*, *Cells*, *Mixer*, *L6max*, *FX*, *Keys* and *Routes*.

Each control tells a tap from a hold and a drag. Knobs follow the finger, curves are played by their handles, and a touch helper shows the control large above the finger while it is held. Steps take their gate, tie and note from a drag.

## Touch

A surface that plays a scale's notes, left to right, while up and down sets one of the track's sounds. The notes can repeat on the beat, stay when the fingers lift, and be recorded into the track's steps.

Turned to Shape, it is a Kaoss Pad for the gear: one finger sets two values, on a track, the effects' tracks or all, and they spring back when it lifts unless Hold keeps them, or Motion loops the path over one, two or four bars. Eight pairs have a key each, from the filter to the mixer's sends.

## Sets

A set is everything the brain plays, as one JSON file on the card. Load, save over, save as new with an on-screen keyboard; the set playing is auto-saved every five seconds and loaded at boot.

## Patches

A patch is one track's sound, as one JSON file on the card. Every instrument of the SAM2695 has a default it starts from when it is chosen; load, put back and save as sit beside the list.

## The hardware test

Hold the screen while fifth starts and it checks every part the brain needs, one by one. All 17 checks passed on a Tab5 on 2026-12-14; the brain, its face, sets and the app ran on 2026-12-15.
