# protocell

microcell's reference device: a Waveshare **ESP32-S3-Zero** and a **MAX98357A** amplifier with a speaker, for writing sound engines, running cells' microcode, measuring both, and trying cell-universe against something small.
The plan it follows: [protocell](https://claude.ai/artifact/4BFxsFaUsp9WqEWcv6qX8C) (approved 2026-12-21). This is its step 1, the sound path and its proof; a sine stands where the cells instruments go in step 2.

It has no Wi-Fi: the radio's tasks and interrupts would be in every measurement.

Not yet run on hardware.

## Wiring

| GPIO | To |
| --- | --- |
| 1 | the amplifier's GAIN: high about 3 dB, open 9 dB, low 12 dB |
| 2, 3, 4 | its DIN, BCLK, LRC |
| 5, 6 | MIDI out and in, later; joined by a jumper now, which the hardware test plays through |
| 7 to 13 | free, for touch and voltage (7 to 10 on ADC1) |
| 43, 44 | UART0: the console, beside the USB one |
| 21, 0 | the board's LED and its BOOT button |

The amplifier's Vin is on 5V, its SD on 3V3: it plays the left slot, and only a stopped clock silences it. Both slots carry the same mono signal.

3.3 V on GAIN is two thirds of the amplifier's 5 V, at the lower edge of its 3 dB band (the datasheet), so that setting may not hold; the `gain` check lets you hear it. The amplifier may read GAIN only as it powers up; the check tells that too.

A limiter keeps every sample under a ceiling that follows the gain (-3.1 dB of full scale at 9 dB, -6.1 at 12, none at 3): 2.5 V RMS into the speaker, 1.6 W at 4 ohms, about what a 500 mA USB port can feed beside the board. The numbers are the datasheet's, not measured.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -t upload -t monitor       # the console: help lists what it does
pio test -e native
```

The first flash: hold BOOT while plugging it in, then upload. Once protocell runs, the USB-C is its own USB device, and a later upload resets it into download mode through its serial port; if that fails, BOOT again. The [flasher](../../web/flasher/README.md) does both, and updates over MIDI.

## Playing it

The USB-C carries two MIDI ports and a serial port. **protocell** plays: notes on any channel reach the engine, CC 7 is the volume. **protocell Config** is the control protocol's configuration port ([control-protocol.md](../../docs/control-protocol.md)): identity model 7, the manifest, NRPNs, updates.

A tap on BOOT plays a short phrase; holding it silences everything. The LED is the sound's health: green, amber under strain (over 80 % of a block), red late; it brightens as something plays.

## The hardware test

`test` runs every check, `test NAME` one, `test list` says what they are, `test stop` ends it. It takes under two minutes, a line a check: `pass`, `FAIL`, or `yours` where only you can say.

| Check | What it does |
| --- | --- |
| `memory` | 4 MB of flash and 2 MB of PSRAM are there |
| `usb` | a computer took the USB device |
| `amp` | GPIO 1 let go and read: the amplifier holds its GAIN pin at about half its supply |
| `gain` | the same chord at 3, 9 and 12 dB: yours |
| `speaker` | five octaves in semitones: yours |
| `loop` | 64 MIDI messages out of 5 and into 6, each timed |
| `led` | red, green, blue: yours |
| `steady` | a minute of eight voices, the chord changed every half second: no late block, no underrun, no message late or lost, and as many blocks as 48 kHz makes |
| `touch` | pins 7 to 13 at rest, then touched: their raw counts and how far they rise |

## Measuring

- `load`: what the audio task's blocks cost since the last look (mean, worst, the engines and the output stage apart), its stalls, its health.
- `mem`: the heaps, the allocations of each core, the stacks.
- `probe voices`: a table of 0, 1, 4 and 8 sine voices, then 8 with every touch pin read beside them.
- `chord N`, `note N`, `volume`, `gain`, `touch`, `scan on|off`, `log`.

[docs/realtime.md](../../docs/realtime.md) says what the figures are. For cells' own cost on this board, `pio run -d tools/cells_bench -e s3-psram-quad -t upload` ([the cells bench](../../tools/cells_bench/README.md)).

## Inside

| File | What it is |
| --- | --- |
| `src/board.h` | the pins |
| `src/controls.h` | the controls and the identity |
| `src/output.h` | the output stage: mono, volume, limiter; pure |
| `src/audio.h` | the audio task: the library's engine stage (two slots, the sine in the second), the output stage, I2S |
| `src/checks.h`, `src/hardware_test.h` | the checks' verdicts (pure), and the measuring |
| `src/main.cpp` | the tasks, MIDI, the console, the LED, the button |

**Core 1 is the audio task's alone**: 64 frames at 48 kHz, 1.33 ms, with four such buffers in DMA (5.3 ms). A task made without naming a core is put on core 0 (`main.cpp` wraps the call): TinyUSB's own is one, at the highest priority there is, and would otherwise run before the audio when it landed on core 1.
Only the midi task writes to the engines; the console, the button and the test hand it their messages.

An engine of your own implements `mc::engine::Engine` (`lib/microcell_core/src/microcell/engine/engine.h`) and takes the sine's place in `audio.h`; everything above measures it.

The flash (4 MB): two 1.5 MB app slots, 896 KB for the instruments and pieces of the steps to come.
