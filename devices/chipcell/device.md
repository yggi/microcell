---
device: chipcell
name: ChipCell
tagline: A four-voice retro chip synth that plays MIDI and sounds from a single pin, as a line out or a piezo.
role: synth
status: running
order: 2
look:
  hue: rose
  ink: indigo
icon:
  - "................"
  - "...o.o.o.o.o...."
  - "...o.o.o.o.o...."
  - "..###########..."
  - "..#+++++++++#..."
  - "..#o++++++++#..."
  - "..#+++++++++#..."
  - "..#ooo++ooo+#..."
  - "..#++o++o+o+#..."
  - "..#++oooo+oo#..."
  - "..#+++++++++#..."
  - "..#+++++++++#..."
  - "..###########..."
  - "...o.o.o.o.o...."
  - "...o.o.o.o.o...."
  - "................"
facts:
  - label: Sound
    value: one GPIO as a 1-bit PDM stream; two resistors and two capacitors make a line out
  - label: MIDI
    value: DIN in through an optocoupler; USB on the S3 (music and config ports)
  - label: Frame clock
    value: 60 Hz, 50 Hz or MIDI clock
links:
  - label: README
    href: README.md
  - label: Demo renders
    href: tools/render_demos.cpp
---

The engine recreates the tricks of 8-bit and 16-bit machines rather than any one chip: stepped pulse widths and PWM, a 4-bit triangle, pitched LFSR noise, 4-bit wavetables, ring modulation and hard sync, arpeggios and sweeps stepped by a 50 or 60 Hz frame clock, the pseudo-echo, a resonant filter and bit crushing. Sound effects borrow a melody voice for their length.

It is the library's `chip/` engine, so cell-phone's apps, SoundPal Color and ChipCell all sound alike, and every program can be rendered to WAV on a computer before flashing.

## Playing it

- **Melody** on channel 1: poly, mono, chord arp (held notes become one voice's arpeggio), echo or unison over the first one to four voices.
- **Rhythm** on channel 10: the General MIDI drums folded onto eight, and a row of game effects on 60 to 71 (laser, explosion, coin, jump, power-up, extra life and more).
- **Performance CCs**: 1 Motion (delayed vibrato and PWM), 74 Tone, 71 resonance, the envelope on 73, 75 and 72, glide on 5. Pitch bend can be stepped.

First run on hardware on 2026-12-14: an S3 with a piezo on GPIO 4. It sounds right.
