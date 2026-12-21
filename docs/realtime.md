# Realtime: microcell's performance backbone

`lib/microcell_core/src/microcell/rt/`, pure headers (tested on the computer: `test/test_rt`). A device's sound breaks up when its audio task can't fill a block before the output needs it; these parts measure that, say it, and shed load before it happens. Vox-cell is the first device on it (`devices/voxcell`: `src/main.cpp`, `src/play.h`, `src/engine.h`).

| Header | What it is |
| --- | --- |
| `meter.h` | A task's block timed against its budget, in named sections. The task that runs the blocks writes; another task takes a report (mean and worst a block, each section's, blocks over budget, underruns, what the host was doing in the worst block) without a lock. The writer also closes a short window every N blocks, for the governor. |
| `governor.h` | Reads the windows and sheds load: the device's steps (fewer voice notes, a smaller pool, thinned strikes, a lower rate...), tried in order, each shed again until it says it can't, given back in reverse once the load plus what the step was learnt to cost fits. Its health (ok, strained, late) is for a screen. |
| `parts.h` | The device's optional parts by name (screen, touch, radio, an engine's voices), on or off, so each one's cost is measured by itself; `baseline` turns all off. |
| `console.h` | Commands by name over serial (or a script), `help` lists them, every answer prefixed by the device's name. |
| `probe.h` | Measurement plans: steps of console commands, a settle, a measured span, a row each, a table at the end with each row's change from the first. Non-blocking, ticked by the device's loop. |
| `report.h` | A report and a governor's state as console lines, the same on every device. |

## A device on it

1. A meter for the audio task (`Meter<N> sound{"sound", blockUs, esp_timer_get_time}`), its sections added before the task starts, each timed with a `Meter::Scope`; `blockStart()` and `blockEnd(out.underruns())` around each block, and `gov.window(sound.window())` when `blockEnd` says a window closed. An engine takes the meter and times its own parts (vox-cell's `Engine::useMeter`, cells' `Voice::layerUs`).
2. The governor's steps, each a function on the audio task (`bool(bool shed)`, true where it did something).
3. The parts, each a flag the device reads where it runs the part, or a setter.
4. A console fed from serial, the parts and the probe attached, the device's own commands added; its plans with a fixture (a steady, repeatable load) and the governor held, so a row's change is its step's alone.

The underrun count is the output's (`mc::out::AudioI2s::underruns()`), counted from the meter's first block: what the output lost before its task started isn't a block's.
