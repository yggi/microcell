---
device: cellphone
name: cell-phone
tagline: The groove phone. A retrofuturistic 8-bit pseudo-smartphone whose apps are sound toys, each playing on so switching between them builds a groove.
role: toy
status: running
order: 1
look:
  hue: orange
  ink: blue
icon:
  - "...........##..."
  - "...........##..."
  - "...##########..."
  - "...#oooooooo#..."
  - "...#o++oo++o#..."
  - "...#oo++++oo#..."
  - "...#oooooooo#..."
  - "...##########..."
  - "...#oo#oo#oo#..."
  - "...##########..."
  - "...#oo#oo#oo#..."
  - "...##########..."
  - "...#oo#oo#oo#..."
  - "...##########..."
  - "...#oo#oo#oo#..."
  - "...##########..."
facts:
  - label: Screen
    value: 2.8 inch 320 x 240 SPI panel, upright, resistive touch
  - label: Sound
    value: the DAC on GPIO26 into the board's speaker amp
  - label: Voices
    value: six chips, the office's foley synth, the modem's line synth
  - label: MIDI
    value: none (a CH340 serial bridge, so no USB MIDI)
links:
  - label: README
    href: README.md
  - label: The plan
    href: ../../docs/cell-phone.md
  - label: Tracking issue
    href: https://github.com/yggi/microcell/issues/42
screenshots:
  - src: screenshots/home.png
    caption: Home is the mixer, a card an app; a tap opens it, a drag sets its level.
  - src: screenshots/phone.png
    caption: Phone, the bass. Each digit its DTMF pair; CALL loops the number as 16 steps.
  - src: screenshots/arcade.png
    caption: Arcade, the chords. Dig under the city; a flag makes a bar the chord of its spot.
  - src: screenshots/lab.png
    caption: Lab, the drums. The mad scientist's cellar, its machines the kit.
  - src: screenshots/dance.png
    caption: Dance, the melody. Steps caught on the mat become the tune.
  - src: screenshots/jets.png
    caption: Jets, the arps. The squadron is the arpeggio.
  - src: screenshots/modem.png
    caption: Modem, the noise. A dial-up session typed in AT commands.
  - src: screenshots/office.png
    caption: Office, the percussion. Bin, stapler, stamp and shredder on a four-week calendar.
---

An NES as the operating system of a 90s feature phone, in neon blocks on black, on a classic **Cheap Yellow Display** (ESP32-2432S028R). Every app is a game first and the music is its byproduct: you dial numbers, dig tunnels, kick a mad scientist's machine, and a groove comes out.

The whole screen is drawn by the **picture chip**, an NES-like engine in the library: 8 × 8 tiles of 2 bits, a 64-colour master palette, two background layers and 64 sprites, rendered line by line into only the cells that changed. This page is drawn with the same font and the same colours.

## The apps

- **Phone** (the bass): a dot-matrix LCD and a keypad. Each digit plays its real DTMF tone pair; CALL loops the number dialed as a 16-step pattern. Nine contacts live on the SIM.
- **Lab** (the drums): a mad scientist's cellar, point and click. The steam hammer, the vent, the Tesla coils and the goo tanks are the kit; Euclidean peg wheels drive them.
- **Arcade** (the chords): dig under the city. The ground is a map of the harmony, and a flag planted makes a bar of the loop that spot's chord.
- **Office** (the percussion): a step sequencer as an office. Trash can, stapler, stamp and shredder, booked on a four-week calendar.
- **Dance** (the melody): a dance-mat challenge. Steps caught become the melody, and the combo makes it lusher.
- **Jets** (the arps): a vertical shooter whose squadron is the arpeggio.
- **Modem** (the noise): a dial-up session typed in AT commands.

## Home is the mixer

A 3 × 3 grid, a card an app; a tap opens it, a vertical drag sets its level. The open app plays in front, the others step back. An app left alone for a minute dozes off, so a phone nobody touches turns quiet. **SLEEP** plays a cadence and every app falls asleep. Hold the glass and it **cracks**: the crack is an effect on the whole mix (stutter, crush or low-pass, by where it broke) until you **FIX** it.
