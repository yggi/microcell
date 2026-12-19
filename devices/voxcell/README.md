# vox-cell

An ambient synth on the **Guition ESP32-4848S040C_I**: a 4-inch 480 × 480 IPS panel with capacitive touch on an ESP32-S3. The calm end of the family: shimmering pads, a minimal beat, playful touch, and the coloured Game of Life from cell-overview behind it. It boots into the **instrument** (below); the board's **hardware and capabilities test** (`src/hardware_test.h`, on `mc::hwtest`) is its other mode.

The board: an ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB octal PSRAM), an ST7701S panel on a 16-bit RGB bus (set up over 3-wire SPI), a GT911 touch controller (five fingers; its INT and RST are not wired, so it is polled), a microSD slot (SPI), an NS4168 I2S amplifier on a speaker plug, an IP5306 battery charger, and a CH340C serial bridge on the USB-C. The S3's own USB pins carry the touch bus and a colour line, so there is **no USB MIDI or USB audio** on this board. Pins in `src/board_4848.h`, from the vendor's schematic as the [4848S040 lab](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab) reads it (docs/02-pinout.md @ a5be6af). First run on Sebastian's unit 2026-12-18/19: chip, display (16 MHz), backlight, touch, sound (through a CJMCU-1334 on H1), frames, steady sound and Wi-Fi pass.

## The connectors on the back

