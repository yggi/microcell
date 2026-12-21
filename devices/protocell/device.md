---
device: protocell
name: protocell
tagline: "The reference device: an ESP32-S3-Zero, an I2S amplifier and a speaker, for building and measuring sound engines."
role: reference device
status: built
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
  - label: Console
    value: load, memory, probes and the hardware test over USB serial
links:
  - label: README
    href: README.md
---

As little as a sound device can be: one core renders, the other serves MIDI and a console, and there is no screen, no Wi-Fi and nothing else to share the chip with. So what is measured here is the engine alone.

So far it plays a sine from USB MIDI and tests its own hardware. Cells instruments come next, then slots to send them to, and the seven free pins as touch keys.

Not yet run on hardware: the pure parts are tested on the computer and the firmware builds.
