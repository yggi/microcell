# cells-push

Host-side TypeScript CLI that realizes [`yggi/cells`](https://github.com/yggi/cells) pieces (`.cells` or literate `.md` piece files) using `@yggi/cells` directly and pushes the pre-realized, 24 PPQN timed MIDI loop + `free()` parameter bindings to `atom-companion` over Wi-Fi.

## Setup

Inside the repo's `nix-shell` (which provides `nodejs_22`):

```bash
npm --prefix tools/cells-push install
```

## Quick Start

```bash
# Push a multi-channel .cells piece (SAM2695 Bus A + External Bus C) and start playback:
npm --prefix tools/cells-push run push -- examples/suitcase-demo.cells \
  --host 192.168.1.239 \
  --prog "1:33,2:4,10:0" \
  --param "lead.lpf=circuit.mfilter" \
  --play

# Live-coding hot-swap (re-realizes & swaps cleanly on the next bar boundary on every save):
npm --prefix tools/cells-push run push -- examples/suitcase-demo.cells \
  --host keycompanion.local --watch

# Persist pushed loop to AtomS3R LittleFS flash (survives power-cycle with Wi-Fi off):
npm --prefix tools/cells-push run push -- examples/suitcase-demo.cells \
  --host keycompanion.local --save
```

## Default Bus Mapping (Outside `.cells`)

`.cells` files stay hardware-agnostic. `cells-push` maps `@yggi/cells` MIDI output slots (`map=midi(ch, slot)`) to `atom-companion`'s suitcase buses:

| MIDI Card Slot | Default Bus |
| --- | --- |
| Slot 1 (default / no MIDI card) | **Bus A** (`SAM2695`) |
| Slot 2 (`map=midi(ch, 2)`) | **Bus C** (`External Gear`) |
| Slot 3 (`map=midi(ch, 3)`) | **Bus B** (`Zoom L6max`) |
| Slot 4 (`map=midi(ch, 4)`) | **Bus A+C** (`Layered`) |

Override per-channel (`--bus-map "1:A,2:A,10:A,4:C"`), per-slot (`--port-map "1:A,2:C"`), or with `--map-file mapping.json`:

```json
{
  "portBus": { "1": "A", "2": "C" },
  "channelBus": { "4": "C" },
  "programs": { "1": 33, "2": 4, "10": 0 },
  "params": {
    "lead.lpf": { "id": "circuit.mfilter", "midiCc": 21 },
    "pad.lpf":  { "label": "Pad Cutoff", "bus": "A", "ch": 2, "cc": 74, "midiCc": 22 }
  }
}
```
