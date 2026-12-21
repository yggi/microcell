# Realtime: microcell's performance backbone

`lib/microcell_core/src/microcell/rt/`, pure headers (tested on the computer: `test/test_rt`). A device's sound breaks up when its audio task can't fill a block before the output needs it; these parts measure that, say it, and shed load before it happens. Vox-cell is the first device on it (`devices/voxcell`: `src/main.cpp`, `src/play.h`, `src/engine.h`).

| Header | What it is |
| --- | --- |
| `meter.h` | A task's block timed against its budget, in named sections. The task that runs the blocks writes; another task takes a report (mean and worst a block, each section's, blocks over budget, underruns, what the host was doing in the worst block, the worst block section by section) without a lock. Stalls (blocks over a set time) are kept section by section with their time in no section (the task kept from running) and a host's counter's change (allocations). The writer also closes a short window every N blocks, for the governor. |
| `memory.h` | The heaps (free, least free since the start, largest block, fragmentation), every allocation counted and timed by core (malloc and its kin wrapped at link time: `MC_RT_COUNT_ALLOCATIONS`), the tasks' stacks at their lowest. |
| `arena.h` | A realtime engine's arena: one block of internal RAM reserved at boot, served in size classes (16 B to 2 KB) with a free list each, carved as a class first needs it and, once used up, a larger free block split for a smaller class. O(1), no search, no heap lock, no fragmentation. Given to one task through the wrapped malloc (`memory::install`: its allocations come from the arena while it serves, every free of its blocks comes back from any task) or as a `std::pmr::memory_resource` (`ArenaResource`). |
| `place.h` | Where a realtime engine's hot data goes (wave tables, delay lines): fast memory (internal RAM) while `keep` bytes of it stay free, else PSRAM; a board's cells library takes it as its MC_CELLS_HOT_MALLOC. A host builds its tables with `keep` at its most (all in PSRAM), then moves those its notes read most into fast memory (cells' `Voice::warm`, the middle of its notes' range first): by heat, not by the order they were built in. |
| `governor.h` | Reads the windows and sheds load: the device's steps (fewer voice notes, a smaller pool, thinned strikes, a lower rate...), tried in order, each shed again until it says it can't, given back in reverse once the load plus what the step was learnt to cost fits. Its health (ok, strained, late) is for a screen. |
| `parts.h` | The device's optional parts by name (screen, touch, radio, an engine's voices), on or off, so each one's cost is measured by itself; `baseline` turns all off. |
| `console.h` | Commands by name over serial (or a script), `help` lists them, every answer prefixed by the device's name. |
| `probe.h` | Measurement plans: steps of console commands, a settle, a measured span, a row each, a table at the end with each row's change from the first. Non-blocking, ticked by the device's loop. |
| `report.h` | A report and a governor's state as console lines, the same on every device. |

## A device on it

1. A meter for the audio task (`Meter<N> sound{"sound", blockUs, esp_timer_get_time}`), its sections added before the task starts, each timed with a `Meter::Scope`; `blockStart()` and `blockEnd(out.underruns())` around each block, and `gov.window(sound.window())` when `blockEnd` says a window closed. An engine takes the meter and times its own parts (vox-cell's `Engine::useMeter`, cells' `Voice::layerUs`).
2. The governor's steps, each a function on the audio task (`bool(bool shed)`, true where it did something).
3. The parts, each a flag the device reads where it runs the part, or a setter.
4. Memory: `-Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc,--wrap=_malloc_r,--wrap=_free_r,--wrap=_calloc_r,--wrap=_realloc_r` in the build flags, `MC_RT_COUNT_ALLOCATIONS()` in one source file, `meter.setCounter("allocations", mc::rt::memory::core1Events)` and `meter.setStall(us)` for the audio task's meter.
5. An arena for the audio task: reserve its block at boot (`heap_caps_malloc(..., MALLOC_CAP_INTERNAL)`, before anything fragments the heap), `memory::install(arena, xTaskGetCurrentTaskHandle())` from the task once its one-off set-up is done (long-lived tables stay on the heap), `memory::serve(false)` to measure without it.
6. A console fed from serial, the parts and the probe attached, the device's own commands added; its plans with a fixture (a steady, repeatable load) and the governor held, so a row's change is its step's alone.

The underrun count is the output's (`mc::out::AudioI2s::underruns()`), counted from the meter's first block: what the output lost before its task started isn't a block's.

## A memory layer of its own?

