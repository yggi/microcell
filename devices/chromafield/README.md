# ChromaField

ESP32-S3 / ESP32-C3 WS2812 LED visualizer for MIDI, built on microcell. It takes notes and drums from UART MIDI, USB-MIDI (S3) or WebMIDI and renders them as a two-layer field. The melodic foreground (21 physics params) and the percussive background (14 params) are each controlled from a morph pad, and 6 snapshots can be saved. In auto-channel mode the engine learns a style for each MIDI channel (bass, pad, arp, drums, …).

## Geometry

Set the field size in [`device.microcell`](device.microcell), under the board, and write `platformio.ini` from it ([tools/declare](../../tools/declare/README.md)):

```yaml
define: {MATRIX_W: 20, MATRIX_H: 20}
```

- **Matrix:** any `W×H`. Motion speed, blob size and brightness are normalised to the 20×20 reference, so the same scenes look similar at 8×8, 32×8 or 64×64.
- **Strip:** `MATRIX_W=<leds> MATRIX_H=1`. Pitch maps along the strip. Effects that need a vertical axis have 1D counterparts: the oscilloscope becomes travelling brightness crests, rockets streak in from the ends, and sparks split both ways. Background rings expand from the centre.
- **Wiring:** origin corner, scan axis, serpentine and colour order are set at runtime in the Web UI (Matrix Layout).
- **Limits:** up to 4096 LEDs, at about 90 B of RAM per LED.

At boot a rainbow sweeps the whole field for about 3 s and then crossfades into the live engine, so every LED is tested on every hue. The Web UI's *Test Pattern* shows the orientation: corners TL red, TR green, BL blue, BR yellow (on a strip: start red, end green).

## Build & flash

From the repo root, run `nix-shell`, then:

```bash
cd devices/chromafield
pio run -e esp32-s3                 # or -e esp32-c3
pio run -e esp32-s3 -t upload       # USB: the S3 runs TinyUSB MIDI (no CDC), so hold BOOT while plugging in
pio run -e ota -t upload            # Wi-Fi: HTTP upload to http://chromafield.local/update (C3: -e ota-c3)
pio run -e espota -t upload         # Wi-Fi: ArduinoOTA (C3: -e espota-c3)
```

You can also upload a `.bin` in the Web UI under *Matrix Layout … & Firmware → Firmware Update*. While an update is running, the LEDs show its progress.

## MIDI control

The engine itself is the library's `mc::chroma::Field` (`lib/microcell_core/src/microcell/chroma/field.h`) on a light output (`out/light.h`); `src/engine.h` sets the geometry from `MATRIX_W`/`MATRIX_H`, sends the output through FastLED and draws the boot rainbow. `tools/chroma_golden/run.sh` checks that it draws what it drew when it lived here.

Every control is declared once in [`device.microcell`](device.microcell) (63 of them, the engines' in the library's `engines/chroma.yaml`: the LEDs, playing, MIDI, the hardware pins, and the two engines, `chroma_melody` for the melodic foreground and `chroma_rhythm` for the percussive background). The web UI's engine sliders, `/api/manifest`, `/api/params` and the MIDI control protocol all come from it ([docs/control-protocol.md](../../docs/control-protocol.md)).

- **USB** shows two ports: *ChromaField* (music) and *ChromaField Config* (control on every channel: NRPN, Bank Select + Program Change, SysEx).
- **Management channel**: off by default. Set it in the web UI (MIDI Control) or by NRPN 0x020 on the config port, and that channel of the main port and DIN becomes control.
- **Programs**: bank 0 the six snapshots, bank 1 `chroma_melody`'s eight presets, bank 2 `chroma_rhythm`'s eight.
- **Performance CCs** on any channel stay as they were (CC 1/74 melody morph, 71/72 rhythm morph, 73/75/76/77, learnable), and so does Program Change 0–5 on any channel, which can be switched off (`midi.pc_any_channel`).

## Network

Wi-Fi comes up at boot. It joins the saved network and falls back to the SoftAP `ChromaField-Setup` (password `12345678`) after 9 s. Open the Web UI at `http://chromafield.local`. UDP logs go to port 5555 (`nc -u -l 5555`), and the logs are also available at `/api/logs`.
