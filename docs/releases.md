# Releases

Firmware binaries never go in git. CI builds every target, checks it and describes it in `release.json`; a tag makes a GitHub Release (the record), and Pages serves a copy, because a browser can't fetch release assets (GitHub sends no CORS header for them) and Pages shares its origin with the hosted cell-universe (`yggi.github.io`).

## What is built

`tools/release/targets.json` lists each target: a device on a board, its PlatformIO env, its chip, its identity model and how its controls are declared. ChipCell's, SoundPal's, ChromaField's and Pebble's entries are written from their `device.microcell` ([tools/declare](../tools/declare/README.md)).

| Target | Env | Flash |
|---|---|---|
| `chipcell/s3-devkitc`, `chromafield/s3-devkitc` | `esp32-s3` | 8 MB |
| `chipcell/s3-supermini`, `chromafield/s3-supermini` | `s3-supermini` | 4 MB |
| `chipcell/c3-devkitm`, `chromafield/c3-devkitm` | `esp32-c3` | 4 MB |
| `soundpal/s3-supermini` | `esp32-s3` | 4 MB |
| `companion/atoms3r` | `m5stack-atoms3r` | 8 MB |
| `fifth/tab5`, `fifth/tab5x` | `tab5` (ESP32-P4 v1.x), `tab5x` (v3.x) | 16 MB |
| `cellphone/cyd` | `cyd` (classic ESP32, the Cheap Yellow Display) | 4 MB |
| `voxcell/4848s040` | `4848s040` (ESP32-S3, the Guition 4848S040) | 16 MB |
| `protocell/s3-zero`, `pebble/s3-zero` | `zero` (ESP32-S3-Zero, 2 MB quad PSRAM) | 4 MB |

ChipCell, ChromaField, SoundPal and protocell take updates over MIDI. The companion (its configuration port is DIN), fifth (no updates over MIDI yet), cell-phone (`cellphone`: no control protocol yet; its USB is a CH340 serial bridge, so it never has USB MIDI) and vox-cell (`voxcell`: the same, on an S3) are flashed whole over USB; each still carries its tag (`MC_IMAGE_TAG`, `ota/tag.h`), so the flasher tells over serial which device a board runs. cell-phone and vox-cell declare no controls, so their builds carry no manifest, and their `model` is 0 (no identity yet). A classic ESP32's bootloader sits at 0x1000. An ESP32-P4's bootloader sits at 0x2000.

## When

The workflow is `.github/workflows/firmware.yml`.

- **A pull request:** every target built as `0.0.0-pr.<run>`, kept as artifacts for 14 days, never published.
- **A push to `main`:** built as `0.0.0-next.<run>` and published to Pages as `firmware/next/`. A `0.0.0` version sorts before every release, so nothing offers `next` as an update; it is chosen by hand.
- **A tag `vX.Y.Z`:** built as `X.Y.Z` (one version for the whole family, since the devices share `microcell_core`), made a GitHub Release with every file as an asset, then Pages rebuilt from every release.

The version is compiled in through each device's version macro (`CHIPCELL_VERSION`, `CHROMAFIELD_VERSION`, `SOUNDPAL_VERSION`, `COMPANION_VERSION`, `FIFTH_VERSION`, `PROTOCELL_VERSION`), so the manifest and `/api/manifest` say it. The manifest's hash therefore changes with every version.

A device's own default (`0.0.0-dev` on fifth) is never bumped by hand in a pull request: the build sets the real one, and a hand bump only makes two pull requests conflict.

## The checks

`tools/release/release.py collect` refuses a build:

- whose bootloader or app is not an ESP image for the target's chip (the image header's chip id);
- whose partition table lacks two OTA slots and otadata;
- whose app is bigger than its smallest OTA slot;
- whose app carries no tag for its device (`MCIMG1:<device>`, written by `MC_OTA_UPDATES()`), the tag an update over SysEx is checked against.

It records the flash size from the bootloader's header, the app's ESP-IDF version and its headroom, and the manifest the controls produce with the env's own `-D` flags (compiled natively, so it is the firmware's byte for byte).

## The partition table

Pinned in each device's `platformio.ini` (a declared device's `build: partitions`), from Arduino's tables:

- **ChipCell:** `default.csv`, the table every unit has had so far: nvs, otadata, two 1.25 MB app slots, SPIFFS, coredump.
- **ChromaField:** `min_spiffs.csv`: two 1.875 MB app slots and a 128 KB SPIFFS it doesn't use. Its app (about 1.32 MB) outgrew `default.csv`'s slots. nvs sits where it did, so a unit moving over keeps its settings, but the move is a full flash over USB.
- **protocell:** its own `partitions.csv`: two 1.5 MB app slots, 896 KB of LittleFS (`library`) for the instruments and pieces it will hold, coredump.

An update writes only the spare app slot; the table, the bootloader and nvs change only by a full flash over USB.

## Rollback

A new firmware proves itself before it is kept (`lib/microcell_core/src/microcell/ota/health.h`). After an update (over SysEx, or Wi-Fi `/update` and ArduinoOTA in development builds), the bootloader starts the new app as *pending verify*. Until the app marks itself valid, any reset (a crash, the watchdog, a power cut) boots the previous app again.

