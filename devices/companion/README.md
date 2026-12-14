# AtomS3R + Launchkey Mini MK4 + SAM2695 Companion Module

Turns an **M5Stack AtomS3R** and **M5Stack Unit MIDI (SAM2695)** into a USB-Host companion module for the **Novation Launchkey Mini MK4**, using the Launchkey's **DAW Mode** for RGB pad feedback and OLED screen control.

## Status — Milestone 3.0 (hardware-verified rig)
Verified on the full suitcase rig: Launchkey Mini MK4 over USB host (DAW pads, encoders, OLED), SAM2695 on Bus A, **Zoom LiveTrak L6max** on Bus B (factory CC map, Ch 1), **Circuit Tracks / EP-133** and other synths on Bus C, wireless OTA.

* **Surface:** one table-driven grammar for 5 modes × banks (`src/ux/surface_map.h`); tap = latch / hold = momentary; guarded routing.
* **Sequencing:** 8-track step sequencer (p-locks, ties, ratchets, copy) + independent **polymetric Euclid lanes** (16 drum / 8 melodic, per-lane rate, mutate, ratchet/tie gates, arps) + **Cells** loop player with bar cue/loop.
* **Performance:** mixer with tap/hold mute & solo, FX throws, beat-repeat and kill, track copy.
* **Saved across reboots:** track routes/programs, transpose & scale rules, L6max CC map, Wi-Fi state + credentials, Cells piece (LittleFS). **RAM only (lost on power-off):** step patterns, Euclid lanes, mixer levels.

## Hardware Setup

### 1. Required Components
* **M5Stack AtomS3R** (ESP32-S3, 8MB Flash / 8MB PSRAM)
* **M5Stack Unit MIDI (SAM2695)** connected via the Grove (HY2.0-4P) port
* **Novation Launchkey Mini MK4**
* **5V USB Power Injection Harness** (see Power Wiring below)

### 2. Launchkey Preparation
Disable **Easy Start** so the Launchkey does not mount as a USB Mass Storage device on boot:
1. Hold **Octave Up + Octave Down** while powering on the Launchkey.
2. Turn **Easy Start OFF** and exit bootloader mode.

### 3. Multi-Bus UART MIDI Wiring
* **Bus A — SAM2695 (`UART2`):** Grove port (`RX = GPIO 1`, `TX = GPIO 2`, 31250 baud). Set Unit MIDI switch to **Bypass** so SAM2695 traffic does not leak to DIN Out.
* **Bus B — Mixer Control (`UART1`):** TRS Type-A MIDI Out (`TX = GPIO 5`, 31250 baud) for **Zoom LiveTrak L6max** (isolated from synth CCs/PCs). Uses the L6max factory CC map on **Ch 1** (levels CC 81–88, mutes 93–95/102–106, …; see [`docs/suitcase_midi_cc_encoder_reference.md`](docs/suitcase_midi_cc_encoder_reference.md)). On the L6max set **Menu > Mixer > Mixer Control via MIDI = On**, otherwise its TRS MIDI IN ignores mixer CCs.
* **Bus C — External Gear (`UART0`):** TRS Type-A MIDI Out (`TX = GPIO 6`, 31250 baud) for external synths/grooveboxes.
* **`GPIO 38` & `GPIO 39`:** Reserved for future I2C (Wii Nunchuck).

#### TRS Type-A Jack Wiring (Bus B & Bus C)
Each output is a 3.3 V MIDI current loop driven straight from the UART TX pin: two resistors and a 3.5 mm **stereo** TRS jack, no opto/buffer needed (MIDI Association 3.3 V values):

```
Atom 3V3 ───[ 33 Ω ]───► Ring    (DIN pin 4, current source)
Atom G5/G6 ─[ 10 Ω ]───► Tip     (DIN pin 5, data / sink)
Atom GND ──────────────► Sleeve  (DIN pin 2, shield/ground)
```

| Jack | Tip (via 10 Ω) | Ring (via 33 Ω) | Sleeve |
|---|---|---|---|
| **Bus B — L6max** | `G5` | `3V3` | `GND` |
| **Bus C — Ext** | `G6` | `3V3` | `GND` |

