---
device: voxcell
name: vox-cell
tagline: An ambient synth to sit with. Shimmering pads, a slow beat and a Game of Life that plays along, on a square four-inch touch panel.
role: synth
status: built
order: 7
look:
  hue: violet
  ink: teal
icon:
  - "################"
  - "#xxxxxxxxxxxxxx#"
  - "#x++xxxxxxxooxx#"
  - "#x++xxxxxxxooxx#"
  - "#xxxxx--xxxxxxx#"
  - "#xxxx----xxxxxx#"
  - "#xxxxx--xxxx++x#"
  - "#xxxxxxxxxxx++x#"
  - "#xoox++xxxxxxxx#"
  - "#xooxx++xxx--xx#"
  - "#xxxxxx++xx--xx#"
  - "#xxxxxxxxxxxxxx#"
  - "#xx--xxxxoo++xx#"
  - "#xx--xxxxoo++xx#"
  - "#xxxxxxxxxxxxxx#"
  - "################"
facts:
  - label: Hardware
    value: Guition ESP32-4848S040 (ESP32-S3, 16 MB flash, 8 MB PSRAM)
  - label: Screen
    value: 4 inch 480 x 480 IPS, capacitive, five fingers
  - label: Sound
    value: I2S at 48 kHz, to its speaker amp or a DAC on header H1
  - label: MIDI
    value: DIN on header H1 (UART0); no USB MIDI (a CH340 serial bridge)
  - label: Now
    value: the board's hardware and capabilities test
links:
  - label: README
    href: README.md
screenshots:
  - src: screenshots/field-9.png
    caption: The field 9 s into a scripted minute of touches. Newborn cells pluck notes, colonies glow where fingers were.
  - src: screenshots/field-24.png
    caption: The field at 24 s.
  - src: screenshots/field-58.png
    caption: The field at 58 s, as the minute ends.
---

The calm end of the family, the opposite of the cell-phone: a meditation device with long, shimmering pads, a minimal beat and playful ways to touch it. Behind it runs a coloured Game of Life, as on the cell-overview pages, whose newborn cells pluck notes and whose colonies glow where fingers have been.

The firmware boots into the instrument: the field is the score, its colours the scale's notes, its rows the registers; taps plant, strokes paint, holds swell, two fingers slow it or change its key, a swipe of the hand clears it, and the corners hold its moods, scales, sound and scenes. Births ring as glass and bell grains into a shimmering reverb, each breath has a soft thump, and MIDI notes in plant seeds. Its other mode is the board's **hardware test**: the panel, five-finger touch, sound out, a synth bench that says how many pad voices and how much reverb fit a core, the Game of Life's frame rate, whether the sound stays whole while the screen, the flash and the radio work hard, microSD, DIN MIDI and Wi-Fi.
