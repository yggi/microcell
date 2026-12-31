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
    value: songs, scenes, patterns and patches as JSON on the SD card
links:
  - label: README
    href: README.md
  - label: The proposal
    href: https://claude.ai/artifact/Yau6GC9yAj77bWMFyjKqbq
screenshots:
  - src: screenshots/play.png
    caption: Play. The track's keys and its steps, the transport along the top.
  - src: screenshots/song.png
    caption: Song. The order, its scenes, and what each track plays in the one playing.
  - src: screenshots/touch.png
    caption: Touch. A scale's notes across, the chords over them up.
  - src: screenshots/shape.png
    caption: Touch, another preset. Cutoff across and resonance up, a motion looping over a bar.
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
  - src: screenshots/songs.png
    caption: Library. Songs, scenes, patterns, instruments and touch presets, each loaded and saved the same way.
  - src: screenshots/patches.png
    caption: Library, instruments. A track's sound saved and loaded, each instrument's default first.
---

fifth grows out of companion: the Launchkey stays the hands, the Tab5 adds a screen, a USB host with room for a hub, a USB MIDI port to cell-universe, a stereo codec and a 6 to 24 V input. One image holds two modes: **the brain** and **the hardware test**.

## The brain

Companion's engine (clock, eight tracks, keys, the Cells loop, the gear on its buses, the Launchkey's pages) with the screen as its face. The face is data in cell-universe's DeviceFace shape, so cell-universe draws the same pages. A key a page: *Play*, *Song*, *Touch*, *Sound*, *Tone*, *Steps*, *Euclid*, *Cells*, *Mixer*, *L6max*, *FX*, *Keys* and *Routes*.

Each control tells a tap from a hold and a drag. Knobs follow the finger, curves are played by their handles, and a touch helper shows the control large above the finger while it is held. Steps take their gate, tie and note from a drag.

## Touch

A surface whose two ways, across and up, each set something of your choosing: the notes of the scale, the chords over them, or a sound of the track, the effects or the mixer. Its colours show what the two are. Notes can repeat on the beat, stay when the fingers lift, and be recorded into the track's steps; values spring back.

Twelve presets, from notes and chords to the filter and the mixer's sends, are a tap each, and any of them can be saved over with your own. Motion loops what the finger did over one, two or four bars, notes included.

## Songs

A song is clips of steps or free notes, put together as scenes, the scenes in an order. A scene changes on the bar line, brings its own sounds along, and can be tapped, held or left to the song. What is edited while it plays stays in its clip.

Each song is a folder of small JSON files on the card. The song playing is kept every five seconds and plays again after a restart. A set saved before there were songs opens as a song of one scene.

## The Library

One key in the header opens everything fifth keeps: songs, scenes, patterns, instruments and touch presets, a tab each. Load, put back, save over, save as new and start anew work the same on all of them, while the music plays.

## Patches

A patch is one track's sound, as one JSON file on the card. Every instrument of the SAM2695 has a default it starts from when it is chosen.

## The hardware test

Hold the screen while fifth starts and it checks every part the brain needs, one by one. All 17 checks passed on a Tab5 on 2026-12-14; the brain, its face, sets and the app ran on 2026-12-15.
