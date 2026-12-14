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
| `src/setup.ts` | setup over the configuration port (`60`–`64`): chip, flash and MAC; the network; a host name, network and password set, and waiting while it joins |
| `src/caps.ts` | step 1: a secure page, Web MIDI with SysEx, Web Serial, the releases, each with what to do when it fails |
| `src/devices.ts`, `src/boards.ts` | the family (ids, identity models, a line on each), and which board's build fits a device by chip, flash and (a P4's) revision |
| `src/image.ts` | over serial: the partition table, the slot otadata boots, the device its app is for (its `MCIMG1:` tag) |
| `src/plan.ts` | step 4's confirmation: “flashing X to Y over Z”, and what is overwritten, kept or saved first |
| `src/page.ts`, `index.html` | the page, seven steps: browser, device (MIDI first, then serial), its firmware, confirm, flash with progress and log, restart checked and Wi-Fi set, a link to its page |

```bash
npm ci
npm test          # against the firmware's own receiver, compiled natively (needs g++)
npm run build     # dist/: the page
node test/e2e.mjs [shots/]   # the seven steps in headless Chromium, Web MIDI wired to fake_device (needs a global playwright)
```

The tests run `test/fake_device.cpp`: `lib/microcell_core`'s `ControlProtocol`, `ota::Receiver` and `SetupSysEx` over stdin and stdout, with chunks dropped on the way where a test asks.
A page on https can't reach `http://<host>.local`, so step 7's check is the device's own word over MIDI (`62`); the page only tries the link itself when it is served over http.
What only a unit can show (Web MIDI and Web Serial themselves, the flash, the reboot) is checked on hardware.
