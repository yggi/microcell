# AtomS3R + Launchkey Mini MK4 + SAM2695 Companion Module

Turns an **M5Stack AtomS3R** and **M5Stack Unit MIDI (SAM2695)** into a USB-Host companion module for the **Novation Launchkey Mini MK4**, using the Launchkey's **DAW Mode** for RGB pad feedback and OLED screen control.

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
* **Bus B — Mixer Control (`UART1`):** TRS Type-A MIDI Out (`TX = GPIO 5`, 31250 baud) for **Zoom LiveTrak L6max** (isolated from synth CCs/PCs).
* **Bus C — External Gear (`UART0`):** TRS Type-A MIDI Out (`TX = GPIO 6`, 31250 baud) for external synths/grooveboxes.
* **`GPIO 38` & `GPIO 39`:** Reserved for future I2C (Wii Nunchuck).

### 4. Power Injection Wiring
The AtomS3R cannot source 5V VBUS out of its USB-C port in host mode, so external 5V must be injected onto VBUS/GND:
* **Power Socket (2-pin, fed via USB-A to C from 5V supply):** Connect `VBUS (+5V)` and `GND` to both the AtomS3R USB-C plug and the Launchkey socket.
* **Data Lines (`D+`, `D-`):** Connect `D+` to `D+` and `D-` to `D-` strictly between the AtomS3R plug and the Launchkey socket (keep short and twisted).
* **USB-C CC Note:** If using a 4-pin female USB-C socket with a C-to-C cable to the Launchkey and the Launchkey does not wake up or enumerate, swap the Launchkey-side socket to a **USB-A female socket** (with an A-to-C cable) or use a **6-pin USB-C female socket** with 56 kOhm pull-ups from CC1 and CC2 to +5V.

> **WARNING:** Never connect the AtomS3R to a PC while external 5V power is injected on VBUS. Always unplug the harness and use a normal USB cable when flashing via USB, or use wireless OTA mode.

## Build & Flash (Nix + PlatformIO)

```bash
nix-shell
pio run                     # Build default wired target
pio run -t upload           # Flash over USB (/dev/ttyACM0 in bootloader mode)
pio run -e ota -t upload    # Wireless OTA flash to keycompanion.local (when Wi-Fi mode is active)
```

*(On NixOS, ensure your user is in the `dialout` group and has udev permissions for `/dev/ttyACM*`.)*

## On-Demand Wi-Fi, Web Config, OTA & Wireless Logs
Wi-Fi is **completely OFF by default** during performance to minimize power draw and interrupt jitter.

* **Enable / Toggle Wi-Fi Mode:**
  * Hold the **AtomS3R screen button (`BtnA`) during boot**, OR
  * Long-hold **`BtnA` (>= 2 s)** while running, OR
  * Hold **`>`** (Top-Right) + tap **Top Pad 8** on the Launchkey.
* **Connect:** Joins saved STA Wi-Fi credentials; falls back after 10 s to SoftAP **`AtomCompanion`** (password: `keycompanion`).
* **Web UI:** Open `http://keycompanion.local` (or the IP shown on the AtomS3R screen) for 8-track routing matrix, transposition/scale rules, Zoom L6max CC map, Wi-Fi settings, live log console, and `.bin` HTTP OTA upload.
* **CLI OTA:** `pio run -e ota -t upload` pushes wirelessly over HTTP to `http://keycompanion.local/update` (firewall-friendly on NixOS).
* **UDP Logs:** Broadcast on port `5555` while Wi-Fi is active (`nc -u -l 5555`).

## Launchkey Mini MK4 Controls & Workspaces (Circuit Tracks–Inspired)
Encoders and Workspaces are **strictly orthogonal**: switching Pad Workspace never hijacks your Encoders. Every Encoder Mode has **2 consistent banks (`1/2` and `2/2`)**, and `Enc ▲/▼` and `Pad ▲/▼` LEDs illuminate strictly in valid directions.

### Navigation, Quick-Jump & Global Controls
| Control | Gesture | Function |
| :--- | :--- | :--- |
| **`>` (Top-Right)** | Tap / `Shift + >` | Cycle Pad Workspace (`Track/Mix` → `Sequencer` → `Euclidean` → `Drum Pads`) · `Shift + >` = Home (`Track/Mix`) |
| **Hold `>` + Pads** | Direct Jump Overlay | **Top 1–4:** Jump directly to Workspace · **Top 7:** Clear Active Pattern · **Top 8:** Toggle Wi-Fi · **Bottom 9–16:** Select Track `T1–T8` |
| **Enc `▲ / ▼`** | Tap / `Shift + ▲/▼` | Select **Bank 1/2** (`▲`) or **Bank 2/2** (`▼`) inside active Encoder Mode (tap current bank to peek knob hint) · `Shift + ▲/▼` switches Encoder Mode |
| **Pad `▲ / ▼`** | Tap / `Shift + ▲/▼` | Directional bank/list move: **Steps `1–16` (`▲`) / `17–32` (`▼`)** in Seq/Euc, Track in `Track/Mix`, Kit in `Drum Pads` · `Shift + ▲/▼` = Prev/Next Track globally |
| **`Func` (Bottom-Right)** | Tap / `Shift + Func` | Tap = **Mute/Unmute active track** (consistent across all workspaces) · `Shift + Func` = **Global MIDI Panic** |
| **`Play ▶` / `Record ●`** | Tap | Start/Stop 24 PPQN Clock & Sequencer (`▶`) · Toggle real-time recording (`●`) |
| **AtomS3R `BtnA`** | Click / Hold / 2s | Short click: toggle Encoder Bank `1/2 ↔ 2/2` · Hold >= 600 ms: MIDI Panic · Hold >= 2 s: Toggle Wi-Fi/OTA |