- The Arduino core would mark it valid during init; `MC_OTA_HEALTH()` stops that (`verifyRollbackLater()`), and the device decides instead.
- **Kept** when `setup()` returned, the controls table is sound, `loop()` runs, every check the device added passed, and 10 s have gone by.
- **Rolled back** at once when a check fails, or 60 s after boot when one is still outstanding.
- An update over SysEx is kept only once the host that sent it confirms it (`45`, [control-protocol.md](control-protocol.md)): the device notes it in NVS before rebooting, and `CHECK_HOST` joins the required checks.
- A full flash over USB leaves nothing pending, so it is never rolled back: it is the way back when all else fails.
- The prebuilt Arduino libraries enable rollback (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` in esp32-arduino-lib-builder's `configs/defconfig.common`, release/v5.3, read 2026-12-13). `ota/health_esp.h` refuses to build without it, so every CI build proves it.

### Proving it on a unit

Every device has two builds that must be rolled back, `selftest-stall` (never reports `setup()`, so the deadline passes) and `selftest-crash` (aborts 5 s after boot). CI keeps them as artifacts. On a unit with Wi-Fi:

1. Flash a good build over USB and note its version (the web page or the identity reply).
2. Send `selftest-stall` as an update: `curl -F update=@firmware.bin http://chipcell.local/update`.
3. The serial log says `ota: new firmware … pending verify`; after 60 s, `rolling back`; the unit comes back on the version from step 1.
4. The same with `selftest-crash`: it aborts once, and the next boot is the previous version.
5. Send a good build: after 10 s, `ota: checks passed, firmware kept`; reset it and it stays.

## Signing

Every app is signed: ECDSA P-256 over its SHA-256, the signature in `release.json` beside the app (`signature`: `key`, `ecdsa_p256` as r || s in hex). An update over SysEx is refused unless its signature verifies against a key the running firmware trusts (`ota/keys.h`).

- **The release key** signs tags. Its private half is the repository secret `MICROCELL_SIGNING_KEY` and nowhere else; its public half is `tools/release/keys/release.pub.pem`. A release build trusts it alone (`MC_OTA_TRUST_DEV=0`) and has updates over Wi-Fi off (`MC_OTA_WIFI=0`).
- **The dev key** signs everything else (pull requests, `next`, your own builds). Its private half is committed (`tools/release/keys/dev-signing-key.pem`): anyone can sign with it, so only development firmware trusts it.
- No eFuses are burnt: no Secure Boot, no flash encryption. A full flash over USB is always the way back, and it ignores signatures.

Making the release key, once, on a computer you trust:

```bash
openssl ecparam -name prime256v1 -genkey -noout -out microcell-release.pem   # keep it offline
openssl ec -in microcell-release.pem -pubout -out tools/release/keys/release.pub.pem
python3 tools/release/release.py keys-header                                # rewrites ota/keys.h
# commit both; paste microcell-release.pem into Settings, Secrets, Actions, MICROCELL_SIGNING_KEY
```

A tag fails to build until both are in place.

## `release.json`

```json
{
  "schema": 1, "family": "microcell", "version": "0.1.0", "channel": "release",
  "commit": "<sha>", "date": "<ISO 8601>", "notes": "<the GitHub Release>",
  "targets": [{
    "device": "chipcell", "name": "ChipCell", "model": 2, "board": "s3-supermini",
    "chip": "esp32s3", "env": "s3-supermini", "flash_size": "4MB",
    "app": {"project": "…", "idf": "…", "built": "…", "slot_size": 1310720, "headroom": 0},
    "partitions": [{"label": "nvs", "type": 1, "subtype": 2, "offset": 36864, "size": 20480}],
    "files": [{"role": "bootloader|partitions|otadata|app", "path": "chipcell/s3-supermini/app.bin",
               "asset": "chipcell-s3-supermini-app.bin", "offset": 65536, "size": 0, "sha256": "…",
               "signature": {"key": "release", "ecdsa_p256": "<r || s, hex>"}}],
    "manifest": {"hash": "a41b57c8", "path": "…/manifest.json", "asset": "…", "size": 0, "sha256": "…"}
  }]
}
```

`path` is where a file sits on Pages, under the release's folder; `asset` its name among the GitHub Release's assets. A full flash writes every file at its `offset`; an update sends `app` alone, with its signature (only the app carries one).

## Pages

```
index.html, site.css                the homepage, devices/<device>/index.html a page each (web/site)
flasher/                            the flasher (web/flasher)
firmware/index.json                 latest, every release (newest first), next
firmware/v0.1.0/release.json
firmware/v0.1.0/<device>/<board>/{bootloader,partitions,otadata,app}.bin, manifest.json
firmware/next/…                     the same, for the latest push to main
```

Pages is rebuilt from the GitHub Releases each time, each file checked against its `release.json`, so a release can't drift from its record. Pages must be on, its source set to GitHub Actions (Settings, Pages).

## Locally

```bash
python3 -m unittest discover -s tools/release           # the tool's tests (no PlatformIO needed)
python3 tools/release/release.py flags chipcell s3-supermini
python3 tools/release/release.py manifest --target chipcell/s3-supermini --version 0.1.0
```

## The flasher

`web/flasher/` ([its README](../web/flasher/README.md)), on Pages at `/flasher/`, reads `firmware/index.json` beside it. Seven steps: the browser's capabilities; the device found over MIDI first, then over serial; its board and the firmware it can take; what will be overwritten, confirmed; the flash with progress and log; its restart checked, then its host name and Wi-Fi set over the cable (setup, `60`–`64`); a link to its page.

- **Update** (Web MIDI, the configuration port): the device's status, the app fetched and checked (SHA-256 and signature, in the browser), sent, the reboot waited for, the new version confirmed, its own checks waited for. If the device comes back on the old version, it says so.
- **Full flash** (Web Serial, esptool-js): the ROM's download mode reached by `48` or the BOOT button; nvs and the partition table read first, nvs offered for download; every file written at its offset, each checked by MD5; a changed partition table said.

## Next

cell-universe lifts `web/flasher/` to realize [yggi/cell-universe#180](https://github.com/yggi/cell-universe/issues/180) for the microcell family.
