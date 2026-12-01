# Suitcase Rig: MIDI CC & Encoder Mapping Reference

This reference consolidates the MIDI channel plan, hardware bus assignments, CC tables, and Launchkey Mini 25 MK4 encoder mappings across all devices in the suitcase rig.

---

## 1. Master Suitcase Bus & Channel Architecture

### AtomS3R Physical MIDI Buses
| Bus | Hardware Pin / Port | Target Gear | Notes |
| :--- | :--- | :--- | :--- |
| **USB Host** | USB-C OTG | **Novation Launchkey Mini 25 MK4** | Dual-port USB-MIDI (`Port 0` = Keys/Arp/Custom; `Port 1` = DAW Pads/Encoders/OLED) |
| **Bus A** | Grove `G2` (`UART2`) | **M5Stack Unit MIDI (SAM2695)** | Slide switch set to **Bypass** (isolated from DIN Out) |
| **Bus B** | Bottom `G5` (`UART1`) | **Zoom LiveTrak L6max** (TRS Type-A) | Dedicated mixer control + MIDI Clock (isolated from synth CCs) |
| **Bus C** | Bottom `G6` (`UART0`) | **Circuit Tracks → EP-133 / FM-1 / NTS-1** | External grooveboxes/synths + MIDI Clock |

### Default 8-Track Companion Assignment
| Companion Track | Default Bus | MIDI Ch | Target Voice / Instrument |
| :--- | :--- | :--- | :--- |
| **Track 1** | Bus A (SAM) | Ch 1 | SAM2695 Melodic Voice 1 (e.g., Bass / Keys) |
| **Track 2** | Bus A (SAM) | Ch 2 | SAM2695 Melodic Voice 2 (e.g., Pad / Chords) |
| **Track 3** | Bus A (SAM) | Ch 3 | SAM2695 Melodic Voice 3 (e.g., Lead / Arp) |
| **Track 4** | Bus A (SAM) | Ch 10 | SAM2695 GM Drum Kit (`Drum Pad` & Kit Browser) |
| **Track 5** | Bus C (Ext) | Ch 1 | Circuit Tracks Synth 1 (or M-VAVE FM-1) |
| **Track 6** | Bus C (Ext) | Ch 2 | Circuit Tracks Synth 2 (or Korg NTS-1 mk2) |
| **Track 7** | Bus C (Ext) | Ch 4 | Korg NTS-1 mk2 (or EP-133 Group A) |
| **Track 8** | Bus C (Ext) | Ch 5 | M-VAVE FM-1 / Teenage Engineering EP-133 |

---

## 2. Device MIDI CC & SysEx Reference Tables

### A. M5Stack SAM2695 (Bus A — Internal ROMpler)
* **Voice Polyphony:** 64 voices dry / 38 voices with Reverb + Chorus + 4-band EQ.
* **Valid GM Drum Kits (Ch 10 Program Change):** `0` Standard, `8` Room, `16` Power, `24` Electronic, `25` TR-808, `32` Jazz, `40` Brush, `48` Orchestra, `56` SFX.

| CC / Msg | Parameter | Range / Default | Notes |
| :--- | :--- | :--- | :--- |
| **PC** | Program Change | `0–127` (`0`) | GM Patch (Ch 1–9, 11–16) or Drum Kit (Ch 10) |
| **CC 0** | Bank Select MSB | `0` or `127` (`0`) | `0` = GM Bank, `127` = MT-32 / Alt Variations |
| **CC 1** | Modulation / Vibrato | `0–127` (`0`) | Mapped from Launchkey Mod Strip |
| **CC 5** | Portamento / Glide Time | `0–127` (`20`) | Active when CC 65 is On |
| **CC 7** | Channel Volume | `0–127` (`105`) | Used for Track Level & Mute (`0`) |
| **CC 10** | Pan | `0–127` (`64`) | `0` = Hard Left, `64` = Center, `127` = Hard Right |
| **CC 11** | Expression | `0–127` (`127`) | Secondary dynamic volume trim |
| **CC 64** | Sustain Pedal | `0` / `127` (`0`) | Hold damper |
| **CC 65** | Portamento Switch | `0` / `127` (`0`) | `<=63` Off, `>=64` On |
| **CC 71** | Filter Resonance (TVF) | `0–127` (`64`) | `64` = neutral |
| **CC 72** | Amp Release Time | `0–127` (`64`) | `64` = patch default |
| **CC 73** | Amp Attack Time | `0–127` (`64`) | `64` = patch default |
| **CC 74** | Filter Cutoff (TVF) | `0–127` (`64`) | `64` = neutral |
| **CC 75** | Amp Decay Time | `0–127` (`64`) | `64` = patch default |
| **CC 76** | Vibrato Rate | `0–127` (`64`) | LFO speed |
| **CC 77** | Vibrato Depth | `0–127` (`64`) | LFO pitch depth |
| **CC 78** | Vibrato Delay | `0–127` (`64`) | LFO onset delay |
| **CC 91** | Reverb Send Level | `0–127` (`40`) | Per-channel send to SAM global reverb |
| **CC 93** | Chorus Send Level | `0–127` (`0`) | Per-channel send to SAM global chorus |
| **CC 120 / 123** | All Sound / Notes Off | `0` | Global MIDI Panic |
| **SysEx** | Master Volume | `0–127` (`115`) | `F0 7F 7F 04 01 00 <vol> F7` |
| **SysEx** | Global Reverb Type | `0–7` (`4` Hall 2) | GS `40 01 30 <0..7>` (`Room1..3`, `Hall1..2`, `Plate`, `Delay`, `PanDly`) |
| **SysEx** | Global Reverb Level | `0–127` (`64`) | GS `40 01 33 <val>` |
| **SysEx** | Global Reverb Time | `0–127` (`64`) | GS `40 01 34 <val>` |
| **SysEx** | Global Chorus Type | `0–7` (`2` Cho 3) | GS `40 01 38 <0..7>` (`Cho1..4`, `FBCho`, `Flanger`, `ShortDly`, `FBDly`) |
| **SysEx** | Global Chorus Level | `0–127` (`64`) | GS `40 01 3A <val>` |
| **SysEx** | Global Chorus Depth | `0–127` (`32`) | GS `40 01 3C <val>` |

