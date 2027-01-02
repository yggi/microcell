# The microcell control protocol (version 1)

A device declares every control once, in a `constexpr` table of `mc::Control` (`lib/microcell_core/src/microcell/controls.h`), written by hand or from its `device.microcell` ([tools/declare](../tools/declare/README.md)).
From that table come the manifest, the NRPN each control answers to, the device's `/api/params`, what a preset holds and the web UI's widgets.
`mc::ControlProtocol` (`control_protocol.h`) speaks it; both are pure and tested natively (`test/test_controls`).

## Where control is

The same messages are understood in three places:

- **The configuration port**: a second USB-MIDI cable (ChromaField: "ChromaField Config"). Every channel there is control; nothing there reaches the engines as music.
  Companion has no USB device port (its USB hosts the Launchkey): its configuration port is the Unit MIDI's DIN in (Bus A's RX), and it replies on Bus C's DIN out, since the unit's DIN out only echoes its in.
- **The management channel** of the main port and DIN in: off by default (`midi.management_channel`, NRPN 0x020). When it is set to a channel, that channel is control and the other 15 stay content.
- **SysEx** with our header is recognised on every port, since its header names it.

On content channels only CCs mapped for performance (the defaults in the table's `cc`, and CC learn) act.
NRPN, Bank Select and Program Change are not taken there (ChromaField's legacy "program change 0–5 on any channel" stays, switchable: `midi.pc_any_channel`, NRPN 0x021).

## Setting a control: NRPN

CC 99 and CC 98 select the control's pinned 14-bit number (`nrpn` in the table, never renumbered or reused).
CC 6 sets the value's top 7 bits and commits, scaled to the full range (`v << 7 | v`), so a 7-bit sender sweeps the whole range.
CC 38 then sets the low 7 bits and commits the exact 14-bit value.
A value is 0–16383 over the control's `[lo, hi]`, every type alike: an int, an enum or a bool is rounded after scaling.
A restart-only control (`reboot`) is never set this way.

## Programs: Bank Select and Program Change

CC 0 picks the bank, Program Change the slot.
Bank 0 is the device's snapshots (every `preset` control of every engine); each engine has a bank of its own (`bank` in the manifest) for its presets.
ChromaField: bank 0 six snapshots (storable), bank 1 `chroma_melody`'s eight factory presets, bank 2 `chroma_rhythm`'s eight; factory presets are read-only.
ChipCell: bank 0 eight snapshots (storable), bank 1 `chip_melody`'s twelve patches, bank 2 `chip_rhythm`'s six kits; on its main port a Program Change on the melody or rhythm channel picks that engine's preset without Bank Select.
SoundPal: the same banks as ChipCell (the chip's rows and presets are the library's, `engines/chip.yaml` and `chip/presets.h`); its encoder picks a patch and sends that Program Change on its main port.
Companion: no banks; its controls are its clock, keys, gear (SAM2695 effects, Circuit Tracks filter, L6max strips) and eight tracks, and a set sends what the surface's encoder for it sends.

## SysEx

`F0 7D 6D 63 <cmd> … F7`: 7D is MIDI's non-commercial ID, 6D 63 "mc".
Numbers are 7-bit groups, most significant first: u14 two bytes, u21 three, u32 five.

| Request | Reply |
|---|---|
| `01` hello | `02` version, manifest hash (u32, FNV-1a of the manifest's bytes), manifest length (u21), management channel (0 off), device id, 00, firmware version, 00 |
| `03` manifest, chunk (u14) | `04` chunk (u14), chunks (u14), up to 192 bytes of the manifest's ASCII JSON |
| `10` get, nrpn (u14) | `11` nrpn (u14), value (u14) |
| `12` get all | `13` last (0/1), count, count × (nrpn u14, value u14), in parts of up to 32 |
| `20` names, bank | `21` bank, count, count × (name, 00) |
| `22` dump, bank, slot | `23` bank, slot, last, count, pairs as `13`, in parts |
| `24` store, bank, slot | `7F` ack, cmd, or `7E` nak, cmd, reason (1 unknown, 2 range, 3 read-only, 4 failed) |
| `30` routes | `31` first, last (0/1), count, count × route (12 bytes), in parts of up to 16 |
| `32` set route, index, route (12 bytes) | `7F` ack or `7E` nak (2: index past the end, an unknown input or target, a CC or note over 127); index = count appends, an empty route (source 7F) removes the one at index |
| `34` store routes | `7F` ack or `7E` nak (4: not kept) |
| `35` default routes | `7F` ack: the firmware's routes again (live, not yet stored) |
| `36` inputs | `37` count, count × (value 0..127, flags, way, range u14), then learning: input, phase, result, how clear 0..127 |
| `50` frame | `51` width (u14), height (u14), first row (u14), rows, last (0/1), the rows' RGB packed 8-to-7, in parts of whole rows of up to 168 bytes |

The route commands answer `7E` nak 1 on a device without inputs.
The frame is what a device with light shows, for a preview: its LEDs in logical order (rows top-down, left to right), RGB before gamma, read as it stands (a frame drawn meanwhile may show in part). Only on the configuration port (elsewhere `7E` nak 13), at most 15 a second (sooner, `7E` nak 5); a device without light answers nak 1. ChromaField and SoundPal answer it.
The inputs' answer is how they stand now, for a page that shows them live and asks again as long as it is open; on the configuration port alone (elsewhere `7E` nak 13), and nak 1 where a device doesn't answer it. protocell does.
An input's value is how firmly it is pressed while bit 0 of its flags says it is held, and how near a hand is while it isn't.
An input's flags: bit 0 held now, bit 1 its range was found by playing it, bit 2 a press lowers its reading. Its way is how it is read, counted as its `way` control lists them (7F: it has none); its range is how far a firm press moves its reading, in percent of its rest.
Learning: the input being learned (7F none, 7E all of them: where they rest, nothing touched), its phase (0 none, 1 hands off, 2 touch it), how the last one ended (0 none yet, 1 found, 2 no touch felt, 3 stopped, 4 disturbed: something moved while nothing should), and how clearly a touch is felt so far.
A route is 12 bytes: source (the input's index), target, number (u14), channel (1..16), lo (u14), hi (u14), curve, curve amount (0..127 for 0..1), flags (bit 0 on).
lo and hi are -1..1 as 8192 ± 8191 (so 0 is exact).
Targets: 1 control (number: its NRPN; set to lo..hi of its range, stepped by a relative input), 2 mod (lo..hi of the control's range added to its value, summed over routes), 3 CC, 4 relative CC (64 ± steps), 5 NRPN (14-bit), 6 pitch bend, 7 note (by the input's gate; number 16383: the note the device gave the input), 8 poly pressure, 9 channel pressure.
Curves: 0 lin, 1 exp, 2 log, 3 s.

A request longer than 128 bytes is dropped. Replies leave by the port the request came on.

The Universal Device Inquiry (`F0 7E <ch> 06 01 F7`) is answered: manufacturer 7D, family `01 00` (microcell), model (ChromaField `01 00`, ChipCell `02 00`, SoundPal `03 00`, Companion `05 00`, fifth `06 00`, protocell `07 00`, Pebble `08 00`), version as four bytes (major, minor, patch, 0).

## Updates

A new app streamed into the device's spare OTA slot (`ota/receiver.h`), on the configuration port alone; on any other port, or DIN, every command is answered `7E` nak 13. Numbers as above; u32 is five bytes (4 + 7 + 7 + 7 + 7 bits). Bytes with their top bit set are packed 8-to-7: each group of up to 7 bytes goes as one byte of their top bits (bit *i* for byte *i*), then their low 7 bits.

| Command | Payload | Answer |
|---|---|---|
| `40` begin | size (u32), model, SHA-256 of the image (32 bytes packed: 37) | `7F` ack, or `7E` nak: 5 busy, 6 bigger than the spare slot, 7 another model, 9 the flash refused (as when the running app is still pending verify) |
| `41` data | sequence (u21, from 0), up to 98 bytes of the image packed (112) | `42` next sequence (u21), or `7E` nak 8 with the sequence expected (u21): resend from there; nak 10 when the first chunk is not an app image for this chip |
| `43` end | the signature: ECDSA P-256 over the image's SHA-256, r and s (64 bytes packed: 74) | `7F` ack, then the device reboots into the new app; or `7E` nak: 6 short, 11 not the SHA-256 announced, 14 not this device's firmware, 12 signed by no trusted key, 9 the image failed ESP-IDF's own checks |
| `44` abort | | `7F` ack: the spare slot is left as it was before begin |
| `45` confirm | | `7F` ack: the new app, pending verify, is kept once its own checks pass too |
| `46` status | | `47` state (0 idle, 1 receiving, 2 written), pending (1 when the running app awaits its checks), model, received (u32), size (u32), spare slot size (u32), next sequence (u21), device id, version (each a 0-ended string) |
| `48` bootloader | | `7F` ack, then the device reboots into the ROM's download mode for a full flash over USB (refused while receiving) |

A host may send up to 4 data messages before their answers. A failed data or end leaves the spare slot as it was; an update with no message for 10 s is abandoned.
After `43`, the device reboots into the new app pending verify (see [releases.md](releases.md), "Rollback"). An app that came this way is kept only after the host sends `45` within 60 s of its boot; otherwise the previous app boots again.

## Cells

An instrument written in [cells](https://github.com/yggi/cells), kept in a slot of the device and played as a program of its cells engine (`cells/library.h`; protocell answers it). On the configuration port alone, as updates; packed bytes and u32 are as there.
A piece travels as cells' bytecode (`docs/language/bytecode.md` in yggi/cells). Its header names a bytecode version, and a device reads only its own: the manifest's `cells` says which, so a host can refuse a piece, with the reason, before it sends a byte.
A slot is a program of the engine's bank, from `first` to `last` in the manifest; the programs before `first` are the firmware's own and read-only.
A device whose channels pass their notes through a processor first (a step sequencer, an arpeggiator: cells' `docs/language/processors.md`) has slots for those too, past the instruments: the manifest's `cells.processors` says from where. Slot `own` + k is the firmware's own behind option k of the channel's `processor` control, read-only; slot `channel` + n is what a host sent for channel n, which that control's last option plays, and until something is sent, the piece at slot `own` + that option in its place (protocell: a sequencer with nothing on its steps). So a host shows a sequence by reading the piece at the slot in force, and changes it by sending the piece changed to the channel's slot and choosing the last option; one erased leaves the firmware's again. One sent while its channel plays is taken up on the beat; it is kept in flash once nothing has sounded for two seconds. `72` lists them from slot `own` on, and never among the instruments.
Where `cells.processors` has `patterns`, the device has a bank of that many any channel may play, at slot `pattern` + 1 and on, written and read as the rest; the channel's `pattern` control says which, 0 its own. Slot `channel` + n is then whichever channel n plays, so what a host writes there is heard: before it sends a piece changed, it asks whether the slot still holds the one it changed. Another pattern chosen while one runs starts once that has come round.

**Whole plays.** Where the manifest's `cells` has `wholes`, the device keeps whole plays too, `count` of them at slot `slot` + 1 and on, each up to `parts` parts, and plays them without a host. The control `control` names (protocell: `play.whole`) chooses one by its number, 0 none; its parts then have the engines in place of the channels' own instruments, and the device's clock starts it. They are written, listed, read back and erased as the rest. The bytes are no bytecode but a list of parts, each an instrument's bytecode, its knobs, its level and its notes as they are to be played: `cells/play.h` says how, and `test/test_cells_play/play.txt` is one, which cell-universe's tests hold too. An `end` checks every instrument in it, and refuses the whole of it with the part's name.

| Command | Payload | Answer |
|---|---|---|
| `70` about | | `71` receiving (0/1), bytecode version, 0 (u32: the dictionary's hash before bytecode version 3, kept so that what follows stays in its place), profile, voices, first slot (u14), last slot (u14), largest piece (u21, bytes), free bytes (u32), next sequence (u21) |
| `72` list, from slot (u14) | | `73` last (0/1), count, count × (slot u14, size u21, hash u32, name, 00): the occupied slots, in parts; ask again from the last one + 1 |
| `74` begin | slot (u14), size (u21), hash (u32, FNV-1a of the bytecode), name (ASCII, up to 40), 00 | `7F` ack, or `7E` nak: 2 slot or name, 3 a built-in program, 5 busy (another slot is being received, or something is measured; the same slot is begun again), 6 too large or no room |
| `75` data | sequence (u21, from 0), up to 98 bytes packed | `76` next sequence (u21), or `7E` nak 8 with the sequence expected (u21): resend from there |
| `77` end | | `7F` ack: it is written, and playing if its slot is the one chosen; or `7E` nak: 5 busy, 6 short, 9 not kept, 11 not the hash announced, 15 this firmware can't play it, then why as text, 00 |
| `78` abort | | `7F` ack |
| `79` read, slot (u14), chunk (u14) | | `7A` slot, chunk, chunks (u14 each), up to 98 bytes of it packed |
| `7B` erase, slot (u14) | | `7F` ack |
| `7C` playing | channel (1 to 16; none given: 1) | `7D` state (0 nothing, 1 being built, 2 ready, 3 refused), program (u14), a kit (0/1), name, 00, why it was refused, 00, count, count × (nrpn u14, value u14, name, 00): the instrument's own knobs, on the controls they turn (nrpn 16383: on none, but by its CC, 70 for the first, on that channel), then count, count × note: a kit's drums in its order; then, of a device with a clock, whether it runs (0/1) and its ticks since the start (u21, 24 a beat), or where the channel has a processor, whether that plays and its ticks since it started; nak 2 for another channel |

A slot changes only at an `end` that is acknowledged: a transfer that is refused, aborted, or quiet for ten seconds leaves it as it was, and a write interrupted by power is found and dropped at the next start.
Up to four `data` may be in flight. The instrument is chosen as any program is: Bank Select, then Program Change.
A whole conversation, byte for byte, is `test/test_cells_library/transcript.txt`; cell-universe's tests hold it too.

## Files

The files a device keeps on its card, reached by path (`files/files.h`; fifth answers it, `devices/fifth/src/card_files.h`, and protocell for the songs in its flash, `devices/protocell/src/songs.h`). On the configuration port alone; packed bytes and u32 are as in updates.
So a host can keep a copy of a card and put it back, or bring a file made elsewhere, without a command for each kind of file.
The manifest's `files` names the folders (`"files":{"folders":["/songs","/scenes",…],"largest":262144}`), and nothing outside them is reached.
A path is printable ASCII, up to 96 characters, with none of `\ : * ? " < > |`; no name on it begins with a dot, which is what the device keeps for itself (`/songs/.playing/`).
The slots of cells pieces are not among them: they have commands of their own (above).

| Command | Payload | Answer |
|---|---|---|
| `52` about | | `53` a card it can read is in (0/1), receiving (0/1), at work on the card (0/1), next sequence (u21), largest file (u21, bytes), free bytes (u32) |
| `54` list | from (u14, 0 for the start), folder, 00 | `55` last (0/1), how many it left out for their names, count, count × (a folder 0/1, size u32, name, 00); ask again from as many as came. The folder is read at 0 and kept for the rest |
| `56` open | path, 00 | `57` size (u21), hash (u32, FNV-1a): the file is read whole, so its parts are of one moment |
| `58` part (u21, from 0) | | `59` part (u21), up to 98 bytes packed |
| `5A` begin | size (u21), hash (u32, FNV-1a), path, 00 | `7F` ack, or `7E` nak |
| `5B` data | sequence (u21, from 0), up to 98 bytes packed | `5C` next sequence (u21), or `7E` nak 8 with the sequence expected (u21): resend from there |
| `5D` end | | `7F` ack: it is on the card, its folders made |
| `5E` abort | | `7F` ack |
| `5F` erase | path, 00 | `7F` ack, also where nothing is there; a folder only when it is empty |

A nak's reasons: 2 a path the device doesn't give, 3 one of its own folders, 5 busy (another file is on its way, or the card is at work), 6 too large or short, 9 the card refused (none in, full, a folder not empty), 11 not the hash announced, 13 not the configuration port, 15 not a file the device can read, then why as text, 00, and 16 not there.

A file changes only at an `end` that is acknowledged: it arrives whole, its hash is checked, the device's own reader for that folder reads it, and it is written beside the old one, read back and put in its place.
`55`, `57` and the answers to `5D` and `5F` wait for the card, tens of milliseconds and more for a large file, and the device answers `52` meanwhile. A transfer with no message for ten seconds is abandoned.
A whole conversation, byte for byte, is `test/test_files/transcript.txt`; cell-universe's tests hold it too.
A device whose manifest names `/songs` and has the control `play.song` plays one of them alone: its number counts from 1 in the order of their names, 0 is none.
Which kinds of file a brain keeps, and what reads each, is one table, `brain/card_files.h`: a new kind is a row there.

## Setup

What a device is made of and its network, so a host on its USB cable can set it up before the device is on any network (the flasher's last steps: a page on https can't reach `http://<host>.local`, but it reaches the configuration port). `setup_sysex.h`; ChipCell, ChromaField and SoundPal answer it. Strings are packed 8-to-7 as above, each ended by 00, so a network's name or password may hold any byte.

| Command | Payload | Answer |
|---|---|---|
| `60` about | | `61` chip (as an ESP image header names it: 5 ESP32-C3, 9 ESP32-S3, 18 ESP32-P4), revision (u14, major × 100 + minor), flash bytes (u32), MAC (6 bytes packed: 7) |
| `62` network | | `63` state (0 off, 1 joining, 2 joined, 3 on its own setup network), signal (−dBm, 0 unknown), then packed: host name, the network it is set to join, the network it is on, its IP address |
| `64` set network | packed: host name, network, password | `7F` ack, then the device keeps them and joins; or `7E` nak: 2 a host name not 1–31 of a–z, 0–9 and `-` (not first or last), a network over 32 bytes, a password of 1–7 or over 63 bytes, a field missing; 13 not the configuration port; 4 not kept |

In `64` an empty host name keeps the host name, an empty network keeps the network and its password, and an empty password with the same network keeps the password. Ask `62` again to see it join: joining takes up to 10 s, and a device that can't join opens its setup network (state 3).
`60` and `62` are answered on any port; `64` only on the configuration port.

## The manifest

JSON, ASCII, served at `/api/manifest` and by SysEx `03`:

```json
{"protocol":1,"device":"chromafield","label":"ChromaField","version":"0.2.0",
 "snapshots":{"bank":0,"slots":6,"storable":true},
 "engines":[{"id":"chroma_melody","label":"Melody","bank":1,"factory":["Oscilloscope", …]}, …],
 "controls":[{"id":"chroma_melody.decay","label":"Decay","group":"Physics","scope":"chroma_melody",
              "type":"float","lo":0.55,"hi":0.985,"def":0.88,"nrpn":290,"preset":true}, …]}
```

A control may also carry `cc` (its default performance CC), `unit`, `options` (an enum's labels, from `lo`), `persist` (kept in flash), `reboot` (applied after a restart) and `hidden`.
A device with input modules adds `inputs` (each `id`, `label` and `kind`: `unipolar`, `bipolar`, `gate`, `relative` or `pad`) and `routes`, its default routes (`source` and `control` by id, `target`, `channel`, `number`, `lo`, `hi`, and `curve`, `amount`, `on` where they aren't the default); a device without them has the manifest it always had.

A device that takes cells pieces adds `cells`: what it `plays` (`instrument`), the `bytecode` version it reads, the highest `profile`, how many `voices` an instrument may have, and its slots, programs `first` to `last` of `bank`, and where its processors' are, `processors` (`own`, `channel`; `pattern` and `patterns` for a bank of them), and its whole plays', `wholes` (`slot`, `count`, `parts`, `control`), where it has any ([Cells](#cells)).
Its engine's knob controls are named for their place (`Knob 1`); what each turns in the instrument playing now is `7D`'s to say, since the manifest doesn't change while the firmware doesn't.

A device that says what is inside it adds `stage` (cell-universe's decision 196): its `sources` (`id`, `label`, a word in `sub`, and the jack's `stream` notes come by, none for its own pins), its `parts`, its `main` chain (each an `id`, a `label` and the `controls` that set it) and the streams it is heard on (`to`), a stream named `jack.signal.direction` (`usb.midi.in`).
A part has its MIDI `channel`, the sources it is played `from`, the `engine` that plays it, and controls by id: the one that chooses its `program`, and its `level` and `pan` where it has them; `processor` is the control that chooses what its notes pass before they reach its instrument (an Enum, its first option none), and `processing` the controls, if any, that set how that is handed the keys. `none` is the program that means it has no instrument of its own, and `at_once` how many parts may have one at a time.
protocell declares one.

A device that draws a face adds `layouts`: `{"face": ...}`, a face in cell-universe's DeviceFace shape (`choices`, `chosen`, `columns`, `areas`, `cells`, `parts` as panels, `look`), its controls bound as `{"kind":"nrpn","number":n,"range":[0,16383]}`, the JSON as the device holds it with the whitespace between tokens dropped (fifth: `devices/fifth/layouts/face.json`, read by the library's `ui/face.h`). A host draws the same pages from it. A binding may add `"follow":"track"`: the device's active track's control, `number` being track 1's and each track's block 0x20 on (the brain's tracks); a host that knows no active track takes it as track 1's. Node types a host does not know (fifth's `tracks`, `steps`, `program`, `perform`, `drums`, `euclid`, `cells`, `encoder` with its `bank` and `enc`, `action`) are drawn on the device alone.
The live routes, which a host may have edited, are read with `30`.

A host keeps the manifest it was built against and compares the hash `hello` returns; a different hash means the device runs other controls, and its manifest can be read over SysEx.
