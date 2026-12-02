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
  * Hold **`Func`** (Bottom-Right) + tap **Top Pad 1** on the Launchkey.
* **Connect:** Joins saved STA Wi-Fi credentials; falls back after 10 s to SoftAP **`AtomCompanion`** (password: `keycompanion`).
* **Web UI:** Open `http://keycompanion.local` (or the IP shown on the AtomS3R screen) for 8-track routing matrix, transposition/scale rules, Zoom L6max CC map, Wi-Fi settings, live log console, and `.bin` HTTP OTA upload.
* **CLI OTA:** `pio run -e ota -t upload` pushes wirelessly over HTTP to `http://keycompanion.local/update` (firewall-friendly on NixOS).
* **UDP Logs:** Broadcast on port `5555` while Wi-Fi is active (`nc -u -l 5555`).

## Milestone 2 Navigation & Workspaces
See [companion_ux_mixer_synth_specification.md](companion_ux_mixer_synth_specification.md) and [suitcase_midi_cc_encoder_reference.md](suitcase_midi_cc_encoder_reference.md) for full details.

| Control | Gesture | Function |
| :--- | :--- | :--- |
| **`>` (Top-Right)** | Tap / `Shift + >` | Cycle Pad Workspace (`Track/Mix` → `Sequencer` → `Euclidean` → `Drum Pads`) / Jump Home |
| **`Shift + Top Pad 1–4`** | Combo | Switch Encoder Mode (`1: Plug-in`, `2: Mixer`, `3: Sends`, `4: Transport`); `5–8` pass Custom 1–4 to Bus C |
| **Enc `▲ / ▼`** | Tap | Cycle sub-pages (`Sound ↔ Tone` in Plug-in; `L6max Bus B ↔ SAM/Tracks` in Mixer) |
| **Pad `▲ / ▼`** | Tap / `Shift + ▲/▼` | Step Bank `1–16 ↔ 17–32` (`Seq`/`Euc`), Drum Kit (`Drum Pads`), or Track Step `1..8` with `Shift` |
| **`Func` (Bottom-Right)** | Tap / `Shift + Func` | Context Mute/Reseed/Clear Step P-Locks (while holding step) · `Shift + Func` = Global MIDI Panic |
| **`Play ▶` / `Record ●`** | Tap | Start/Stop 24 PPQN Clock & Sequencer (`▶`) · Toggle real-time recording (`●`) |
| **Hold Pad + Encoders** | Hold + Turn | Contextual drill-down: **Track Setup** (`Track/Mix`), **Channel Strip** (`Mixer`), **Step P-Locks** (`Sequencer`) |
| **Hold Step Pad + Keys** | Hold + Play | Record single notes or polyphonic chords directly onto the held step |
| **Pad 16 (`Track/Mix`)** | Tap / `Shift + Key` | Arm/trigger Live Keyboard Transposition (Scale-Locked, Beat/Bar quantized) |
| **AtomS3R `BtnA`** | Click / Hold / 2s | Short click: cycle sub-page · Hold >= 600 ms: MIDI Panic · Hold >= 2 s: Toggle Wi-Fi/OTA |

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
