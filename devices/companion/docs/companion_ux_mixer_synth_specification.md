# Specification: AtomS3R + Launchkey Mini 25 MK4 UX, Mixer & Synth Engine

> **Superseded (historical v2.0 design).** The current surface grammar lives in [`brain/ux/surface_map.h`](../../../lib/microcell_core/src/microcell/brain/ux/surface_map.h) and the README ("Launchkey Mini MK4 Controls"). The `>` workspace cycling, Drum Pads workspace and encoder-page layouts described below were replaced in the 3.0 milestone.

**Version:** 2.0 (Milestone 2 Target)  
**Hardware:** M5Stack AtomS3R + M5Stack Unit MIDI (SAM2695) + Novation Launchkey Mini 25 MK4 + Dual TRS Type-A MIDI Outs (`Bus B` / `Bus C`)

---

## 1. Core Architectural Pillars

1. **Physical 1-to-1 Column Alignment:** The Launchkey Mini 25 MK4 has a single `1×8` row of rotary encoders directly above Columns `1–8` of the `2×8` RGB pad grid. Every mixer, track, and step-sequencer view aligns controls vertically so `Encoder N`, `Top Pad N`, and `Bottom Pad N` refer to the same channel, track, or step column.
2. **Orthogonal Workspace & Encoder Layers:**
   * **Encoder Modes** (`Shift + Top Pad 1–4` + `Enc ▲/▼`) determine *what the 8 knobs control* (`Plug-in`, `Mixer`, `Sends`, `Transport`).
   * **Pad Workspace Modes** (cycled via Top-Right `>`) determine *what the 16 pads display and trigger* (`Track/Mix`, `Sequencer`, `Euclidean`, `Drum Pads`).
   * `Shift + Top Pad 5–8` (`Custom 1–4`) remain untouched on USB Port 0 so native Novation Components templates pass straight through to external hardware on `Bus C`.
3. **Hold-Pad Contextual Drill-Down:** Holding any Track Pad, Mixer Channel Pad, or Sequencer Step Pad temporarily binds the `1×8` encoders to that specific item's deep parameters and releases cleanly when the pad is lifted.
4. **Hard Real-Time Separation:**
   * **Core 1 (`esp_timer`):** Runs the 24 PPQN master clock, `8 × 32` polyphonic step sequencer, Euclidean generator, and UART MIDI transmission (`Bus A`, `Bus B`, `Bus C`) with zero heap allocation or display blocking.
   * **Core 0:** Runs USB Host polling, Launchkey OLED/RGB SysEx queue (~28 Hz throttled), AtomS3R PSRAM sprite rendering (~15 Hz), and on-demand Wi-Fi/OTA.

---

## 2. Default 8-Track Suitcase Configuration

| Track | Label | Target Bus | MIDI Ch | Role & Default Voice |
| :--- | :--- | :--- | :--- | :--- |
| **Track 1** | `SAM 1` | **Bus A** (`G2`) | Ch 1 | SAM2695 Melodic 1 (Bass / Keys — `033 Finger Bass`) |
| **Track 2** | `SAM 2` | **Bus A** (`G2`) | Ch 2 | SAM2695 Melodic 2 (Chords / Pad — `005 E.Piano 1`) |
| **Track 3** | `SAM 3` | **Bus A** (`G2`) | Ch 3 | SAM2695 Melodic 3 (Lead / Arp — `081 Saw Lead`) |
| **Track 4** | `DRUMS` | **Bus A** (`G2`) | Ch 10 | SAM2695 GM Drum Kit (`000 Standard Kit` / `025 TR-808`) |
| **Track 5** | `EXT 1` | **Bus C** (`G6`) | Ch 1 | External Synth 1 (Circuit Tracks Synth 1) |
| **Track 6** | `EXT 2` | **Bus C** (`G6`) | Ch 2 | External Synth 2 (Circuit Tracks Synth 2) |
| **Track 7** | `EXT 3` | **Bus C** (`G6`) | Ch 4 | External Synth 3 (Korg NTS-1 mk2) |
| **Track 8** | `EXT 4` | **Bus C** (`G6`) | Ch 5 | External Synth 4 (M-VAVE FM-1 / EP-133) |