* Do **not** use the 5 V 220 Ω values — at 3.3 V they starve the receiver's opto. ¼ W resistors are fine; a series ferrite bead per line is optional.
* **Type B** gear (older Arturia/Novation) swaps Tip/Ring — use a B adapter. Always use stereo TRS cables (a mono TS plug shorts Ring to Sleeve).
* For a **DIN-5** variant use the same resistors on pins 4 (33 Ω → 3V3), 5 (10 Ω → TX) and 2 (GND).
* Bus C shares `Serial` (UART0): never print debug output to `Serial`, it would go out as MIDI. ROM boot logs use GPIO43, not G6.

### 4. Power Injection Wiring
The AtomS3R cannot source 5V VBUS out of its USB-C port in host mode, so external 5V must be injected onto VBUS/GND:
* **Power Socket (2-pin, fed via USB-A to C from 5V supply):** Connect `VBUS (+5V)` and `GND` to both the AtomS3R USB-C plug and the Launchkey socket.
* **Data Lines (`D+`, `D-`):** Connect `D+` to `D+` and `D-` to `D-` strictly between the AtomS3R plug and the Launchkey socket (keep short and twisted).
* **USB-C CC Note:** If using a 4-pin female USB-C socket with a C-to-C cable to the Launchkey and the Launchkey does not wake up or enumerate, swap the Launchkey-side socket to a **USB-A female socket** (with an A-to-C cable) or use a **6-pin USB-C female socket** with 56 kOhm pull-ups from CC1 and CC2 to +5V.

> **WARNING:** Never connect the AtomS3R to a PC while external 5V power is injected on VBUS. Always unplug the harness and use a normal USB cable when flashing via USB, or use wireless OTA mode.

## Build & Flash (Nix + PlatformIO)

```bash
nix-shell ../../shell.nix     # shared microcell dev env (or `nix-shell` at the repo root, then cd devices/companion)
pio run                     # Build default wired target
pio run -t upload           # Flash over USB (/dev/ttyACM0 in bootloader mode)
pio run -e ota -t upload    # Wireless OTA flash to keycompanion.local (when Wi-Fi mode is active)
```

*(On NixOS, ensure your user is in the `dialout` group and has udev permissions for `/dev/ttyACM*`.)*

## On-Demand Wi-Fi, Web Config, OTA & Wireless Logs
Wi-Fi is a **manual toggle that is remembered across reboots** (including the reboot after an OTA flash). It starts OFF on a fresh device to minimize power draw and interrupt jitter, and is only ever switched off by you.

* **Enable / Toggle Wi-Fi Mode:**
  * Hold the **AtomS3R screen button (`BtnA`) during boot**, OR
  * Long-hold **`BtnA` (>= 2 s)** while running, OR
  * `Shift + Pad 9` (Global mode) → tap **Pad 1** on the Launchkey.
* **Connect:** Joins saved STA Wi-Fi credentials; falls back after 10 s to SoftAP **`AtomCompanion`** (password: `keycompanion`).
* **Web UI:** Open `http://keycompanion.local` (or the IP shown on the AtomS3R screen) for 8-track routing matrix, transposition/scale rules, Zoom L6max CC map, Wi-Fi settings, live log console, and `.bin` HTTP OTA upload.
* **CLI OTA:** `pio run -e ota -t upload` pushes wirelessly over HTTP to `http://keycompanion.local/update` (firewall-friendly on NixOS).
* **Controls:** `http://keycompanion.local/api/manifest` and `/api/values` serve the controls declared in `src/controls.h` (microcell control protocol, [docs/control-protocol.md](../../docs/control-protocol.md)); `src/companion_host.h` sets them as the encoders do.
* **UDP Logs:** Broadcast on port `5555` while Wi-Fi is active (`nc -u -l 5555`).

## Configuration Port (MIDI)
The Unit MIDI's **DIN in** is companion's configuration port: in the unit's Bypass mode it reaches the AtomS3R on Bus A's RX (GPIO1). NRPN, SysEx (hello, manifest, get, set) and the Universal Device Inquiry are understood on every channel there; nothing there is played. Replies leave on **Bus C** (the external TRS out), because the unit's DIN out only echoes its in. Device id `companion`, identity model 5. Not yet run on hardware.

