# ChromaField

ESP32-S3 / ESP32-C3 WS2812 LED visualizer for MIDI, built on microcell. It takes notes and drums from UART MIDI, USB-MIDI (S3) or WebMIDI and renders them as a two-layer field. The melodic foreground (21 physics params) and the percussive background (14 params) are each controlled from a morph pad, and 6 snapshots can be saved. In auto-channel mode the engine learns a style for each MIDI channel (bass, pad, arp, drums, …).

## Geometry

Set the field size with build flags in `platformio.ini`:

```ini
-DMATRIX_W=20
-DMATRIX_H=20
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

## Network

Wi-Fi comes up at boot. It joins the saved network and falls back to the SoftAP `ChromaField-Setup` (password `12345678`) after 9 s. Open the Web UI at `http://chromafield.local`. UDP logs go to port 5555 (`nc -u -l 5555`), and the logs are also available at `/api/logs`.