---

### B. Zoom LiveTrak L6max (Bus B — Mixer Control)
The LiveTrak L6max features **MIDI Learn** across its channel faders, 3-band EQ, pan, AUX sends, mutes, and scene recall, plus standard Mackie/CC control. Because Bus B is physically isolated on `UART1`, assign L6max MIDI control to **MIDI Channel 16** (or per-channel `Ch 1–8` on Bus B) using this clean non-overlapping CC template:

| Strip / Target | Level CC | Mute CC | Pan CC | High EQ CC | Mid EQ CC | Low EQ CC | AUX 1 (MS-70CDR) | AUX 2 (NTS-1) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **L6max Ch 1** (Circuit Tracks L/R) | `CC 10` | `CC 20` | `CC 30` | `CC 40` | `CC 50` | `CC 60` | `CC 70` | `CC 80` |
| **L6max Ch 2** (EP-133 L/R) | `CC 11` | `CC 21` | `CC 31` | `CC 41` | `CC 51` | `CC 61` | `CC 71` | `CC 81` |
| **L6max Ch 3** (SAM2695 L/R) | `CC 12` | `CC 22` | `CC 32` | `CC 42` | `CC 52` | `CC 62` | `CC 72` | `CC 82` |
| **L6max Ch 4** (M-VAVE FM-1) | `CC 13` | `CC 23` | `CC 33` | `CC 43` | `CC 53` | `CC 63` | `CC 73` | `CC 83` |
| **L6max Ch 5** (NTS-1 mk2 / Return) | `CC 14` | `CC 24` | `CC 34` | `CC 44` | `CC 54` | `CC 64` | `CC 74` | `CC 84` |
| **L6max Ch 6** (MS-70CDR Return) | `CC 15` | `CC 25` | `CC 35` | `CC 45` | `CC 55` | `CC 65` | `CC 75` | `CC 85` |
| **L6max Ch 7** (Tablet / Spare 1) | `CC 16` | `CC 26` | `CC 36` | `CC 46` | `CC 56` | `CC 66` | `CC 76` | `CC 86` |
| **L6max Ch 8** (Spare 2) | `CC 17` | `CC 27` | `CC 37` | `CC 47` | `CC 57` | `CC 67` | `CC 77` | `CC 87` |
| **Master / Compressor** | `CC 7` (Master) | — | — | `CC 90` (Comp) | `CC 91` (FX Return) | — | — | — |

*(All L6max CC mappings in the AtomS3R firmware are stored in an editable table and exposed in the Web Config UI so they can be matched to any L6max MIDI Learn profile.)*

---

### C. Novation Circuit Tracks + Circuit Hacks Firmware (Bus C)
* **Default MIDI Channels:** `Ch 1` Synth 1, `Ch 2` Synth 2, `Ch 3` MIDI 1, `Ch 4` MIDI 2, `Ch 10` Drums 1–4, `Ch 16` Master / Session.