## Launchkey Mini MK4 Controls (Modes × Banks)
The whole surface follows one grammar, declared as a table in [`src/ux/surface_map.h`](src/ux/surface_map.h) — that table *is* the mapping: every bank row lists its 8 encoders, its pad layout, what `Pad ▲/▼` pages, its `>` context layer and whether its encoders are guarded.

### Navigation Grammar
| Control | Function |
| :--- | :--- |
| **`Shift + Pad 1–4`** | **Mode:** `1` Tracks · `2` Mixer · `3` FX · `4` Sequence (the mode owns encoders *and* pads) |
| **`Shift + Pad 9`** | **Global** mode (press again to return). Coming back from the Launchkey's own Drum/Chord/Custom pad modes just restores the DAW pads |
| **`Shift + Enc ▲/▼`** | Prev / next mode (software fallback, includes Global) |
| **`Enc ▲ / ▼`** | **Bank** within the mode — switches the 8 encoders and, where the bank has its own layout, the pads |
| **`Pad ▲ / ▼`** | **Page the pads** of the current bank: presets (Tracks), steps `1–16 / 17–32` (Steps, Euclid), bars (Cells), drum lanes core/aux (inside `>` context) |
| **Hold `>`** | **Context layer** of the bank (top row = tracks/tools, bottom row = picker/tools). Release returns; no tap action |
| **Tap `>`** (Euclid) | **Switch view**: lane steps ↔ all lanes (`>` lit while all lanes are shown) |
| **`Func` + pad** | **Alternate** pad action (solo, copy/paste, clear) · tap `Func` alone = mute active track · `Shift + Func` = MIDI panic |
| **`Shift + Pad ▲/▼`** | Prev / next active track from anywhere |
| **Hold pad + encoder** | Encoders edit the held target (step p-locks, mixer strip, guarded track config) |
| **AtomS3R `BtnA`** | Click: next bank · Hold ≥ 600 ms: MIDI panic · Hold ≥ 2 s: Wi-Fi/OTA |

**Pad gesture rule:** *tap = latch/toggle, hold = momentary* (mutes, solos, performance FX, Cells mute). **Guarded banks** (routing) only change values while the target track pad is held; turning without holding shows the value.

### Modes, Banks & Pads
| Mode / Bank | Encoders 1–8 | Pads |
| :--- | :--- | :--- |
| **Tracks · Sound** | Program, Family/Kit/Bank, Vol, Pan, Rev/Mac1, Cho/Mac2, Cutoff, Res | Top: select track (instrument-group color, flashes on note activity), hold `Func` + tap src → tap dst = copy track (pattern + length/div/swing/gate/prob/Euclid; target keeps sound & routing) · Pad 9: hold = sustain · Pad 16: hold = keys transpose · `Pad ▲/▼` = prev/next preset / drum kit |
| **Tracks · Tone** | Attack, Decay, Release, Glide (0 = off), Vib Rate/Depth/Delay, Expression | same as Sound |
| **Mixer · Tracks** | Track 1–8 volume | Top: brightness = level, hold = channel strip on encoders · Bottom: tap/hold mute, `Func` + pad = tap/hold solo; brightness = channel activity · `>`: unmute all / unsolo all |
| **Mixer · L6max** | Bus B Ch 1–8 level | same, for the Zoom L6max strips |
| **FX · Master + Perform** | SAM Rev Type/Lvl/Time, Cho Type/Lvl/Depth, Master Vol, Circuit Filter | Top: FX target tracks (toggle) · Bottom, tap/hold: Reverb throw, Chorus throw, Dark filter, Vibrato, Roll 4 / 2 / 1 steps, Kill |
| **FX · Track Config** *(guarded)* | Bus, Channel, Program, Bank, Transpose Follow, Scale Lock, Default Note | Top: **hold a track** to edit its config; without holding the encoders only display |
| **Sequence · Steps** | BPM, Global Swing, Length, Clock Div, Track Swing, Rotate, Default Gate, Prob Bias | 16 steps (see below) · `>`: top = select track (`Func` + track = clear pattern), bottom = drum lanes (`Func` + lane = clear lane) or Dup/Rot tools |
| **Sequence · Euclid** | Lane steps view: Lane, Steps, Pulses, Rotation, Gate, Prob, Mutate, Vel (drums) / Arp (melodic) · All-lanes view: Lane, Global Prob, Accent, new-lane Steps/Vel/Gate/Prob/Rate · `Func` + Steps encoder = lane Rate | Drum lanes are shaded by kind (kick red, snare/clap/rim yellow, toms rose, hats cyan, cymbals lavender, percussion lime); empty lanes and steps stay dim instead of off · Lane steps: tap = flip a step (pip on the Atom), `Pad ▲/▼` = 17–32 · All lanes: tap = open lane, hold lane + encoders/keys = edit it, `Func` + lane = mute, hold lane + `Func` = clear; melodic bottom row = lane mutes |
| **Sequence · Cells** | Bar (scrub, phase-aligned), Loop window (Off/1/2/4/8 bars) | Pad 1: tap/hold mute · Pad 2: transpose follow · Bottom: bars — press = jump & loop while held, release = play on · `>`: reset cue |
| **Global** | Scale, Transpose Root, Transpose Quantize | Pad 1: Wi-Fi · Pad 2: Panic · Pad 3: Bass split |

