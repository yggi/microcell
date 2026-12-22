---
device: protocell
name: protocell
tagline: "The reference device: an ESP32-S3-Zero, an I2S amplifier and a speaker, for building and measuring sound engines."
role: reference device
status: running
order: 8
look:
  hue: orange
  ink: grey
icon:
  - "................"
  - "......####......"
  - "....##++++##...."
  - "...#++++++++#..."
  - "..#+++####+++#.."
  - "..#++#oooo#++#.."
  - ".#++#o+xx+o#++#."
  - ".#++#oxxxxo#++#."
  - ".#++#oxxxxo#++#."
  - ".#++#o+xx+o#++#."
  - "..#++#oooo#++#.."
  - "..#+++####+++#.."
  - "...#++++++++#..."
  - "....##++++##...."
  - "......####......"
  - "................"
facts:
  - label: Board
    value: Waveshare ESP32-S3-Zero, 4 MB flash, 2 MB PSRAM
  - label: Sound
    value: 48 kHz over I2S to a MAX98357A amplifier, one speaker
  - label: MIDI
    value: USB, two ports; serial in and out later
  - label: Slots
    value: 120 cells instruments, sent from cell-universe
  - label: Console
    value: load, memory, probes and the hardware test over USB serial
links:
  - label: README
    href: README.md
---

As little as a sound device can be: one core renders, the other serves MIDI and a console, and there is no screen, no Wi-Fi and nothing else to share the chip with. So what is measured here is the engine alone.

Eight of cells' seed instruments are built in and play from USB MIDI, their knobs on CCs, and a probe says how many notes each leaves room for. Programs 8 to 127 are slots: an instrument sent from cell-universe is kept there and plays without the computer. The seven free pins as touch keys come next.

Its sound path, serial loop and touch pins have passed on hardware; the cells instruments have so far run on the computer alone.