| CC | Parameter | Channel | Notes |
| :--- | :--- | :--- | :--- |
| **CC 80–87** | Macro Knobs 1–8 | Ch 1 / Ch 2 | Controls Synth 1 / Synth 2 macro parameters |
| **CC 74 / 71** | Filter Cutoff / Resonance | Ch 1 / Ch 2 | Direct filter sweep |
| **CC 12 / 13** | Drum 1 Level / Pitch | Ch 10 | Sample 1 mix & tune |
| **CC 23 / 24** | Drum 2 Level / Pitch | Ch 10 | Sample 2 mix & tune |
| **CC 45 / 46** | Drum 3 Level / Pitch | Ch 10 | Sample 3 mix & tune |
| **CC 56 / 57** | Drum 4 Level / Pitch | Ch 10 | Sample 4 mix & tune |
| **CC 74** | Master Filter Frequency | Ch 16 | `64` = center (LPF < 64, HPF > 64) |
| **CC 71** | Master Filter Resonance | Ch 16 | Master filter Q |
| **CC 88–95** | **Circuit Hacks** Master FX / Glitch | Ch 16 | Exposes Gater, Auto-Filter, Digitise, Phaser, Vinyl & Glitch buffer controls |
| **PC `0–63`** | Project / Pack Select | Ch 16 | Switches active Circuit Tracks project |

---

### D. Korg NTS-1 mk2 (Bus C)
* **Default MIDI Channel:** `Ch 4` (configurable via global edit mode).

| CC | Parameter | CC | Parameter |
| :--- | :--- | :--- | :--- |
| **CC 53** | Oscillator Type | **CC 28** | Mod FX Type |
| **CC 54** | Oscillator Shape (A) | **CC 29** | Mod FX Time (A) |
| **CC 55** | Oscillator Alt (B) | **CC 30** | Mod FX Depth (B) |
| **CC 42** | Filter Type | **CC 31** | Delay Type |
| **CC 43** | Filter Cutoff | **CC 32** | Delay Time (A) |
| **CC 44** | Filter Resonance | **CC 33** | Delay Depth (B) |
| **CC 45** | Filter Sweep Depth | **CC 34** | Delay Mix |
| **CC 46** | Filter Sweep Rate | **CC 35** | Reverb Type |
| **CC 14** | EG Type | **CC 36** | Reverb Time (A) |
| **CC 16** | EG Attack | **CC 19** | Reverb Depth (B) |
| **CC 17** | EG Release | **CC 37** | Reverb Mix |
| **CC 24** | LFO Rate (Tremolo) | **CC 26** | LFO Depth (Tremolo) |

---

### E. Teenage Engineering EP-133 K.O. II (Bus C)
* **Default MIDI Channels:** `Ch 1–4` (Groups A, B, C, D) or single-channel pad mapping (`Ch 5`).

| CC | Parameter | CC | Parameter |
| :--- | :--- | :--- | :--- |
| **CC 7** | Group Level | **CC 74** | Group Filter Cutoff |
| **CC 10** | Group Pan | **CC 71** | Group Filter Resonance |
| **CC 12** | Pitch / Tune | **CC 91** | Master FX Send |
| **CC 13** | Attack | **CC 93** | Punch-In FX Trigger |
| **CC 14** | Release | **CC 64** | Hold / Sustain |

---

### F. M-VAVE FM-1 (Bus C)
* **Default MIDI Channel:** `Ch 5` (accepts 3.5mm TRS Type-A MIDI In, USB MIDI, and BLE MIDI simultaneously).

| CC / Msg | Parameter | CC / Msg | Parameter |
| :--- | :--- | :--- | :--- |
| **PC `0–127`** | Patch / Bank Preset Select | **CC 73** | Envelope Attack |
| **CC 1** | Modulation Wheel (LFO Pitch/Amp) | **CC 72** | Envelope Release |
| **CC 7** | Master / Voice Volume | **CC 74** | Brightness / Op Output Level |
| **CC 10** | Pan | **CC 91** | Built-in FX Send |
| **CC 64** | Sustain Pedal | **CC 123** | All Notes Off |

---

### G. Novation Launchkey Mini 25 MK4 (USB Host — Dual Port)
* **SysEx Header:** `F0 00 20 29 02 13` (`13h` = Mini MK4 SKU).
* **DAW Mode Handshake (Port 1):** `9F 0C 7F` (Enter) / `9F 0C 00` (Exit).
* **Relative Encoders Enable (Port 1):** `BF 45 7F` (`64 + delta` CW, `64 - delta` CCW).
* **Encoder Mode Switch (Port 1):** `BF 1E <0..7>` (`0` Plug-in, `1` Mixer, `2` Sends, `3` Transport, `4–7` Custom 1–4).
* **Encoders `1–8`:** `CC 21..28` (`Ch 16` on Port 1 in DAW modes; user-defined on Port 0 in Custom 1–4).
* **Encoder `▲` / `▼` Buttons:** `CC 106` (Up) / `CC 107` (Down) on `Ch 16`, Port 1.
* **Pad `▲` / `▼` Buttons:** `CC 104` (Up) / `CC 105` (Down) on `Ch 16`, Port 1.
* **`>` Button / `Func` Button:** `CC 108` (`>`) / `CC 109` (`Func`) on `Ch 16`, Port 1.
* **Top Pads `1–8` / Bottom Pads `9–16`:** Notes `96..103` / `112..119` (`Ch 1`, Port 1).
* **OLED Display Targets:** `0x20` (Stationary context) and `0x21` (Temporary popup).

