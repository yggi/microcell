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
  * Hold **Bottom Pad 8 (Panic)** + tap **Top Pad 1** on the Launchkey.
* **Connect:** Joins saved STA Wi-Fi credentials; falls back after 10 s to SoftAP **`AtomCompanion`** (password: `keycompanion`).
* **Web UI:** Open `http://keycompanion.local` (or the IP shown on the AtomS3R screen) for MIDI routing matrix, Wi-Fi settings, live log console, and `.bin` OTA firmware upload.
* **UDP Logs:** Broadcast on port `5555` while Wi-Fi is active (`nc -u -l 5555` or `socat -u UDP-RECV:5555 STDOUT`).

## Controls

### Pads & Performance
| Control | Function |
| :--- | :--- |
| **Keys / Pitch / Mod / Aftertouch** | Play active channel routed to its assigned MIDI bus (held notes & sustain track original channel across switches) |
| **Top Pads 1–7** | Select MIDI Channels **1–7** (active = bright green, others = dim blue) |
| **Top Pad 8** | Select MIDI **Channel 10 (GM Drums)** (amber) |
| **Bottom Pads 1–3** | Select Encoder Page (**1: Sound**, **2: Tone**, **3: Master FX**) |
| **Bottom Pad 4** | Jump to next **GM Family** (or next **GM Drum Kit** on Ch 10) |
| **Bottom Pad 5** | **Channel Mute** toggle (bright red when muted; restores volume on unmute) |
| **Bottom Pad 6** | **Audition** (holds C4 on melodic channels, Kick on Ch 10 while held) |
| **Bottom Pad 7** | **Glide / Portamento** toggle (`CC 65` + applies stored `CC 5` glide time) |
| **Bottom Pad 8** | Tap: **MIDI Panic**; Hold + **Top Pad 1**: Toggle Wi-Fi/OTA; Hold + **Top Pad 2**: Cycle channel MIDI Bus (`SAM`/`L6M`/`EXT`/`A+C`) |
| **AtomS3R Screen Button** | Short click: cycle encoder page; Hold (>= 600 ms): MIDI Panic; Long hold (>= 2 s): Toggle Wi-Fi/OTA |

### Encoders (Relative Mode — Ch 16 CC 85–92 via `B6 45 7F`)
*(On Bus A SAM2695, Cutoff drives live bipolar GS CC1/CC2 TVF sweeps on held notes, while Resonance/ADSR/Vibrato send GS NRPNs. Bus B/C receive standard MIDI CCs.)*

| Encoder | Page 1: **SND** | Page 2: **TONE** | Page 3: **MFX** (Bus A SAM2695) |
| :--- | :--- | :--- | :--- |
| **Enc 1** | Program (`0–127`, GM name) | Attack (NRPN `01:63` / `CC 73`) | Master Volume (SysEx) |
| **Enc 2** | GM Family (`0–15`) / Drum Kit | Decay (NRPN `01:64` / `CC 75`) | Reverb Type (`Room 1..Pan Delay`) |
| **Enc 3** | Volume (`CC 7`) | Release (NRPN `01:66` / `CC 72`) | Reverb Level (Global GS) |
| **Enc 4** | Pan (`CC 10`) | Glide Time (`CC 5`) | Reverb Time (Global GS) |
| **Enc 5** | Reverb Send (`CC 91`) | Vibrato Rate (NRPN `01:08` / `CC 76`) | Chorus Type (`Chorus 1..FB Delay`) |
| **Enc 6** | Chorus Send (`CC 93`) | Vibrato Depth (NRPN `01:09` / `CC 77`) | Chorus Level (Global GS) |
| **Enc 7** | Filter Cutoff (Live GS CC1/CC2 / `CC 74`) | Vibrato Delay (NRPN `01:0A` / `CC 78`) | Chorus Depth (Global GS) |
| **Enc 8** | Filter Resonance (NRPN `01:21` / `CC 71`) | Expression (`CC 11`) | Bank Select MSB (`CC 0`) |

## First-Boot Troubleshooting
* **Screen says `Waiting USB...`:** Check 5V VBUS voltage (>= 4.75V under load), verify `D+`/`D-` aren't swapped, and confirm Easy Start is disabled.
* **Keys play SAM2695, but pads/OLED don't react:** The Launchkey exposes two USB-MIDI interfaces (Interface 0 = MIDI, Interface 1 = DAW). This means the USB host driver bound only to Interface 0 and needs to target Interface 1 / Virtual Cable 1 for DAW SysEx and handshake messages.
