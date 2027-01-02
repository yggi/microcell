# microcell

Lean, hard-real-time firmware core for **musical microcontroller devices** (ESP32 family), part of the [cells](https://github.com/yggi/cells) ecosystem.

Today microcell is a header-only C++ library (`mc::`) plus the devices built on it. The goal is an esphome-style **declarative firmware generator**: you describe a device (board, MIDI transports, controllers, sound/light engines, parameters), and microcell generates and builds the firmware. Pebble is there: one file, `device.microcell`, names its parts in YAML and plays a piece of [cells](https://github.com/yggi/cells), and all its firmware is written from that ([tools/declare](tools/declare/README.md)). ChipCell, SoundPal and ChromaField are by half: the same file declares their boards, pins, controls, inputs and routes, and their `main.cpp` is by hand.

## Layout

```
shell.nix                 shared Nix (FHS) dev env: PlatformIO, esptool, node 22, …
platformio.ini            native env → unit tests for the library
lib/microcell_core/       the library (src/microcell/*.h), its engines' controls declared (engines/*.yaml), and the parts a device is put together from (parts/*.microcell)
test/test_microcell_core/ library unit tests (native)
devices/
  companion/              AtomS3R + Launchkey Mini MK4 + SAM2695 suitcase companion
  chromafield/            ESP32-S3/C3 LED matrix / strip MIDI visualizer (any WxH, down to 1D)
  chipcell/               ESP32-S3/C3 four-voice retro chip synth: MIDI in, 1-bit PDM line out or piezo
  soundpal/         ESP32-S3 Super Mini handheld: touch pads, joystick, encoder; the chip synth and an 8x8 chroma field
  fifth/                  M5Stack Tab5 (ESP32-P4): the DAW-less brain; today its hardware test
  cellphone/              classic Cheap Yellow Display (ESP32): cell-phone, the groove phone; its shell, with the hardware test as test mode (plan: docs/cell-phone.md)
  voxcell/                Guition ESP32-4848S040 (S3, 4" 480x480 touch): vox-cell, the ambient synth: a Game of Life field you play by touch, its hardware test behind a corner
  protocell/              Waveshare ESP32-S3-Zero + MAX98357A: the reference device for sound engines, cells and their measurement; plays eight seed instruments over USB MIDI, and those cell-universe sends to its slots
  pebble/                 the same board with six touch pads and a knob: an arpeggiator written as one declaration, no main.cpp
examples/
  input_monitor/          the input modules on real pins, printed over USB serial (bring-up of a device's controls)
  light_demo/             the chroma field on an 8x8 WS2812 matrix through the light output (bring-up of a matrix)
tools/
  chroma_golden/          replays one session on ChromaField's engine at a commit and now, compares every frame
  companion_golden/       plays one session on companion at a commit and now, compares every byte it sends
  declare/                a device's device.microcell or device.cells into its plain form, and its tables, boards, piece and build files from that
  release/                what CI builds, checks and publishes as a release (docs/releases.md)
web/
  site/                   the homepage (on Pages at /): a card a device and a page each, from devices/*/device.md
  flasher/                updates over USB MIDI and full flashes over USB serial, from a browser (on Pages at /flasher/)
```

Each `devices/<name>/` is a standalone PlatformIO project that pulls in the library via `lib_extra_dirs = ../../lib`, with a `device.md` that is its page on the homepage ([web/site](web/site/README.md)).

Built firmware is never committed: CI builds every device for every board, a tag `vX.Y.Z` makes a GitHub Release, and Pages serves the files to browsers ([docs/releases.md](docs/releases.md)).

## Library modules (`lib/microcell_core/src/microcell/`)

| Header | Provides |
|---|---|
| `midi.h` | `mc::MidiMsg`, `mc::MidiOut` / `MidiIn` |
| `uart_midi.h`, `usb_midi_host.h`, `usb_device_midi.h` | MIDI transports: DIN/TRS UART, USB host, USB device (up to four named cables; a lost connection counted and logged, `usb_watch.h`); SysEx handed whole to `onSysEx()` |
| `usb_midi_link.h` | `mc::UsbMidiLink`: one USB MIDI device seen from the host, whatever stack reaches it (`UsbMidiHost` on ESP-IDF's host library; fifth's on TinyUSB); pure |
| `clock.h` | `mc::MasterClock`, `mc::MidiClockOut`, `mc::ClockListener` |
| `scales.h` | `mc::music`, `mc::TransposeEngine` |
| `event_loop.h` | `mc::EventLoopPlayer`: plays pre-realized timed MIDI loops (cells pieces) |
| `cells/loop_json.h` | `mc::cells::LoopJsonParser`: a pushed Cells loop (cells-loop/v1 JSON) into the player's staging buffer, zero-heap, with its `free()` bindings; pure |
| `seq/euclid.h` | `mc::seq::EuclidLane`: Euclidean lanes, pure: pattern, rotation, accents, probability, mutation, ratchet and tie gates, per-lane rates, arpeggios |
| `voice/gear.h`, `voice/voices.h` | `mc::voice::Voices`: where notes and sound go: output ports, each with the gear on it, and routes (named sets of ports) a track, a loop or the keys play on; a sound parameter (`Tone`) or a program goes out as each port's `Gear` spells it (General MIDI by default); note activity for pad flashes; pure |
| `gear/` | external gear, in firmware: `gm.h` (GM names, GS kits), `sam2695.h` (the SAM2695: boot reset, master effects, a `voice::Gear` of GS NRPNs and its drum part), `livetrak_l6max.h` (the Zoom L6max's CC map and strips), `circuit_tracks.h` (its master filter) |
| `seq/sequencer.h` | `mc::seq::Sequencer`: 8 tracks of up to 32 steps on the clock, chords from a note pool, p-locks, ties, ratchets, per-track length, rate, swing and probability bias, Euclidean lanes beside the pattern, roll, kill, mute and solo, recording; plays on `voice::Voices` by route; a device gives the tracks it starts with |
| `cells/bridge.h` | `mc::cells::Bridge`: a Cells loop on a device: the loop player on its voices, `free()` bindings as parameters, one loop saved in LittleFS |
| `mix/solo.h` | mute and solo as a mixer has them, over any strips; pure |
| `keys/live.h` | `mc::keys::LiveKeys`: keys played live on voices, each release where its press went, the pedal and a pad held as a sustain lifted where they went down |
| `keys/strikes.h` | `mc::keys::Stack`, `Strikes`, `Field`: a few pins or pads as an instrument to be struck, three small processors: which tone a key is by those held before it, how the tones are struck, struck again, breathed on and damped, and the firmest press and nearest hand of them all; pure |
| `surface/page.h`, `surface/nav.h`, `surface/pads.h` | a control surface's pages, pure: `Page` (what a bank's pads and encoders do, its pad colours and encoder values), `Nav` (modes and banks from a device's table, a bank remembered per mode), pad gestures (tap = latch, hold = momentary), activity decay and 7-bit colours |
| `surface/launchkey_mk4.h` | `mc::surface::LaunchkeyMk4`: the Novation Launchkey Mini MK4 over a `UsbMidiLink` as a surface: DAW mode, relative encoders, pads, buttons, OLED and pad colours as events |
| `brain/` | `mc::brain::Brain`: the brain of a DAW-less rig, wired once (`brain.h`): clock, eight tracks, keys, a Cells loop, the gear on three ports (`routes.h`, `tracks.h`), the Launchkey's pages (`surface.h`, `surface_core.h`, `pages/`, `ux/` the grammar and colours) and the controls the config port reaches (`controls.h` rows, `host.h`); companion and fifth run it, `tools/companion_golden/` checks its bytes |
| `engine/beat.h` | `mc::engine::Beat`: 24 ticks a beat on the audio's own timeline, at a tempo of its own or following a host's uneven MIDI clock, each told ahead for its exact frame (`Port::put`); pure |
| `ui/widgets.h` | `mc::ui`: display-agnostic screen widgets (bars, meters, labels) and the dark palette, zero-heap |
| `cells/bytecode.h`, `cells/dictionary.h`, `cells/parser.h` | a cells text as bytecode (cells' spec, `docs/language/bytecode.md`, pinned by `tools/cells_vectors/pin.txt`): its header read (version 3: the piece's own words, its parameters and every control, for a device to draw), its tokens read, then parsed into the core's tree (profile 0's forms, profile 1's stepped braids, and of profile 2 so far `free(…)` on a rate, references moved, `&a^1`, `&a^$-2`, `tags=`, grids of ratios, `map=ratios 1 9/8 5/4`, picks and turns, `&m[0:4]`, `&m[-1]`, `&m[>>2]`, `mirror`, `inverse(&m)`, `degree(&m, 4)`, a tap's restart, `step=pulse/4%8m`, steps by chance, `0?.7`, `chance=`, choices, `[0|2|4]`, `[0 2|&a]`, and chances and counts read from a cell, `x?&p`, `x*&r`); pure |
| `cells/lengths.h` | every length a piece gives as a time (`glide=8n`, `attack=&bar/4`, `map=adsr .01 8n 0 4n`, cells' decision 154) made the seconds it lasts, once the piece is parsed; pure |
| `cells/plan.h` | the planner (#63): a piece's notes as cells lays them, for profile 1's stepped braids on constant clocks, meters and sections, pitch sums (the finest line starts the notes, the others bend them), references moved by degrees or semitones, picked, turned (in a mix too) or inverted, lines there and back (`mirror`), a tap's restart, steps dropped by chance and choices (of notes, cells or sequences) drawn as cells draws them, seeded or on what their line plays, counts, chances and shares read from a cell at each step, grids of ratios, a card of two steps as left and right, clocks on a cell's laps (`cycle(&bar)/4`), voice parameters and pitch sums moved by ramps and lines, laid a window at a time (held to cells' events by `tools/cells_vectors`); pure |
| `cells/drawkey.h`, `cells/wave.h` | what a line's chances and a noise are drawn on where no `seed=` is written (cells' draw key; a noise's place in the noise), and a voice of no `s=` played as its braid's own waveform; pure |
| `cells/live.h` | a piece played live (#63): the planner on one core a window ahead, a lock-free queue of cues, a synth for each voice on the other core, in mono or stereo, its MIDI cards sent as timed messages (held to cells' own player by `tools/cells_vectors`); pure |
| `cells/press.h`, `cells/render.h` | `mc::cells::render::Synth`: a cells instrument rendered as cells renders it (held within -80 dB of cells' own vectors in CI), knobs turned live, `MC_CELLS_FAST` for MCUs (choke, forget, tables) |
| `cells/voice.h` | `mc::cells::Voice`: a polyphonic voice from a cells instrument's bytecode, one `Synth` a layer, each layer at its own octave, mixed by share, its knobs turned one at a time, its history forgotten; vox-cell's voice |
| `cells/instrument.h`, `cells/engine.h` | `mc::cells::Instrument`: any cells instrument played by keys, how they reach its voices worked out from its bytecode (a kit's drums on their notes, a mix's voices together), a silent voice costing nothing; `mc::cells::Engine`: one in an engine slot, by MIDI, exchanged while the sound runs, the start of a chord's keys spread over the blocks that can pay for them; protocell's instruments |
| `cells/value.h` | a slider (`free(…)`) set in a piece's bytecode, as cells' encoder would write it; pure |
| `device/run.h` | a whole device from its declaration, for an ESP32-S3: `spec.h` (what [tools/declare](tools/declare/README.md) writes of it; pure), `keys.h` (pads as notes and chords; pure), `sound.h` (the audio task, I2S), `pieces.h` (the piece's two halves, built off the audio core) and the rest: USB, the control protocol, routes, what is kept, updates, a light and a console; Pebble |
| `cells/library.h`, `cells/shelf_fs.h` | a device's slots of cells pieces filled over SysEx: checked, written whole or not at all, listed, read back, and what plays now with its knobs' names ([docs](docs/control-protocol.md#cells)); the slots as files |
| `screen/compositor.h` | `mc::screen::Compositor`: a screen in square tiles, three layers (the device's ground, a grid of cells, an overlay of shapes), a tile drawn whole into a sprite only where what it wants differs from what it shows |
| `screen/elements.h` | round touch elements drawn into a tile: a halo, a bevelled button, a knob (segmented track, lit rising arc, pointer, setting tick), a pill, a 565 blend |
| `screen/dream.h` | `mc::screen::dream::Dream`: an endless zoom into patterned tiles whose pixels become tiles again, for an idle screen; pure, deterministic from its seed |
| `ui/face.h`, `ui/json.h` | a face as data in cell-universe's DeviceFace shape (areas, keys, parts as panels bound by NRPN), read from JSON, checked as cell-universe checks it, laid out into rectangles; a small JSON reader; pure, they allocate (boot, not the real-time path) |
| `ui/gesture.h`, `ui/curves.h`, `ui/text.h`, `ui/hues.h` | `mc::ui`: a finger told apart (tap, hold, repeat, drag), the shapes of a filter, an envelope and a vibrato to draw, text fitted to its room, colours by name from the picture chip's palette; shared by fifth's face and cell-phone's shell; pure |
| `ui/magnify.h`, `ui/slide.h`, `ui/finger.h` | a control drawn large while a finger works on it, by its node's `magnify`; a value slid by a finger so that both its ends are in reach at a screen's edge too; a touch target's size in millimetres, and the control a finger beside it means; pure |
| `params.h` | `mc::ParamRegistry`: named parameters, NVS persistence, CC hooks (the companion) |
| `controls.h` | `mc::Control`, `mc::ControlTable`: a device's controls declared once, its manifest |
| `kept.h` | `mc::KeptValues`: every control's value as one blob for NVS, refused by a firmware with other controls; defaults; a performance CC to its control; pure |
| `sysex_inbox.h`, `net_control_api.h` | SysEx taken on the MIDI task and answered on another; the web page's `/api/manifest`, `/api/values`, `/api/control` and programs for any control table |
| `control_protocol.h` | `mc::ControlProtocol`: NRPN, Bank Select + Program Change and SysEx on a config port or management channel ([docs/control-protocol.md](docs/control-protocol.md)) |
| `storage.h` | `mc::Storage` (NVS) |
| `net_shell.h`, `net_http_sync.h` | on-demand Core-0 Wi-Fi/HTTP/OTA shell, `/api/params` |
| `setup_about_esp.h` | what a device without a network answers the flasher's setup with: its chip, flash and MAC |
| `log.h` | `mc::RemoteLog` (UDP :5555; `MC_LOG_UDP=0` keeps the ring buffer alone and links no Wi-Fi) |
| `chip/osc.h`, `chip/kits.h`, `chip/chip.h` | `mc::chip::Chip`: four chip voices (pulse, 4-bit triangle, saw, wavetable, pitched LFSR noise; ring, sync, xor), a frame clock stepping envelopes, arps and sweeps, a melody and a rhythm engine, filter and crush; pure, integer at audio rate |
| `chip/controls.h`, `chip/presets.h`, `chip/programs.h` | the chip engines' blocks of addresses (pinned NRPN 0x100-0x2FF, their rows in `engines/chip.yaml`), factory patches and kits, and `mc::chip::Programs`: the parameters by address, snapshots and the factory as a device's program banks; shared by every device that carries the chip |
| `rhythm/tap_rhythm.h` | `mc::rhythm::TapRhythm`: tap tempo's next generation: a rhythm recovered from taps on a few channels as its shortest description (MDL: a grid with swing and drift, a loop, each channel's chance of a hit per step), the clock followed tap by tap, the player's stop noticed, the model written as cells text; pure ([docs/tap-rhythm.md](docs/tap-rhythm.md)) |
| `sig/` (`sig.h`) | the signal layer, pure: `Calibration` and `RangeLearner` (unipolar or centred, deadzone), `OnePole` and `OneEuro` smoothing, response curves, `Steps` with hysteresis and `degreeNote` (scale degrees to notes), `Hysteresis`, `Debounce` and `Gestures` (tap, double, hold, long), `TouchSignal` (a pad's baseline, gate, strike velocity and pressure), `sense.h` (a bare pin with anything wired to it, read by touch, charge time or resistance, and the `Learner` that finds which fits; `in/sense_pin.h` reads it, `in/sense_round.h` several pins all three ways in turn), `contact.h` (the three ways joined into one touch), `approach.h` (how near a hand is to a bare pin, its zone learned from the touches), encoder `Quadrature`, `Detents` and `Acceleration`, `Axis` (one continuous input's whole chain) and `Ribbon` |
| `in/touch.h`, `in/analog.h`, `in/encoder.h`, `in/button.h` | input drivers, thin: touch pads (S2/S3 touch channels), oversampled ADC reads in millivolts, an encoder by the pulse counter (by interrupt where there is none, as on the C3), a button with gestures |
| `route/decl.h`, `route/bus.h`, `route/router.h` | inputs and routes, pure: a device's declared inputs (`InputDecl`) publish on a `Bus`; a `RouteTable` (defaults, edited over SysEx, saved for NVS) sends them through a `Router` to controls (set, stepped, modulated with the sum over routes) or to MIDI out (note, CC, relative CC, NRPN, bend, poly and channel pressure) |
| `out/max98357.h` | the MAX98357A I2S amplifier: its gain pin and the limiter's ceiling at each gain; pure |
| `out/light.h` | the light output, pure: a frame in logical order to the LEDs as wired (serpentine, origin, rows or columns), colour order, gamma with the pushes layers send each frame, brightness and a current cap; a test pattern and a progress bar |
| `out/ws2812.h`, `out/audio_pdm.h`, `out/digital.h` | output drivers: WS2812 by RMT (no FastLED), the 1-bit PDM audio out (from ChipCell), a status LED, sync pulses (`Pulse`, `Blink`) and PWM |
| `chroma/field.h` | `mc::chroma::Field`: ChromaField's engine (`chroma_melody` and `chroma_rhythm` over one frame), pure, any WxH at run time up to its capacity; its rhythm pushes the light output's gamma (`gammaPush`) |
| `ota/health.h`, `ota/health_esp.h` | a new firmware proves itself before it is kept: its checks, a settle time and a deadline, else the bootloader rolls back to the previous one ([docs/releases.md](docs/releases.md)) |
| `ota/receiver.h`, `ota/receiver_esp.h`, `ota/sha256.h`, `ota/keys.h` | updates over SysEx on the configuration port: a new app into the spare slot, checked for chip, device, size, SHA-256 and a trusted signature, then booted and confirmed by the host ([docs/control-protocol.md](docs/control-protocol.md)) |
| `hwtest/checks.h`, `hwtest/layout.h`, `hwtest/suite.h` | a device's hardware test on its own screen: checks declared as objects, opened one by one, decided by themselves or by your Pass or Fail, a report on serial; one layout for wide screens (fifth's) and one for 320 × 240 (a list, then a check); pure, tested natively |
| `in/resistive_touch.h` | an XPT2046 resistive panel read by bit-banged SPI, and its four-cross calibration (pure) |
| `out/audio_dac.h` | the classic ESP32's 8-bit DAC as an audio output, streamed by DMA (the CYD's speaker on GPIO26) |

## Develop

```bash
nix-shell                          # at the repo root; first run creates .pio-venv with PlatformIO

pio test -e native                 # library tests

cd examples/input_monitor
pio run -t upload -t monitor       # watch a device's touch pads, joystick and encoder over serial

cd devices/companion
pio run                            # AtomS3R firmware (see devices/companion/README.md for flashing/OTA)
pio test -e native                 # companion UX/widget/event-loop tests

cd ../chromafield
pio run -e esp32-s3                # or -e esp32-c3

cd ../chipcell
pio run -e esp32-s3                # or -e esp32-c3; see devices/chipcell/README.md for wiring
pio test -e native

cd ../soundpal
pio run -e esp32-s3                # see devices/soundpal/README.md for wiring
pio test -e native

cd ../protocell
pio run -t upload -t monitor       # then type help, or test; see devices/protocell/README.md for wiring
pio test -e native
```

You can also run `nix-shell ../../shell.nix` from inside a device directory. The PlatformIO core (toolchains, frameworks) is cached in `~/.platformio`.

## History

The library and the companion firmware grew up together in `atom-launchkey-sam`. Their history was imported here with paths rewritten (`src/` → `devices/companion/src/`, …). Chromafield was never committed there, so it starts here.