**Euclidean lanes run next to the step pattern, never inside it**: they start and stop with the sequencer and play on the same track, but editing them never touches the programmed steps. Drum tracks have **16 lanes** (one per drum voice, pad order = drum pads), melodic tracks **8 lanes**. Every lane has its own length, pulses, rotation, velocity, gate, probability and manual flips, so lanes of different length run polymetrically. A melodic lane holds up to 4 notes: play them on the keybed in the lane steps view (or while holding the lane pad in the all-lanes view); keys pressed together form one chord, a fresh press replaces the notes. `Arp` plays them as a chord or one note per hit (Up / Down / Up-Down / Random). Melodic lane velocity is taken from how hard the notes were played. **Gate** above 100 %: drum lanes ratchet (`2x` / `3x` / `4x` hits per step), melodic notes tie over several steps (up to 8). **Rate**: every lane has its own step length (`1/2`, `1/4`, `1/4T`, `1/8`, `1/8T`, `1/16`, `1/16T`, `1/32`; new lanes default to `1/8`, so 16 steps = 2 bars): hold `Func` + turn the Steps encoder; the new-lane default is encoder 8 in the all-lanes view. **Mutate** (0 = constant) is continuous (0..100 in steps of 1) and lets the lane drift once per cycle, bounded around its settings: low values move the rotation, from 26 also the probability, from 51 the pulses, from 76 the lane length; turning it back to 0 snaps the lane back to exactly what was set. Effective probability = lane prob × global prob; the first hit of each cycle gets the accent. Untouched lanes are silent and take the new-lane defaults on their first edit. Euclid lanes live in RAM like the step pattern (not saved yet).

Finger drumming uses the Launchkey's **native Drum pad mode** (`Shift + Pad 10`): its Ch 10 notes are routed to the drum track (and select the lane / record like keys).

### Step Sequencer Gestures (Sequence · Steps)
| Gesture | Function |
| :--- | :--- |
| **Tap step** | Toggle step (drum track: toggles only the selected lane) |
| **Hold step + encoders / keys** | P-locks (Pitch, Vel, Gate/Tie, Prob, Cutoff, Res, FX, Ratchet) or (poly) note recording |
| **Hold step A + tap step B** | Multi-step tie A..B (tap an earlier step to untie) |
| **Hold step + `Func`** | Clear p-locks (again: clear step) |
| **Hold `Func` + tap src → tap dst** | Copy / paste steps; `Pad ▲/▼` while holding switches page |
| **Hold `Func` + `Pad ▼`** | Duplicate page `1–16 → 17–32` |
| **Hold `>` + bottom pad** (drum track) | Pick drum lane (also: play its GM key on the keybed) |

