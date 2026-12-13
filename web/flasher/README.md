# web/flasher

Firmware for microcell devices from a browser, and the module cell-universe lifts to do the same. Served on Pages at `/flasher/`, beside the releases at `/firmware/` ([docs/releases.md](../../docs/releases.md)).

| File | What |
|---|---|
| `src/wire.ts` | the update commands on the wire (`40`–`48`, [docs/control-protocol.md](../../docs/control-protocol.md)), pure |
| `src/update.ts` | `Updater`: status, a signed app streamed with 4 chunks in flight and resent from where the device says, confirm, abort, the bootloader; over any `Link` |
| `src/flow.ts` | `updateAndKeep`: status, update, the reboot waited for, the new version confirmed and its checks waited for; says when it came back on the old one |
| `src/release.ts` | `Releases`: the index, a release, its files, each checked against its SHA-256 and an app against its signature (WebCrypto) |
| `src/keys.ts` | the keys a firmware may be signed by, written by `tools/release/release.py keys-header` |
| `src/discover.ts` | every MIDI port greeted (hello, `01`) and asked for its update status: a device with updates, one from before them, or one guessed from its port's name; what the page offers each |
| `src/midi.ts` | Web MIDI as a `Link`: configuration ports, and a port coming back after a reboot |
| `src/serial.ts`, `src/md5.ts` | a full flash over Web Serial with esptool-js (Apache-2.0): settings and partition table read first, each region checked by MD5 |
| `src/page.ts`, `index.html` | the standalone page: finds the device by itself, picks its builds, updates it over MIDI, else walks through a full flash over USB (download mode by `48` where its firmware has updates, else BOOT and RESET by hand) |

```bash
npm ci
npm test          # against the firmware's own receiver, compiled natively (needs g++)
npm run build     # dist/: the page
```

The tests run `test/fake_device.cpp`: `lib/microcell_core`'s `ControlProtocol` and `ota::Receiver` over stdin and stdout, with chunks dropped on the way where a test asks.
What only a unit can show (Web MIDI and Web Serial themselves, the flash, the reboot) is checked on hardware.
