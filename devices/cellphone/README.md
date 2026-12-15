# pocketcell

The groove phone on a classic **Cheap Yellow Display** (ESP32-2432S028R): a retrofuturistic 8-bit pseudo-smartphone whose apps are sound toys on the chip synth, each playing on in the background so switching between them builds a groove. The plan: [docs/cell-phone.md](../../docs/cell-phone.md), tracked in [#42](https://github.com/yggi/microcell/issues/42). `pocketcell` is a working name.

**Today pocketcell is its hardware and capabilities test**: one firmware that checks every part of the board the phone would use, on its own screen, one by one, and measures what the concept depends on. It stays as the phone's test mode once the apps exist. It has run on a USB-C CYD (panel `ILI9342 inv`); the results are in the plan.

The board: an ESP32 (4 MB flash, no PSRAM), a 2.8" 320 × 240 SPI panel, an XPT2046 resistive touch panel, a CH340 USB serial bridge (so no USB MIDI, ever), a speaker plug behind an SC8002B amplifier on the DAC's GPIO26, a microSD slot, an RGB LED, a light sensor. Pins in `src/board_cyd.h`, from cheapyellowdisplay.co.uk and espboards.dev, not yet confirmed on a unit.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -e cyd -t upload
pio device monitor              # the report, at 115200
```

Or from a browser: the flasher (microcell's Pages, `/flasher/`) lists pocketcell once a build is published.

The first start asks for the touch calibration: tap the centre of four crosses (a stylus or a fingernail is best). It is kept; to redo it, press **BOOT** within two seconds of it starting, while the screen asks (not held through reset: that is the ROM's download mode), type **`calibrate`** on the serial port, or tap *Calibrate* in the Touch check.

### The panel type

Revisions carry different panel controllers, and the wrong one shows a scrambled, mirrored or inverted picture rather than failing. The type is kept in prefs; change it without touch in either of two ways:

- **BOOT** on the calibration screen tries the next type and restarts (it stays on the calibration screen until one shows the crosses where they belong);
- **`panel N`** typed on the serial port (115200, then Enter), from any screen.

| N | Panel | Seen on |
| --- | --- | --- |
| 0 | ILI9341 | the original micro-USB board |
| 1 | ILI9341, colours inverted | |
| 2 | ST7789, colours inverted | some later batches |
| 3 | ST7789 | |
| 4 | ILI9342 (320 × 240 natively) | the USB-C revision (openHASP issue 544, ESPHome users); as ILI9341 it shows a mirrored portrait picture with noise along the bottom |
| 5 | ILI9342, colours inverted | |

Once the picture is right, the Display check's *Panel* button cycles the same list.

The panel's SPI write clock is 40 MHz; **`spi 55`** or **`spi 80`** on the serial port tries faster (kept, with a restart; `spi 40` goes back). The CYD has no tearing-effect line from the panel, so a full-frame redraw tears whatever the clock; the phone will redraw only what moves.

## The test

The list of checks fills the screen in two columns; tap one to open it. **< label** at the top left goes back to the list, **Report** at the top right shows the whole report (and prints it). Checks marked *yours* wait for your **Pass** or **Fail**; the rest decide by themselves. **Skip** marks a check that doesn't apply (no card, no jumper).

| Check | What it proves | How it decides |
| --- | --- | --- |
| Chip | ESP32 revision, cores and clock, flash, PSRAM, free heap and its largest block, the app against its slot | auto, at start |
| Display | colour bars, gradients per channel, a 10 px grid; what the controller answers to RDDID and ID4 | yours; *Next*; *Panel* tries the next panel type and restarts |
| Touch | three taps in a row within 12 px of a target | auto; *Calibrate* |
| Speaker | two bars of bass, kick and hat from the chip synth, 32 kHz, through the DAC and the amplifier; the DAC off after half a second of silence (an idle DAC hisses through the amplifier) | yours; *Play*; *Volume* (1/64 to ×2 in doublings, 1/16 to start) |
| Synth budget | one chip (4 voices, all sounding) rendered for a second of audio: its share of a core, and how many voices fit in 60 % of one at 32, 22 and 16 kHz | auto: pass when 10 voices fit at 32 or 22 kHz (the concept's five apps) |
| Frame rate | a 320 × 240 sprite pushed to the panel, 16 colours (38 KB) or 8 bits (77 KB); the time a full frame takes at the SPI clock set | auto: pass at 25 fps or more; *8 bit* / *4 bit* |
| Timing | a 1 ms tick's worst and mean lateness while the screen redraws every loop (and the audio runs, once the Speaker check started it) | auto after 10 s: pass under 500 µs |
| RGB LED | red, green, blue and white in turn | yours |
| Light sensor | the reading moves when you cover the sensor and light it | auto: a span over 200 |
| microSD | a card mounts on VSPI, 32 KB written and read back | auto, at start; *Again* |
| Wi-Fi | a scan sees networks | auto; *Scan* |
| USB serial | a line typed in a terminal at 115200 comes back: the way a browser would talk to it (Web Serial) | auto |
| CN1 pins | with a jumper from GPIO22 to GPIO27, each drives the other high and low | auto; *Again*; Skip without a jumper |
| BOOT button | the BOOT button reads pressed and released | auto |

The test itself is `mc::hwtest` (`lib/microcell_core/src/microcell/hwtest/`), the mechanism fifth's spike introduced, made general: a device declares its checks and hands over its screen.

## The report

Every result is also a line on the USB serial port; *Report* prints them all:

```
pocketcell hardware test 0.0.1-test, board CYD (panel ILI9341)
pocketcell check chip pass: ESP32 rev 3.1, 2 cores 240 MHz, flash 4 MB, PSRAM 0 KB, ...
pocketcell check budget pass: a chip takes 9.5% of a core; voices in 60%: 24 at 32k, ...
...
pocketcell summary 12 pass, 0 FAIL, 2 skipped, 0 open
```

Paste the report into the project thread: the groove phone's sample rate, voice count and frame budget are planned from it.

## Concept art

The phone's screens are drawn by the picture chip (`lib/microcell_core/src/microcell/ppu/`: 8 × 8 tiles in four banks, a 64-colour master palette, 8 + 8 four-colour palettes, a scrolling map split into bands, a window and 64 sprites, pushed to the panel a dirty cell row at a time). `tools/render_screens.cpp` draws the concept screens with it on the desktop, through the same `flush()` the panel will get, and checks every frame against a full render:

```bash
g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/render_screens.cpp -o /tmp/render_screens
mkdir -p /tmp/cellphone && /tmp/render_screens /tmp/cellphone   # PPM stills, a walk-through, the CHR sheet
```
