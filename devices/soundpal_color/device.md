---
device: soundpal_color
name: SoundPal Color
tagline: "A handheld: a joystick under the left thumb, five touch pads under the right, the chip synth inside and an 8 x 8 matrix as its screen."
role: handheld
status: built
order: 4
look:
  hue: cyan
  ink: indigo
icon:
  - "................"
  - "................"
  - "................"
  - "...##########..."
  - "..#++++++++++#.."
  - ".#++++oooo++++#."
  - ".#++++oooo++++#."
  - ".#++++oooo++++#."
  - ".#+o++++++o+o+#."
  - ".#o#o+++++++++#."
  - ".#+o++##+o+o+o#."
  - ".#++++++++++++#."
  - "..#++++++++++#.."
  - "...##########..."
  - "................"
  - "................"
facts:
  - label: Board
    value: ESP32-S3 Super Mini, all fifteen header pins used
  - label: Hands
    value: five captouch pads, a two-pot joystick, a push encoder
  - label: Sound
    value: piezo or line out from the chip synth
  - label: Power
    value: a LiPo cell, its level watched
links:
  - label: README
    href: README.md
---

The first device built only from the library's components: the inputs (`in/`, `sig/`), the route table (`route/`), the outputs (light, WS2812, PDM audio) and the engines (the chip synth and the chroma field). It plays on its own, and on USB it is both a MIDI controller (the hands go out as notes, pressure, bend and CCs) and an instrument (notes in play the synth and the light).

## Playing it

- **Pads**: five notes of a pentatonic scale from the root, velocity from how fast the thumb lands, then pressure that brightens the tone. In rhythm mode: kick, snare, clap, closed and open hat.
- **Joystick**: X bends, Y adds motion (vibrato and PWM); a click picks the next scale (major, minor, suspended, Hirajoshi, In).
- **Encoder**: turn for the next patch or kit, tap to switch pads between melody and rhythm, hold and turn for the root, double tap to store a snapshot, long press to latch.

The matrix says what changed for a moment: the patch number, `ME` or `RH`, the root, the scale, `LA` for latch. A blinking red corner means the battery is low.

Not yet run on hardware: the pure parts are tested on the computer and the firmware builds.
