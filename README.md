# microcell

Lean, hard-real-time firmware core for **musical microcontroller devices** (ESP32 family), part of the [cells](https://github.com/yggi/cells) ecosystem.

Today microcell is a header-only C++ library (`mc::`) plus the devices built on it. The goal is an esphome-style **declarative firmware generator**: you describe a device (board, MIDI transports, controllers, sound/light engines, parameters), and microcell generates and builds the firmware.

## Layout

```
shell.nix                 shared Nix (FHS) dev env: PlatformIO, esptool, node 22, …
platformio.ini            native env → unit tests for the library
lib/microcell_core/       the library (src/microcell/*.h)
test/test_microcell_core/ library unit tests (native)
devices/
  companion/              AtomS3R + Launchkey Mini MK4 + SAM2695 suitcase companion
  chromafield/            ESP32-S3/C3 LED matrix / strip MIDI visualizer (any WxH, down to 1D)
  chipcell/               ESP32-S3/C3 four-voice retro chip synth: MIDI in, 1-bit PDM line out or piezo
```

Each `devices/<name>/` is a standalone PlatformIO project that pulls in the library via `lib_extra_dirs = ../../lib`.

## Library modules (`lib/microcell_core/src/microcell/`)

| Header | Provides |
|---|---|
| `midi.h` | `mc::MidiMsg`, `mc::MidiOut` / `MidiIn` |
| `uart_midi.h`, `usb_midi_host.h`, `usb_device_midi.h` | MIDI transports: DIN/TRS UART, USB host, USB device (up to four named cables); SysEx handed whole to `onSysEx()` |
| `clock.h` | `mc::MasterClock`, `mc::MidiClockOut`, `mc::ClockListener` |
| `scales.h` | `mc::music`, `mc::TransposeEngine` |
| `event_loop.h` | `mc::EventLoopPlayer`: plays pre-realized timed MIDI loops (cells pieces) |
| `params.h` | `mc::ParamRegistry`: named parameters, NVS persistence, CC hooks (the companion) |
| `controls.h` | `mc::Control`, `mc::ControlTable`: a device's controls declared once, its manifest |
| `control_protocol.h` | `mc::ControlProtocol`: NRPN, Bank Select + Program Change and SysEx on a config port or management channel ([docs/control-protocol.md](docs/control-protocol.md)) |
| `storage.h` | `mc::Storage` (NVS) |
| `net_shell.h`, `net_http_sync.h` | on-demand Core-0 Wi-Fi/HTTP/OTA shell, `/api/params` |
| `log.h` | `mc::RemoteLog` (UDP :5555) |
| `chip/osc.h`, `chip/kits.h`, `chip/chip.h` | `mc::chip::Chip`: four chip voices (pulse, 4-bit triangle, saw, wavetable, pitched LFSR noise; ring, sync, xor), a frame clock stepping envelopes, arps and sweeps, a melody and a rhythm engine, filter and crush; pure, integer at audio rate |

## Develop

```bash
nix-shell                          # at the repo root; first run creates .pio-venv with PlatformIO

pio test -e native                 # library tests

cd devices/companion
pio run                            # AtomS3R firmware (see devices/companion/README.md for flashing/OTA)
pio test -e native                 # companion UX/widget/event-loop tests

cd ../chromafield
pio run -e esp32-s3                # or -e esp32-c3

cd ../chipcell
pio run -e esp32-s3                # or -e esp32-c3; see devices/chipcell/README.md for wiring
pio test -e native
```

You can also run `nix-shell ../../shell.nix` from inside a device directory. The PlatformIO core (toolchains, frameworks) is cached in `~/.platformio`.

## History

The library and the companion firmware grew up together in `atom-launchkey-sam`. Their history was imported here with paths rewritten (`src/` → `devices/companion/src/`, …). Chromafield was never committed there, so it starts here.