Seen from the back with the cover off, USB-C on the left and the BAT plug on the right (the vendor's schematic p2 and the lab's back photo, [esp32-4848s040-lab](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab) docs/vendor/schematic-2.png and docs/images/esp32-4848S040C-back.jpg; H1 confirmed by Sebastian's DAC playing, 2026-12-19).

| Name | Where | Pins | Notes |
|---|---|---|---|
| H1, 2 × 4, 2.54 mm | lower right, beside BAT | see below | Made for the relay board. IO1, IO2 and IO40 are the I2S lines when links R25-R27 are fitted (the default); with R21-R23 they go to the amplifier instead. RXD and TXD are UART0, shared with the CH340 and P1. |
| P1, 4-pin 1.25 mm | right edge, upper | 1 VIN (5 V), 2 TXD, 3 RXD, 4 GND | With USB plugged in, 5 V is fed back onto pin 1. |
| P6 BAT, 2-pin 1.25 mm | right edge, lower | B+, B- | A 1S Li-ion with its own protection. |
| P7 Speak, 2-pin 1.25 mm | left edge, between the microSD slot and USB-C, beside the NS4168 (U4) | the amplifier's bridged output | Silent unless R21-R23 are fitted. Never ground either side. |

**H1**, pin 1 top left (the dot); the right column is labelled GND, RXD, TXD, 5V on the board, the left only GND:

| Left | | Right |
|---|---|---|
| 1 GND | top | 2 GND |
| 3 IO40: I2S DIN (relay1) | | 4 RXD (IO44, U0RXD) |
| 5 IO2: I2S WS / LRCLK (relay2) | | 6 TXD (IO43, U0TXD) |
| 7 IO1: I2S BCK (relay3) | bottom | 8 5V |

The links sit next to the NS4168 (U4): look which three are fitted. Bridging both sets gives the speaker and H1 at once.

### A CJMCU-1334 (UDA1334A) DAC on H1

Stereo line out, run on hardware (Sebastian, 2026-12-19):

| CJMCU-1334 | H1 |
|---|---|
| VIN | 8 (5V) |
| GND | 2 (or 1) |
| BCLK | 7 (IO1) |
| WSEL | 5 (IO2) |
| DIN | 3 (IO40) |

PLL, DEEM, SF0, SF1 and MUTE stay open (I2S, its clock from WSEL). If it stays silent or hisses, tie its SCLK to GND, as many of these boards need.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -e 4848s040 -t upload
pio device monitor              # at 115200
pio test -e native              # the bench, the instrument, the Game of Life, the GT911's bytes on the computer
g++ -std=c++17 -O2 -I src tools/render_bench.cpp -o /tmp/render_bench && /tmp/render_bench pad.wav 12   # hear the bench
```

Or from a browser: the flasher (microcell's Pages, `/flasher/`) lists vox-cell once a build is published. The CH340 resets the board into download mode by itself; if not, hold **BOOT**, tap **RST**.

## Playing

The touch control scheme Sebastian approved on 2026-12-19 ("vox-cell: touch control scheme"), built in four steps; steps 1 to 3 are in. The whole screen is a 24 × 24 field of the coloured Game of Life, and the field is the score:

- **A cell's colour is its note**: a degree of the scale (pentatonic minor on D), drawn on the family's pitch wheel (`mc::color::note`). Its row band is its register (four bands of six rows, D2 to D5, low at the bottom), its column its place left to right, its age how bright it sounds.
- **Each generation** (0.9 s, six to a 5.4 s breath) the living cells are counted into notes (a degree in a band); the twelve heaviest get the pad's voices, each gliding to its note's level (from its cell count), filter (young cells brighter) and pan.
- **Tap**: plants five to seven cells around the finger in the colour of the nearest living cell (or the next of the scale on an empty spot), and sounds at once.
- **Drag**: paints the cells the finger crosses in one colour; a fast stroke sparkles (opens the filters for a second).

- **Double tap**: a glider, heading away from the field's centre: a melody walking through the scale.
- **Hold** (still for 0.3 s): a living brush; the cells under the finger stay alive, its note swells and opens the harder it presses (the GT911's contact size against its first; the range is a guess until read on the board). Moved up or down while held, it paints a scale step higher or lower a cell of travel.
- **Two fingers**: spread apart, the generations slow (0.25 to 4 s); turned, the field transposes, 30 degrees a fifth (the colours follow).
- **Three or more fingers swiped** 80 px: the exhale, every cell gone over one breath (six generations).
- **Five fingers held still for 2 s**: the field freezes, its chord held as a drone; again to let it live.

Once a second finger lands, the contact is a gesture of the hand until every finger lifts: no taps, strokes or holds.

**The corners** (step 3): a finger held 1 s in a corner opens its ring, an arc of items; lifting on one picks it, lifting elsewhere picks nothing. A quick touch in a corner still reaches the field as a tap.

| Corner | Ring |
| --- | --- |
| Top left | The mood: a rule and its sound. **garden** (B3/S23, Conway's: drones, pulses, melodies), **tide** (B36/S23, HighLife: replicators, longer echoes), **moss** (B3/S12345, a maze: deep held drones), **rain** (B2/S, Seeds: sparks, bright and short), **coral** (B35678/S5678, Diamoeba: swelling chords) |
| Top right | The scale: pentatonic minor (the default) or major, dorian, lydian, whole tone; each cell keeps its degree |
| Bottom left | vol − / vol + (5 % a step), light − / light + (five steps from `BL_FLOOR`), test (the hardware test) |
| Bottom right | Eight scenes in Preferences (`scene0`..`scene7`: the cells, mood, scale, key and rate): lift on a slot to load it; rest on it 1.5 s (a ring fills round it) to keep the field there |

Mood, scale, volume and light are kept across restarts.

Still to come: grains, shimmer, the pulse and MIDI (step 4).

`src/instrument.h` (the field, the gestures, the scoring and voice allocation, moods, scales, scenes), `src/rings.h` (the corners), `src/engine.h` (the targets played by the pad and reverb), `src/look.h` (the colours) are pure; `src/play.h` hosts them on the board. `tools/play_session.cpp` plays a scripted minute on the computer to a WAV, with frames of the field (three are `screenshots/`, the homepage's gallery):

```bash
g++ -std=c++17 -O2 -I src -I ../../lib/microcell_core/src tools/play_session.cpp -o /tmp/play_session && /tmp/play_session /tmp
```

Serial: `vol N` (0-100, kept), `test` restarts into the hardware test (as the bottom-left ring's test does). The test's header's left plays again.

## The test

Two columns of checks; a tap opens one, the header's left goes back, **Report** shows every line (also sent to the serial port). Checks you judge have **Pass** and **Fail**; every check has **Skip**.

- **Chip**: the S3, 16 MB flash, 8 MB PSRAM, internal RAM free.
- **Display** (yours): colour bars (white, yellow, cyan, green, magenta, red, blue, black: a red and blue swap or a byte swap shows here), gradients, a grid. **Clock** steps the pixel clock (8, 12, 16 MHz) and restarts; flicker or drift says it is too high.
- **Backlight** (yours): **Frequency** steps the PWM on the driver's EN (20 kHz down to 250 Hz, kept in prefs `blhz`; 1 kHz by default); a finger held on the panel dims it, letting go sets it full and says the duty. At 20 kHz the driver cut out below 838 of 1023; at 1 kHz it dims evenly down to about 166.
- **Touch**: rings follow up to five fingers; passes at three at once.
- **Sound out** (yours): eight pad voices with the reverb at 48 kHz over I2S. **Side** plays both, left only or right only: the NS4168 plays the right side; a DAC on H1 plays both. A drag sets the volume.
- **Synth budget**: a pad voice and the reverb timed on core 1; passes when 12 voices and the reverb fit half a core.
- **Cells note**: the seed's heaviest instruments (`src/cells_instruments.h`: ensemble_kit, synthstab, clarinet, written by `tools/cells_instruments.py` from cells' native vectors at microcell's pin) read from their bytecode and played by microcell's cells library (`lib/microcell_core/src/microcell/cells/`, in float), each timed on core 1 with one key and with eight on its voice; passes when 24 notes of the heaviest fit half a core. `tools/cells_vectors/run.sh` proves the library against cells' own renders (bit-exact in double). `src/cells_note.h`, the first spike of it, stays with `tools/cells_golden/run.sh`, its proof (-92 dB).
- **Frames**: a full frame timed, then the Game of Life (32 × 20 cells of 15 pixels, fading in and out, only changed cells drawn); passes at 30 frames a second. A finger drops cells.
- **Steady sound**: 12 voices playing for 10 s while the lower screen is redrawn in full every loop; **+ Flash** adds flash writes, **+ Wi-Fi** a scan. Passes with no underrun (a DMA buffer sent as silence).
- **microSD**: 256 KB written and read back, timed (skipped without a card).
- **MIDI on H1**: **Start** puts UART0 at 31250 baud (the serial report pauses until **Stop**) and sends a note every half second; a wire from TXD to RXD loops it back, a keyboard on a 3.3 V MIDI board's input shows what it sends.
- **Wi-Fi**: a scan, then the radio off.

Serial commands (115200): `report`, `pclk N` (6 to 20 MHz, kept, restarts).

## How it is built

- **The panel**: `src/display_4848.h` sets the ST7701S up over 3-wire SPI (the list lifted from LovyanGFX 1.2.7's `Panel_ST7701_guition_esp32_4848S040`), then runs the RGB bus with ESP-IDF's `esp_lcd` from one frame in PSRAM through two 10-line **bounce buffers** in internal RAM; the lab found the picture flickers without them whenever the CPU draws. LovyanGFX draws straight into that frame.
- **Cores**: the audio task alone on core 1 at a high priority; the loop, the panel's bounce buffers, touch and Wi-Fi on core 0.
- **Sound**: `mc::out::AudioI2s` (`lib/.../out/audio_i2s.h`), stereo 16-bit at 48 kHz, 64-frame blocks, eight queued (about 10 ms), underruns counted.
- **Touch**: `mc::in::Gt911` (`lib/.../in/gt911.h`), polled each loop.
- **The bench** (`src/bench.h`): a pad voice (three band-limited saws, a state-variable low-pass, a slow envelope) and a stereo reverb (four delay lines in a Hadamard mix, two all-passes a side), float. It is for measuring; the instrument's engine is to come.
- **The Game of Life** (`src/life.h`): cell-overview's rule (a newborn takes its parents' majority colour) and palette.