## Architecture (`microcell` Core vs. Companion App)
The firmware is structured around a reusable, hard-real-time **`microcell_core`** PlatformIO library at the microcell repo root ([`../../lib/microcell_core/`](../../lib/microcell_core/)) and explicit declarative wiring in `src/main.cpp`:

* **`../../lib/microcell_core/src/microcell/` (Reusable Core, shared with other microcell devices):**
  * `midi.h` (`mc::MidiMsg`, `mc::MidiOut`), `uart_midi.h` (`mc::UartMidiPort`), `usb_midi_host.h` (`mc::UsbMidiHost`)
  * `clock.h` (`mc::MasterClock`, `mc::MidiClockOut`, `mc::ClockListener`), `scales.h` (`mc::music`, `mc::TransposeEngine`)
  * `log.h` (`mc::RemoteLog`, UDP :5555), `storage.h` (`mc::Storage`), `params.h` (`mc::ParamRegistry` / `/api/params`), `net_shell.h` (Core-0 on-demand `mc::NetShell`)
* **`src/board_atoms3r.h`:** Compile-time board pinout & UART topology (Bus A/B/C, reserved I2C `G38/G39`).
* **Outputs (`src/routes.h`):** companion's three UART ports, the gear on them (`mc::gear::Sam2695`, `LiveTrakL6max`, `CircuitTracks`, from the library's `gear/`) and its four routes (SAM, L6M, EXT, A+C), played through `mc::voice::Voices`.
* **Surface:** the Launchkey Mini MK4 is the library's `mc::surface::LaunchkeyMk4`. `src/ux/surface_map.h` declares the grammar (modes, banks, pad layouts, context layers, guards), walked by the library's `mc::surface::Nav`; `src/ux/colors.h` the pad colours. Each bank's pads and encoders are a page (`mc::surface::Page`) in `src/pages/` (track play, mixer, FX, track config, steps, Euclid, Cells, global); `src/surface_core.h` holds what the pages share (the gear, where the surface stands, feedback); `src/surface.h` routes the Launchkey's events (buttons, navigation, modifiers, held targets, the keybed through `mc::keys::LiveKeys`) to the current page and drives the pads and OLED.
* **Controls (`src/controls.h`, `src/companion_host.h`):** the controls the configuration port and `/api/manifest` serve. Euclidean lanes, the Cells loop parser and the screen widgets moved to the library (`seq/euclid.h`, `cells/loop_json.h`, `ui/widgets.h`), the first steps of splitting companion into components (`tools/companion_golden/` checks it still sends the same bytes).
* **`src/` (Companion App):** `tracks.h` (its eight tracks on the library's `mc::seq::Sequencer`, and the SAM2695's parts set at boot), `companion_web.h`, `atom_display.h`, `main.cpp`; the Cells loop is the library's `mc::cells::Bridge`.

## Troubleshooting
* **Screen says `Waiting USB...`:** Check 5V VBUS voltage (>= 4.75V under load), verify `D+`/`D-` aren't swapped, and confirm Easy Start is disabled.
* **Keys play SAM2695, but pads/OLED don't react:** The Launchkey exposes two USB-MIDI interfaces (Interface 0 = MIDI, Interface 1 = DAW). This means the USB host driver bound only to Interface 0 and needs to target Interface 1 / Virtual Cable 1 for DAW SysEx and handshake messages.
* **TRS MIDI out clicks on an audio input but no device sees MIDI:** Tip and Ring are reversed for that device (or the jack's lugs are not where they seem). Swap the Tip and Ring wires — the opto in the receiver only conducts one way, so the reversed loop is silent but harmless. This rig needed the swap on its jacks.
* **L6max ignores Bus B:** set **Menu > Mixer > Mixer Control via MIDI = On** on the L6max and check its MIDI channel (L6 Editor > MIDI Channel) matches the Web UI (default Ch 1). Bus B sends the L6max factory CC map; "Reset to L6max Defaults" in the Web UI restores it.
* **Mode switching flickers back and forth / encoders jump:** fixed in 3.0 (encoder-mode echo suppression, relative encoders re-requested after mode changes). If it reappears, check the UDP log for `Abs encoder CC seen`.
