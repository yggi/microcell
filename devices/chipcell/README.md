# ChipCell

A four-voice retro chip synth on an ESP32-S3 or ESP32-C3, built on microcell. It plays MIDI from DIN (and USB on the S3) and sounds from one GPIO as a 1-bit PDM stream: two resistors and two capacitors make a line out, one resistor drives a piezo. The engine (`lib/microcell_core/src/microcell/chip/`) recreates the tricks of 8-bit and 16-bit machines rather than any one chip: stepped pulse widths and PWM, a 4-bit triangle, pitched LFSR noise, 4-bit wavetables, ring mod and hard sync, arpeggios and sweeps stepped by a 50 or 60 Hz frame clock, the pseudo-echo, a resonant filter, bit crushing, and sound effects borrowing a melody voice for their length.

First run on hardware 2026-12-14 (an S3, a piezo on GPIO 4 through 680 Ω): it sounds right, the piezo was barely audible, which the output gain below now addresses (not yet heard again). The audio path (I2S PDM TX in DAC line mode, the inverted second pin) is read from ESP-IDF 5.3's `driver/i2s_pdm.h`; the wiring values are below with their sources.

## The two engines

| Engine | Bank | Channel | What it plays |
|---|---|---|---|
| `chip_melody` | 1 | 1 (`midi.melody_channel`) | Notes on the first 1 to 4 voices (`chip.melody_voices`, 3 by default): poly, mono, chord arp (held notes become one voice's arpeggio), echo (a quieter 12.5 % shadow some frames later) or unison. |
| `chip_rhythm` | 2 | 10 (`midi.rhythm_channel`) | One-shot hits: the General MIDI drums (35 to 57, folded onto eight) and a row of game effects on 60 to 71 (laser, explosion, coin, jump, power-up, extra life, machine gun, alarm, hit, zap, teleport, game over). |

Factory programs (Program Change on an engine's channel, or Bank Select + Program Change where control is):

- **Melody (bank 1)**: NES Lead, Square Echo, Triangle Bass, Periodic Bass, C64 Chord Arp, SID Sync Lead, SID Filter Bass, PWM Strings, Game Boy Wave, Ring Bell, Power Fifths, 1-bit Beeper.
- **Rhythm (bank 2)**: NES Kit, C64 Kit, Arcade SFX, Sci-Fi, Beeper Kit, Amiga Crunch.
- **Snapshots (bank 0)**: eight, storable, each both engines' sound.

Performance CCs on the melody channel: 1 Motion (delayed vibrato and PWM), 74 Tone (pulse width and filter together, bipolar), 71 resonance, 73/75/72 attack, decay, release, 70 mod pitch, 76 vibrato rate, 5 glide, 7 volume; pitch bend (stepped if `bend_steps`). On the rhythm channel: 71 Punch, 72 Length, 74 pitch. CC 120 and 123 silence.

Every control is declared once in [`device.microcell`](device.microcell) (59 of them; the chip engines' are the library's `engines/chip.yaml`, shared with SoundPal), and `src/declared.h` and `platformio.ini` are written from it ([tools/declare](../../tools/declare/README.md)); the web page, `/api/manifest`, `/api/values` and the MIDI control protocol ([docs/control-protocol.md](../../docs/control-protocol.md)) come from it. USB shows two ports on the S3: *ChipCell* (music) and *ChipCell Config* (control on every channel). The management channel is off by default.

The frame clock (`chip.frame_clock`) is 60 Hz, 50 Hz or MIDI clock, one frame a pulse: at 125 BPM that is exactly 50 Hz, which is why trackers default to 125 BPM. With no clock for a quarter second it falls back to 60 Hz.

## Hear it before flashing

`tools/render_demos.cpp` renders every program to WAV with the same engine:

```bash
cd devices/chipcell
g++ -std=c++17 -O2 -I ../../lib/microcell_core/src tools/render_demos.cpp -o /tmp/render_demos
mkdir -p /tmp/chipcell && /tmp/render_demos /tmp/chipcell
```

## Build and flash

From the repo root, run `nix-shell`, then:

```bash
cd devices/chipcell
pio run -e esp32-s3                 # or -e esp32-c3
pio run -e esp32-s3 -t upload       # the S3 runs TinyUSB MIDI (no CDC): hold BOOT while plugging in
pio run -e ota -t upload            # Wi-Fi: http://chipcell.local/update (C3: -e ota-c3)
pio test -e native                  # the control table and the presets
```

Wi-Fi joins the saved network or opens the SoftAP `ChipCell-Setup` (password `12345678`) after 9 s. The web page at `http://chipcell.local` has every control, the programs, the snapshots, a keyboard and pads to audition, the pins and a firmware upload. `/api/stats` reports the render time per 2 ms block.

## Wiring

Default pins (change them on the web page under *Hardware*, applied after a restart):

| | ESP32-S3 | ESP32-C3 |
|---|---|---|
| Audio A (line or piezo) | GPIO 4 | GPIO 4 |
| Audio B (bridged piezo only) | GPIO 5 | GPIO 5 |
| MIDI in (UART RX) | GPIO 11 | GPIO 20 |
| MIDI out (UART TX) | GPIO 12 | GPIO 21 |

All of it runs at 3.3 V. Never connect a 5 V signal to a GPIO.

### MIDI in, through an optocoupler

The MIDI current loop must not share ground with the sender, so an optocoupler sits between them. A 6N138 is the common choice; an H11L1 works the same way and needs no pin 7 resistor.

```
 DIN pin 4 ──[220 Ω]──┬──────────── 6N138 pin 2 (LED anode)
                      │
                   1N4148   (cathode toward pin 2, anode toward pin 3)
                      │
 DIN pin 5 ───────────┴──────────── 6N138 pin 3 (LED cathode)
 DIN pin 2: not connected

 6N138 pin 8 ── 3.3 V
 6N138 pin 7 ──[10 kΩ]── GND
 6N138 pin 6 ──┬──────────────────── MIDI RX (GPIO 11 / 20)
               └──[1 kΩ]── 3.3 V
 6N138 pin 5 ── GND
```

- DIN pin 4 through 220 Ω to the LED anode (6N138 pin 2), DIN pin 5 to the cathode (pin 3).
- A 1N4148 across the LED, reversed (cathode to pin 2 side), protects it from a reversed cable.
- 6N138 pin 8 to 3.3 V, pin 5 to ground, pin 7 to ground through 10 kΩ (speeds the output up), pin 6 is the output with a 1 kΩ pull-up to 3.3 V, to MIDI RX.
- TRS MIDI (type A): tip is DIN pin 5, ring is DIN pin 4.

### MIDI out, two resistors

From the MIDI association's 3.3 V transmitter values (CA-033, the 2014 MIDI 1.0 electrical specification update):

```
 3.3 V ──────[33 Ω]── DIN pin 4
 MIDI TX ────[10 Ω]── DIN pin 5      (GPIO 12 / 21)
 GND ──────────────── DIN pin 2 (shield)
```

The UART idles high, so no current flows between messages. MIDI out carries a soft thru of DIN in (`midi.thru`, on by default) and the control protocol's replies to SysEx that came in on DIN.

### Line out, from one GPIO

The PDM stream is a bit stream of about 6 MHz whose average is the audio; two RC poles take the bit clock away and a capacitor takes the DC away:

```
 Audio A ──[1 kΩ]──┬──[10 kΩ]──┬──┤├──── jack tip
 (GPIO 4)          │           │  1 µF
                 10 nF        1 nF
                   │           │
 GND ──────────────┴───────────┴──────── jack sleeve
```

- First pole: 1 kΩ and 10 nF to ground (about 16 kHz). Second pole: 10 kΩ and 1 nF to ground (about 16 kHz), light enough not to load the first.
- 1 µF in series (film or electrolytic, + toward the ESP32) blocks the 1.65 V DC.
- Full volume is about 1 Vrms into a line input. For consumer line level (−10 dBV), feed the tip from a divider after the capacitor: 10 kΩ in series, 3.3 kΩ to ground.
- This is a line out, not a headphone amplifier: use an amplified speaker, a mixer or an audio interface.
- Leave `out.mode` on *Line out*.

### Piezo, from one GPIO

```
 Audio A ──[470 Ω … 1 kΩ]── piezo ── GND
```

A piezo is a capacitor (typically 10 to 50 nF): the resistor limits the current at each edge of the bit stream and, with the piezo's capacitance, low-passes it. 470 Ω is louder, 1 kΩ gentler on the pin. **Set `out.mode` to *Piezo***: the mix then gets a 250 Hz high-pass (a piezo has no bass to spend the swing on) and four times the line out's gain into a soft limiter, about 13 dB louder than *Line out* (the demos' RMS from about −20 to about −7 dBFS, `tools/render_demos.cpp` with the mode set). On *Line out* a piezo is barely audible.

A piezo is loud only near its resonance (2 to 4 kHz for a 20 to 35 mm disc) and when it is mounted: glued by its rim over a hole or a small box it is many times louder than lying loose on a desk. A bare disc gives low notes almost nothing; the triangle and filter-bass programs are the quietest on it.

### Piezo, silenced by plugging in a line cable

A switched jack's normally closed contact can carry the piezo's ground: with no plug the piezo plays, and plugging a cable in opens the contact, leaving the line out alone. Both hang from Audio A (the pin drives the piezo's resistor and the line filter's 1 kΩ together, a few mA).

```
 Audio A ──┬──[680 Ω]── piezo ── switch lug ┐  (closed with no plug)
 (GPIO 4)  │                    ring lug ───┴── GND
           │
           └── line out filter (above) ──────── tip lug
 GND ────────────────────────────────────────── sleeve lug
```

- Use the contact that opens on insertion and is **not** joined to the tip: on a stereo switched jack (5 lugs: tip, tip switch, ring, ring switch, sleeve) that is the ring's switch, with the ring lug grounded. A mono jack whose only switch touches the tip lug can't do it: the piezo would hang on the line out.
- The output stays mono on the tip; a stereo cable hears it on the left only.
- Plugging in doesn't change `out.mode`: set *Line out* when you use the jack. On *Piezo* the line out carries the high-passed, limited mix, harsh into a speaker.
- *Piezo bridged* can't share a jack this way: it has no ground.

### Piezo bridged, from two GPIOs

```
 Audio A ──[470 Ω]── piezo ──[470 Ω]── Audio B
 (GPIO 4)                                      (GPIO 5)
```

Set `out.mode` to *Piezo bridged*: pin B carries pin A's stream inverted (routed in the GPIO matrix, no extra peripheral), so the piezo sees ±3.3 V instead of 0 to 3.3 V, about 6 dB louder. No ground connection to the piezo.

## What it costs

Integer arithmetic at 32 kHz for four voices, a filter run twice a sample and the mix; floats once a 1 ms chunk for pitch and coefficients (the C3 has no FPU, so that part runs in software). The S3 build uses 79 KB of RAM and 1.1 MB of flash, the C3 build 52 KB and 1.15 MB; the render time on the device is at `/api/stats`, not yet measured on hardware.