*Per-track properties stored in RAM & NVS scenes:* `bus` (`A`, `B`, `C`, `A+C`), `midiChannel` (`1–16`), `muted`, `solo`, `transposeFollow` (`bool`), `length` (`1–32`), `clockDiv`, `swing`, `euclideanConfig`, and `steps[32]`.

---

## 3. Navigation & Control Grammar

| Hardware Control | Gesture | Behavior |
| :--- | :--- | :--- |
| **`Shift + Top Pad 1–4`** | Combo | Switch Encoder Mode (`1: Plug-in`, `2: Mixer`, `3: Sends`, `4: Transport`) and sync Launchkey state |
| **`Shift + Top Pad 5–8`** | Combo | Native Launchkey `Custom 1–4` (passes directly via USB Port 0 to `Bus C` external gear) |
| **Encoder `▲` / `▼`** | Tap | Cycle sub-pages within active Encoder Mode (e.g., `Plug-in` Sound ↔ Tone; `Mixer` L6max ↔ SAM) |
| **Pad `▲` / `▼`** | Tap | Vertical bank step: Step Bank `1–16` ↔ `17–32` (`Sequencer`), or GM Drum Kit (`Drum Pads`) |
| **`Shift + Pad ▲ / ▼`** | Combo | Horizontal track step (`< Track` / `Track >`, wraps `1..8`) |
| **Top-Right `>`** | Tap | Cycle Pad Workspace (`Track/Mix` → `Sequencer` → `Euclidean` → `Drum Pads`) |
| **Top-Right `Shift + >`** | Combo | Jump straight home to `Track/Mix` workspace |
| **Bottom-Right `Func`** | Tap | Context action: Mute active track (`Track/Mix`), Clear/Mute held step (`Sequencer`), Reseed (`Euclidean`) |
| **`Shift + Func`** | Combo | Global **MIDI Panic** (All Notes Off + Sustain Off on Buses A, B, and C) |
| **`Play` (`▶`) / `Record` (`●`)** | Tap | Start/Stop 24 PPQN Clock & Sequencer (`▶`); Toggle live step/real-time recording (`●`) |

---

## 4. Workspace & Encoder Specifications

### 4.1 Workspace 1: `Track / Mix` (Home Base)
* **Top Pads (`1–8`):** Select active Track `1–8`.
  * *LED Color Coding:* Tracks `1–3` (SAM) = Blue (`#002060`); Track `4` (SAM Drums) = Amber (`#603000`); Tracks `5–8` (External) = Cyan (`#004550`); Active Track = Bright Green/White (`#207F40`); Muted Track = Dim Red (`#300000`).
  * *Hold Track Pad `1–8`:* Temporarily binds Encoders `1–8` to **Track Setup** (`1` Target Bus `A/B/C`, `2` MIDI Ch `1–16`, `3` Program, `4` Bank, `5` Transpose Follow `On/Off`, `6` Scale Lock `On/Off`, `7` Track Pan, `8` Track Volume).
* **Bottom Pads (`9–16`):**
  * `Pad 9–12`: Quick-switch Encoder Mode (`Plug-in`, `Mixer`, `Sends`, `Transport`).
  * `Pad 13`: **Next GM Family** (`+8` programs on SAM tracks).
  * `Pad 14`: **Audition** (momentary C4 on melodic tracks, or Kick `36` on Track 4 Drums).
  * `Pad 15`: **Glide / Portamento** toggle (`CC 65`).
  * `Pad 16`: **Keyboard Transpose Arm** toggle (lit purple when active).

### 4.2 Workspace 2: `Mixer` (`Shift + Top Pad 2`)
Designed for hands-on live mixing of both the **Zoom LiveTrak L6max (`Bus B`)** and the **SAM2695 (`Bus A`)** using `Enc ▲/▼` to flip banks:

