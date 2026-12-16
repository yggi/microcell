---
device: companion
name: KeyCompanion
tagline: A suitcase rig's brain on an AtomS3R. A Launchkey Mini MK4 as its hands, a SAM2695 as its voice, three MIDI buses to the rest.
role: brain
status: rig
order: 6
look:
  hue: wood
  ink: red
icon:
  - "................"
  - "................"
  - "................"
  - "################"
  - "#++++++++++++++#"
  - "#+o+o+o+o+o+o+o#"
  - "#++++++++++++++#"
  - "#oxoxo#oxoxoxo##"
  - "#oxoxo#oxoxoxo##"
  - "#o#o#o#o#o#o#o##"
  - "#o#o#o#o#o#o#o##"
  - "################"
  - "................"
  - "................"
  - "................"
  - "................"
facts:
  - label: Hands
    value: Novation Launchkey Mini MK4 over USB host, in DAW mode
  - label: Voice
    value: M5Stack Unit MIDI (SAM2695) on bus A
  - label: Buses
    value: A the SAM2695, B a LiveTrak L6max, C external synths (TRS type A)
links:
  - label: README
    href: README.md
  - label: CC reference
    href: docs/suitcase_midi_cc_encoder_reference.md
---

Verified on the full suitcase rig: the Launchkey over USB host with its pads, encoders and OLED; the SAM2695 on bus A, a Zoom LiveTrak L6max on bus B, a Circuit Tracks, an EP-133 and other synths on bus C, and updates over Wi-Fi.

## What it does

- **Surface**: one table-driven grammar for five modes and their banks. Tap latches, hold is momentary, routing is guarded.
- **Sequencing**: an 8-track step sequencer (p-locks, ties, ratchets, copy), polymetric Euclidean lanes beside it, and a Cells loop player with bar cue and loop.
- **Performance**: a mixer with tap and hold for mute and solo, FX throws, beat repeat and kill.
- **Kept across reboots**: track routes and programs, transposition and scale rules, the L6max's map, Wi-Fi and the Cells piece.

Its engine moved into the library as `brain/`, which fifth runs too. A scripted session played on companion before and after each step of that move must send the same bytes.
