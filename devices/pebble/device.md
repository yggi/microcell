---
device: pebble
name: Pebble
tagline: "Six touch pads and a knob: chords played as arpeggios, and the whole device is one declaration."
role: synth
status: built
order: 9
look:
  hue: teal
  ink: amber
icon:
  - "................"
  - "................"
  - ".....######....."
  - "...##++++++##..."
  - "..#++++++++++#.."
  - ".#++oo+oo+oo++#."
  - ".#++oo+oo+oo++#."
  - "#++++++++++++++#"
  - "#++oo+oo+oo++++#"
  - "#++oo+oo+oo+xx+#"
  - ".#++++++++++xx#."
  - ".#++++++++++++#."
  - "..##++++++++##.."
  - "....########...."
  - "................"
  - "................"
facts:
  - label: Board
    value: protocell's, a Waveshare ESP32-S3-Zero with a MAX98357A amplifier
  - label: Hands
    value: six touch pads, a chord each, and a knob on the filter
  - label: Sound
    value: one voice of cells through cells' own arpeggiator, 48 kHz
  - label: MIDI
    value: USB, two ports
  - label: Written by hand
    value: one file, device.microcell
links:
  - label: README
    href: README.md
  - label: Its declaration
    href: device.microcell
---

Pebble is what microcell is meant to make easy: a device that is described, not programmed. Its file says which parts it has and on which pins, in YAML, and what it plays, in five lines of cells. Everything else is written from that: its controls, its build, the bytecode of its piece. There is no main.cpp.

Touch a pad and its chord climbs, note by note, as long as you hold it. Two pads together are one bigger chord. The knob opens the filter, and the rest (tempo, rate, gate, order, octaves, space, release) is set from cell-universe or by MIDI.

It has played on the computer and has not run on hardware yet.