* **Default (No Pad Held):**
  * **Encoders `1–8`:** Channel Levels `1–8` (`L6max Ch 1–8` in Bank 1; `Tracks 1–8` in Bank 2).
  * **Top Pads (`1–8`):** Channel `1–8` level/selection meters (brightness scales with channel level).
  * **Bottom Pads (`9–16`):** **Channel Mutes `1–8`** directly underneath each fader (`Shift + Bottom Pad 9–16` toggles **Solo**).
* **Hold Top Pad `N` (`1–8`) — Channel Strip Mode:**
  * Pad `N` lights bright white; Launchkey OLED switches to `CH N STRIP`.
  * **Bank 1 (Zoom L6max — `Bus B`):**
    * `Enc 1`: High EQ · `Enc 2`: Mid EQ · `Enc 3`: Low EQ · `Enc 4`: Pan · `Enc 5`: AUX 1 (MS-70CDR) · `Enc 6`: AUX 2 (NTS-1) · `Enc 7`: Input Trim/Comp · `Enc 8`: Channel Level
  * **Bank 2 (SAM2695 / Track Mix):**
    * `Enc 1`: Filter Cutoff · `Enc 2`: Resonance · `Enc 3`: Amp Release · `Enc 4`: Pan · `Enc 5`: Reverb Send · `Enc 6`: Chorus Send · `Enc 7`: Expression · `Enc 8`: Channel Volume

### 4.3 Workspace 3: `Step Sequencer` (`8 × 32` Unlimited-Polyphony Pool)
* **Data Structure (Zero Heap Allocation):**
  * Each track holds `Step steps[32]`, pointing into a static `StepNote notePool[2048]` intrusive singly-linked list (`8 KB` DRAM).
  * Any step can hold an arbitrary number of simultaneous notes (from single bass notes to 8-note chords or full drum clusters), each preserving its own individual MIDI `velocity`.
* **16-Pad Step Grid:**
  * `Top Pads 1–8` = Steps `1–8` (or `17–24`); `Bottom Pads 9–16` = Steps `9–16` (or `25–32`), toggled with `Pad ▲ / ▼`.
  * **Tap Step Pad:** Toggle step active/inactive.
  * **Hold Step Pad + Play Keys:** Records single notes or polyphonic chords directly onto that step with real finger velocities.
  * **Hold Step Pad + Turn Encoder `1–8` (Per-Step P-Locks):**
    * `Enc 1`: Step Pitch Offset (`-24..+24` st)
    * `Enc 2`: Step Velocity (`1–127`)
    * `Enc 3`: Gate Length (`5%–100%` or Tie)
    * `Enc 4`: Step Probability (`0%–100%`)
    * `Enc 5`: Cutoff Lock (`Off`, `0–127`)
    * `Enc 6`: Resonance Lock (`Off`, `0–127`)
    * `Enc 7`: FX Send Lock (`Off`, `0–127`)
    * `Enc 8`: Ratchet / Sub-steps (`1×`, `2×`, `3×`, `4×`)
  * **Hold Step Pad + Tap `Func`:** Clears all P-locks on that step.
* **Encoders (When No Step Pad Is Held):**
  * `1` Track Length (`1–32` steps, enabling independent polymeters per track) · `2` Clock Division (`1/4`, `1/8`, `1/16`, `1/32`, triplets) · `3` Track Swing (`50%–75%`) · `4` Pattern Rotate (`< >`) · `5` Default Gate · `6` Probability Bias · `7` Track Cutoff · `8` Tempo BPM.

### 4.4 Workspace 4: `Euclidean Generator`
* Real-time Bjorklund algorithm writing non-destructively into the active track's step pattern.
* **16 RGB Pads:** Displays the active 16-step window (`Pulses` lit bright track color, `Rests` dim, `Playhead` white). Tapping a pad toggles a manual XOR step override on top of the Euclidean pattern.
* **Encoders `1–8`:**
  * `1` **Steps** (`1–32`) · `2` **Pulses** (`0..Steps`) · `3` **Rotation** (`0..Steps-1`) · `4` **Clock Division** · `5` **Base Note / Drum Piece** · `6` **Accent Velocity** · `7` **Probability %** · `8` **Pattern Mutate / Seed** (`Func` re-rolls seed).