### Orthogonal Encoder Modes (4 Modes × 2 Banks)
| Mode | Bank `1/2` (`Enc ▲`) | Bank `2/2` (`Enc ▼`) |
| :--- | :--- | :--- |
| **Plug-in (`PLG`)** | **Sound & Filter (`PLG1`):** Program, Family/Kit/Bank, Vol, Pan, Rev/M1, Cho/M2, Cutoff, Resonance | **Tone & Mod (`PLG2`):** Attack, Decay, Release, Glide Time, Vib Rate/Depth/Delay, Expression |
| **Mixer (`MIX`)** | **Companion Tracks (`TRK1`, default):** Tracks 1–8 Volume (hold Top Pad 1–8 for Track Strip) | **Zoom L6max (`L6M2`):** Bus B Ch 1–8 Level (hold Top Pad 1–8 for EQ/Pan/Aux Strip) |
| **Sends (`SND`)** | **Master FX (`SND1`):** SAM Reverb Type/Lvl/Time, Chorus Type/Lvl/Depth, SAM Master Vol, Circuit Master Filter | **Track Routing (`CFG2`):** Bus (A/B/C/A+C), MIDI Ch, Program, Bank MSB, Transpose Follow, Scale Lock, Pan, Vol |
| **Transport (`TRN`)** | **Clock & Pattern (`SEQ1`):** Tempo BPM, Global Swing, Track Length, Clock Div, Track Swing, Rotate, Default Gate, Prob Bias | **Euclidean & Scale (`EUC2`):** Steps, Pulses, Rotate, Base Note, Accent Vel, Prob, Seed, Transpose Scale |

### Step Sequencer Power Gestures
| Gesture | Function |
| :--- | :--- |
| **Tap Step Pad** | Toggle step on/off (on Ch 10 Drum track, toggles **only the selected Drum Voice** without erasing other drum hits; auto-expands track length on Bank 2) |
| **Hold `Shift` + Pad (Drum Track)** | Temporarily turns the 16 pads into the **16-Voice Drum Picker** (tap any drum to audition & select its lane; release `Shift` to program steps) |
| **Hold Step A + Tap Step B (`B > A`)** | **Multi-Step Tie:** sustains Step A continuously across `A..B` (tie tail glows teal; tap earlier step to untie) |
| **Hold Step + Enc 3 (Gate)** | Sweeps `5%..95%` → `100% [LEG]` → `2..16 steps [TIE]` |
| **Hold Step + Enc 1–8 / Keys** | Edit Step **P-Locks** (Pitch, Vel, Gate/Tie, Prob, Cutoff, Res, FX, Ratchet) or record single notes / polyphonic chords |
| **Hold Step + Tap `Func`** | Clear Step P-Locks & Tie (tap a second time to clear step completely) |
| **Hold `Func` + Tap Src → Tap Dst** | **Copy & Paste Steps** (notes, ties, velocity & P-locks); press `Pad ▲/▼` while holding `Func` to paste across banks `1–16 ↔ 17–32` |
| **Hold `Func` + Tap `Pad ▼`** | **Duplicate Page `1–16 → 17–32`** and expand Track Length to 32 steps |

## Architecture (`microcell` Core vs. Companion App)
The firmware is structured around a reusable, hard-real-time **`microcell_core`** local PlatformIO library (`lib/microcell_core/`) and explicit declarative wiring in `src/main.cpp`:

* **`lib/microcell_core/src/microcell/` (Reusable Core):**
  * `midi.h` (`mc::MidiMsg`, `mc::MidiOut`), `uart_midi.h` (`mc::UartMidiPort`), `usb_midi_host.h` (`mc::UsbMidiHost`)
  * `clock.h` (`mc::MasterClock`, `mc::MidiClockOut`, `mc::ClockListener`), `scales.h` (`mc::music`, `mc::TransposeEngine`)
  * `log.h` (`mc::RemoteLog`, UDP :5555), `storage.h` (`mc::Storage`), `params.h` (`mc::ParamRegistry` / `/api/params`), `net_shell.h` (Core-0 on-demand `mc::NetShell`)
* **`src/board_atoms3r.h`:** Compile-time board pinout & UART topology (Bus A/B/C, reserved I2C `G38/G39`).
* **`src/devices/` (Reusable Hardware Device Cards):** `sam2695_device.h`, `l6max_device.h`, `launchkey_mk4_card.h`.
* **`src/` (Companion App):** `midi_router.h`, `sequencer.h`, `controller.h`, `companion_web.h`, `atom_display.h`, `main.cpp`.

## First-Boot Troubleshooting
* **Screen says `Waiting USB...`:** Check 5V VBUS voltage (>= 4.75V under load), verify `D+`/`D-` aren't swapped, and confirm Easy Start is disabled.
* **Keys play SAM2695, but pads/OLED don't react:** The Launchkey exposes two USB-MIDI interfaces (Interface 0 = MIDI, Interface 1 = DAW). This means the USB host driver bound only to Interface 0 and needs to target Interface 1 / Virtual Cable 1 for DAW SysEx and handshake messages.
