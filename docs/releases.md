# Releases

Firmware binaries never go in git. CI builds every target, checks it and describes it in `release.json`; a tag makes a GitHub Release (the record), and Pages serves a copy, because a browser can't fetch release assets (GitHub sends no CORS header for them) and Pages shares its origin with the hosted cell-universe (`yggi.github.io`).

## What is built

`tools/release/targets.json` lists each target: a device on a board, its PlatformIO env, its chip, its identity model and how its controls are declared.

| Target | Env | Flash |
|---|---|---|
| `chipcell/s3-devkitc`, `chromafield/s3-devkitc` | `esp32-s3` | 8 MB |
| `chipcell/s3-supermini`, `chromafield/s3-supermini` | `s3-supermini` | 4 MB |
| `chipcell/c3-devkitm`, `chromafield/c3-devkitm` | `esp32-c3` | 4 MB |

SoundPal Color joins when its device is on `main`. The companion is not a family device and is not released.

## When

The workflow is `.github/workflows/firmware.yml`.

- **A pull request:** every target built as `0.0.0-pr.<run>`, kept as artifacts for 14 days, never published.
- **A push to `main`:** built as `0.0.0-next.<run>` and published to Pages as `firmware/next/`. A `0.0.0` version sorts before every release, so nothing offers `next` as an update; it is chosen by hand.
- **A tag `vX.Y.Z`:** built as `X.Y.Z` (one version for the whole family, since the devices share `microcell_core`), made a GitHub Release with every file as an asset, then Pages rebuilt from every release.

The version is compiled in through each device's version macro (`CHIPCELL_VERSION`, `CHROMAFIELD_VERSION`), so the manifest and `/api/manifest` say it. The manifest's hash therefore changes with every version.

## The checks

`tools/release/release.py collect` refuses a build:

- whose bootloader or app is not an ESP image for the target's chip (the image header's chip id);
- whose partition table lacks two OTA slots and otadata;
- whose app is bigger than its smallest OTA slot.

It records the flash size from the bootloader's header, the app's ESP-IDF version and its headroom, and the manifest the controls produce with the env's own `-D` flags (compiled natively, so it is the firmware's byte for byte).

## The partition table

Pinned in each device's `platformio.ini`, from Arduino's tables:

- **ChipCell:** `default.csv`, the table every unit has had so far: nvs, otadata, two 1.25 MB app slots, SPIFFS, coredump.
- **ChromaField:** `min_spiffs.csv`: two 1.875 MB app slots and a 128 KB SPIFFS it doesn't use. Its app (about 1.32 MB) outgrew `default.csv`'s slots. nvs sits where it did, so a unit moving over keeps its settings, but the move is a full flash over USB.

An update writes only the spare app slot; the table, the bootloader and nvs change only by a full flash over USB.

## Rollback

A new firmware proves itself before it is kept (`lib/microcell_core/src/microcell/ota/health.h`). After an update (Wi-Fi `/update` or ArduinoOTA today, SysEx next), the bootloader starts the new app as *pending verify*. Until the app marks itself valid, any reset (a crash, the watchdog, a power cut) boots the previous app again.

- The Arduino core would mark it valid during init; `MC_OTA_HEALTH()` stops that (`verifyRollbackLater()`), and the device decides instead.
- **Kept** when `setup()` returned, the controls table is sound, `loop()` runs, every check the device added passed, and 10 s have gone by.
- **Rolled back** at once when a check fails, or 60 s after boot when one is still outstanding.
- A host's confirmation (`CHECK_HOST`) joins the required checks when updates arrive over SysEx.
- A full flash over USB leaves nothing pending, so it is never rolled back: it is the way back when all else fails.
- The prebuilt Arduino libraries enable rollback (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` in esp32-arduino-lib-builder's `configs/defconfig.common`, release/v5.3, read 2026-12-13). `ota/health_esp.h` refuses to build without it, so every CI build proves it.

### Proving it on a unit

Every device has two builds that must be rolled back, `selftest-stall` (never reports `setup()`, so the deadline passes) and `selftest-crash` (aborts 5 s after boot). CI keeps them as artifacts. On a unit with Wi-Fi:

1. Flash a good build over USB and note its version (the web page or the identity reply).
2. Send `selftest-stall` as an update: `curl -F update=@firmware.bin http://chipcell.local/update`.
3. The serial log says `ota: new firmware … pending verify`; after 60 s, `rolling back`; the unit comes back on the version from step 1.
4. The same with `selftest-crash`: it aborts once, and the next boot is the previous version.
5. Send a good build: after 10 s, `ota: checks passed, firmware kept`; reset it and it stays.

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
               "asset": "chipcell-s3-supermini-app.bin", "offset": 65536, "size": 0, "sha256": "…"}],
    "manifest": {"hash": "a41b57c8", "path": "…/manifest.json", "asset": "…", "size": 0, "sha256": "…"}
  }]
}
```

`path` is where a file sits on Pages, under the release's folder; `asset` its name among the GitHub Release's assets. A full flash writes every file at its `offset`; an update sends `app` alone.

## Pages

```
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

## Next

Signing each app with updates over the SysEx config port, then a web flasher, follow; see the proposal linked from [yggi/cell-universe#180](https://github.com/yggi/cell-universe/issues/180).