---

## 3. Recommended Encoder Mappings (`1×8` Row)

Because the 8 encoders sit directly above Columns `1–8` of the pad grid, every mapping follows a **left-to-right signal/channel flow** and supports **Hold-Pad Deep Editing**:

### 1. `Shift + Top Pad 1` (`Plug-in` — Track Sound & Tone)
* **Page 1 (`Sound` — Default for SAM Tracks 1–3):**
  1. `Enc 1`: **Program** (`0–127` with GM name)
  2. `Enc 2`: **GM Family** (`0–15`, jumps by `+8`)
  3. `Enc 3`: **Track Volume** (`CC 7`)
  4. `Enc 4`: **Pan** (`CC 10`)
  5. `Enc 5`: **Reverb Send** (`CC 91`)
  6. `Enc 6`: **Chorus Send** (`CC 93`)
  7. `Enc 7`: **Filter Cutoff** (`CC 74`)
  8. `Enc 8`: **Filter Resonance** (`CC 71`)
* **Page 2 (`Tone / Envelope` — via `Enc ▲/▼`):**
  1. `Enc 1`: **Attack** (`CC 73`)
  2. `Enc 2`: **Decay** (`CC 75`)
  3. `Enc 3`: **Release** (`CC 72`)
  4. `Enc 4`: **Glide Time** (`CC 5`)
  5. `Enc 5`: **Vibrato Rate** (`CC 76`)
  6. `Enc 6`: **Vibrato Depth** (`CC 77`)
  7. `Enc 7`: **Vibrato Delay** (`CC 78`)
  8. `Enc 8`: **Expression** (`CC 11`)
* **Page 1 on External Tracks (`Tracks 5–8`, Bus C):**
  * Automatically maps `Enc 1–8` to **Program**, **Bank**, **Volume (`CC 7`)**, **Pan (`CC 10`)**, **Macro 1 (`CC 80`)**, **Macro 2 (`CC 81`)**, **Cutoff (`CC 74`)**, **Resonance (`CC 71`)** (or device-specific NTS-1/Circuit macros).

### 2. `Shift + Top Pad 2` (`Mixer` — Console & Channel Strip)
* **Unheld Encoders (`Enc ▲/▼` toggles Bank 1: `L6max Bus B` ↔ Bank 2: `SAM Bus A`):**
  * `Enc 1..8`: **Channel Levels `1–8`** aligned 1-to-1 above Columns `1–8`.
* **Holding Top Pad `N` (`1–8`) — Channel `N` Strip:**
  * *Bank 1 (L6max):* `1` High EQ · `2` Mid EQ · `3` Low EQ · `4` Pan · `5` AUX 1 (MS-70CDR) · `6` AUX 2 (NTS-1) · `7` Trim/Comp · `8` Channel Level
  * *Bank 2 (SAM2695):* `1` Filter Cutoff · `2` Resonance · `3` Release · `4` Pan · `5` Reverb Send · `6` Chorus Send · `7` Expression · `8` Channel Volume

### 3. `Shift + Top Pad 3` (`Sends` — Global DSP & Step P-Locks)
* **In Track / Mix View:**
  * `1` SAM Reverb Type · `2` SAM Reverb Level · `3` SAM Reverb Time · `4` SAM Chorus Type · `5` SAM Chorus Level · `6` SAM Chorus Depth · `7` SAM Master Vol · `8` Circuit Master Filter (`Ch 16 CC 74`)
* **In Step Sequencer View (when holding Step Pad `1–16`):**
  * `1` Step Note/Transpose · `2` Step Velocity · `3` Gate Length (`10–100%`) · `4` Probability (`0–100%`) · `5` Cutoff Lock · `6` Resonance Lock · `7` FX Send Lock · `8` Ratchet (`1–4×`)

### 4. `Shift + Top Pad 4` (`Transport` — Clock, Euclidean & Transpose)
* `1` **Tempo BPM** (`40–240`) · `2` **Global Swing** (`50–75%`) · `3` **Track Length** (`1–32` steps) · `4` **Clock Division** (`1/4`..`1/32T`) · `5` **Euclidean Steps** (`1–32`) · `6` **Euclidean Pulses** (`0..Steps`) · `7` **Euclidean Rotation** · `8` **Transpose Root / Scale**