Measured on vox-cell (2026-12-21) with `memory.h`:

- Rendering allocates nothing. Every allocation on the audio core comes from a note event in the cells interpreter (`render::Synth::press` about 60, a release about 45: its `std::vector`s, `std::function` closers, `shared_ptr`s, `std::map`s keyed by `std::string`), at about 8 µs a call: 0.7 to 0.9 ms an event, a third of a press's 3 ms. Eight at once stalled the sound 9 to 12 ms; vox-cell now spreads them, one a block.
- A held note keeps about 1.1 KB of internal RAM, given back as it ends: no leak. But it comes from the same internal heap as the hot wave tables, which is about half fragmented, so the voice's tables get 11 to 13 KB of it (the rest, 40 KB, goes to PSRAM, where drawing slows it by half), and that varies with how the boot left the heap.

So yes, a layer is worth having, narrowly:

Both are built (`arena.h`, `place.h` with cells' `Voice::warm`, 2026-12-21).


1. **An arena for realtime engines**, reserved in internal RAM at boot before anything fragments it, handed to an engine as a `std::pmr::memory_resource` (a pool of fixed sizes for its note objects). Note events lose their heap time (about a third of a press) and their lock (the heap's, which core 0 can hold), and the general heap its churn. The cells interpreter's containers take an allocator (or a `pmr` type) for it: the larger change, in the library.
2. **Placement by heat**, the library's own instead of each device's (`voxcell_hot_malloc`): what a frame reads (wave tables, delay lines) placed first in internal RAM from the arena, by what the meter says is hot, before cold data takes it.
3. **Not a general malloc.** ESP-IDF's heap serves everything else well enough, and the allocation counting stays as the guard: a realtime task that allocates while it renders shows in `mem` and in each stall.

The larger part of a press (about 2 ms) is the interpreter's own work in double, from flash; that's for the cells library, beside the arena.

## The arena on vox-cell

Reserved at boot (14 KB), installed for the sound task after the voice's set-up; three cycles of 8 presses and 8 releases with the voice alone (`arena on` / `arena off`):

| | heap | arena |
| --- | --- | --- |
| time in malloc and free (about 4,200 calls) | 37.9 ms | 12.1 ms |
| the worst press | 4.0 ms | 2.7 ms |
| blocks of 4 ms or more | 7 | 0 |

It held 10.7 KB at most (8 notes and their tails); with each class's blocks kept to it once carved, 16 KB wasn't enough and 24 KB carved 21.5 KB, so a used-up arena splits a larger free block for a smaller class (72 splits, 512 B lost in those cycles) and 14 KB serves it all but the few requests past 2 KB (a vector of notes growing: on the heap, kept once). The wave tables' share of internal RAM (`voxcell_hot_malloc`) keeps 18 KB free instead of 32 in play (the radio off, the arena already out of that room), so they keep their 10 KB of internal RAM: the voice's render costs what it did (8 notes 571 µs, 559 before the arena; with its tables all in PSRAM, 612). Internal RAM free at idle is 33 KB (37 to 40 before), the least since the start 18 KB.

## A press, and the tables by heat (vox-cell, 2026-12-21)

A press of vox's voice (three layers) measured by its parts (`MC_CELLS_PROFILE`, voxcell's `profile`), a layer's: its note 191 µs, its filters' knobbed tracks 204, its corners (`fastCorners`) 207, into the notes 19. Without changing a sample (cells' vectors, both paths, all passing): its place (an `atan2`, a cosine and a sine in double) kept for the gains it was last worked out for; its pitch and level read ahead on their tracks and the reading put back, not read from a copy; the knobbed tracks' list sorted only when a note lands out of order; a turn list only built when a turn falls inside; the voice's note pressed in place, not from a copy. A press went from 2.07 ms to 1.42 ms (each layer's: note 51, place 51, filters 142, corners 171, insert 13); the rest is the interpreter's work in double (the S3 has no double FPU), the next thing to move.

The tables by heat: built in PSRAM, then the ones D2 to D5 reads moved into internal RAM while 24 KB of it stays free: 16 KB of them, against the 10 KB the build order left there before (the small tables of the top levels, which only the highest notes read). The voice under drawing 480 µs (529 before), alone with 8 notes 553 (571). Internal RAM: 24 KB free at idle, 18 KB with 8 notes held (a few vectors past the arena's 2 KB grow once), 14.6 KB the least. `place::keep` is the knob: less of it, more tables in and less room left.