### 4.5 Workspace 5: `Drum Pads` (Track 4 — SAM2695 Ch 10)
* Automatically offered when selecting Track 4 (`SAM Drums`), or via `>`.
* **Pad `▲` / `▼`:** Steps cleanly through the SAM2695's **9 valid GM Drum Kits** (`0 Standard`, `8 Room`, `16 Power`, `24 Electronic`, `25 TR-808`, `32 Jazz`, `40 Brush`, `48 Orchestra`, `56 SFX`) without hitting silent program numbers.
* **16-Pad Velocity Percussion Layout:**
  * *Bottom Row (`Pads 9–16`):* `36` Kick 1 · `38` Snare 1 · `39` Clap · `37` Rimshot · `42` Closed HH · `46` Open HH · `45` Low Tom · `49` Crash
  * *Top Row (`Pads 1–8`):* `48` Hi-Mid Tom · `50` High Tom · `51` Ride · `54` Tambourine · `56` Cowbell · `60` Hi Bongo · `64` Low Conga · `75` Claves

---

## 5. Live Keyboard Transposition Engine

Allows real-time harmonic progression steering from the 25-key bed while patterns run:

* **Activation:** Toggle **Transpose Arm** (`Pad 16` in `Track/Mix`), or hold **`Shift` + Piano Key** anytime for momentary transposition.
* **Interval Calculation:** Relative to **Root Key** (`C3` = `0` / `I`), playing `F3` shifts marked tracks by `+5` (`IV`), `C3` returns to `0` (`I`), `G3` shifts by `+7` (`V`), and `A2` shifts by `-3` (`vi`).
* **Configurable Rules (Saved per Scene & Web UI):**
  1. **Harmonic Mode:**
     * *Scale-Locked (Default):* Quantizes transposed notes to the selected **Key + Scale** (`Chromatic`, `Major`, `Natural Minor`, `Dorian`, `Mixolydian`, `Pentatonic`), automatically adapting 3rds and 7ths when shifting `I → IV → V`.
     * *Chromatic:* Shifts exact semitone intervals.
  2. **Quantize Boundary:**
     * *Bar / Beat Quantized (Default):* Queues the requested interval and applies it cleanly on the next beat or bar boundary so early key presses never cause mid-step pitch glitches.
     * *Immediate:* Applies on the very next sequencer tick.
  3. **Bass-Follow Split:** Optionally routes the played transposition key directly to Track 1 (`SAM Bass`) while transposing accompaniment tracks (`Tracks 2, 3, 5–8`) simultaneously.

---

## 6. Dual-Display Feedback Layout

### Launchkey Mini MK4 OLED
* **Stationary (`0x20`):**
  * Line 1: `T1:SAM [PLG·P1]` (Track, Target Bus, Active Encoder Mode & Sub-Page)
  * Line 2: `033 FingerBs +5IV` (GM Patch / Step summary + active Transposition interval)
* **Momentary Popup (`0x21` on touch/turn):**
  * Line 1: `L6M CH3 · AUX 1` or `STP 05 · PROBABILITY`
  * Line 2: `78  (MS-70CDR)` or `75%  [LOCKED]`

### AtomS3R 128×128 PSRAM Sprite Display
* **Top Bar (`y = 0..15`):** `122 BPM` · Clock (`INT`/`EXT`) · 4 live activity indicators (`U` `A` `B` `C`).
* **Center Canvas (`y = 16..107`, adapts to Workspace):**
  * *Track / Mix:* 8 vertical channel level bars (color-coded by Bus A/B/C with mute crosses) + active patch name & 4 mini parameter gauges (`VOL`, `CUT`, `RES`, `REV`).
  * *Sequencer / Euclidean:* 16-cell step matrix (`2×8`) with moving playhead cursor, amber P-lock corner markers, bank badge (`1–16` / `17–32`), and high-contrast **Transposition Banner** (`C3 -> F3 [+5 IV]`).
  * *Drum Pads:* Active GM Drum Kit name + last triggered percussion instrument + velocity bar.
* **Bottom Strip (`y = 108..127`):** Active Bus/Channel (`BUS A · CH01`) + last parameter readout.