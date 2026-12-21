# Tap-rhythm

Tap tempo's next generation: a rhythm recovered from taps, as a general part of the library (`lib/microcell_core/src/microcell/rhythm/tap_rhythm.h`, `mc::rhythm::TapRhythm`).
Vox-cell's finger drumming is its first user; anything with pads, keys or a touch surface can be the next.

## Why from first principles

Vox-cell's learner before it (`devices/voxcell/src/instrument.h`, the parts and their predictor ensemble, PRs #107 to #113, now removed) decided in the wrong order.
It fixed the tempo from the first three taps (their gaps within 12 %), laid a grid of four steps a beat on it, and only then learnt which steps were struck.
Whatever the first three taps got wrong stayed wrong: a tresillo (gaps 3, 3, 2) or a clave sets a beat of three sixteenths, swing and triplets fall between its steps, two fingers landing together never started it, and a tempo that drifted was nudged a tap at a time.

Tap-rhythm decides everything at once, again on every tap: the grid, the loop and the pattern are one hypothesis, and the hypotheses compete on one currency, bits.

## The model: the shortest description of the taps

A hypothesis is a **grid** (a step's length and phase, a swing of the off steps, a drift of the tempo), a **loop** of steps on it, and for each channel and each step of the loop **the chance of a hit there**.
Its price is minimum description length: the bits of the model plus the bits of the taps given the model.

- **Timing.** Each tap's distance from its step costs bits under a normal law whose width, the timing tolerance, is fitted. A coarse grid pays in timing; a fine one pays in empty steps to describe. A tap no step explains cheaper than describing it alone is a **stray**: priced on its own and left out of the pattern.
- **Pattern.** Each loop step of each channel is coded adaptively (Krichevsky-Trofimov): a step struck every time or never costs almost nothing after a few rounds, a step struck half the time costs a bit a round (a chance step, cells' `x?`), and every step of a longer loop costs its bits. Each channel may repeat within the loop on a period that divides it (hats every step, snare every half bar, kick over the bar).
- **Musical priors.** A beat near 120 bpm (log-normal, an octave wide); four or two steps a beat before three or six; loops of 8 or 16 steps first, then 32, 4, 12, 24, then 1, 2, 6, then 3, 5, 7 and the odd others. Swing and drift each cost their bits.
- **Evidence.** Against all of it stands the null, the taps anywhere in the window. The bits the best hypothesis saves over the null, less the choice among the grids tried, are the evidence that the taps are a rhythm at all; past `lockBits` (10 by default) the model is locked.

The clock is recovered on every tap: the window's taps unwrapped onto steps from the newest back by a small phase-locked loop, then the grid fitted by weighted least squares, recent taps weighing more (a half-life of 8 s), a drift fitted where it pays.
Grids to try come from the gaps between taps, each divided by 1 to 12, voted into a log histogram: its 12 strongest peaks, each fitted straight, swung, drifting and both.

The host asks when steps fall (`timeOf`, `stepAt`), how likely each channel's hit is at a step (`chance`, `wanted`), and whether the player has stopped (`missed`: the first step the model was sure of that no tap came to, passed three sigmas late).
From there it plays the loop on, or from a step it is surer of on time; a tap takes the loop back.

## Its representation is cells

`describe()` writes the model as cells text, which compiles in cells as it is (checked at cells @ 2ff0bc5):

```
&tempo step=110bpm
&bar from bar &tempo
&c0 step=8n 0 ~ ~ ~ 0 0 ~ ~
&c1 step=8n euclid(2, 8, 2)
&c2 step=8n 0 0 0 0 0 0 0 0
```

Swing is cells' `swing=16n:.62` on the bar, triplets are `step=8t`, a chance step is `0?.3`, and a channel the same as a `euclid(k, n, r)` is written so (Bjorklund's algorithm lifted from cells, so the rotations agree).
Chance steps are the model's own (the pattern code prices them); euclid() is only how a plain pattern is written, not yet a cheaper code for one (a possible refinement: a euclid's three numbers in place of its steps' bits).

## Measured

`devices/voxcell/tools/tap_bench.cpp` plays twelve scripted takes to vox-cell's instrument as the device runs it (fingers landing, held 50 ms, lifting; TapRhythm inside; a part stopped plays on as a rhythm cluster, the field held still so its cells stay where it was played) and to TapRhythm bare behind the smallest host, and stops the player after every tap in turn.
What each plays on over the next two loops (4 to 8 s) is scored against the pattern as written: F1 with hits matched within 60 ms on their channel.
"Lock" is the tap from which every later stop plays on right (F1 at least 0.9; -1 never); "F1 mean" is over every stop after two loops.

| take | what | lock (vox-cell / bare) | F1 at the end | F1 mean | bpm found |
|---|---|---|---|---|---|
| floor | four on the floor, 120 bpm | 7 / 7 | 1.00 / 1.00 | 0.71 / 0.71 | 120.0 / 120.0 |
| heart | a slow beat, 60 bpm | 7 / 6 | 1.00 / 1.00 | 0.50 / 0.62 | 60.1 / 60.1 |
| lubdub | lub-dub, 16ths at 120 | 8 / 7 | 1.00 / 1.00 | 0.33 / 0.67 | 120.5 / 120.4 |
| tresillo | 3-3-2, 16ths at 100 | 9 / 8 | 1.00 / 1.00 | 0.90 / 1.00 | 100.2 / 100.2 |
| clave | son clave, 16ths at 100 | 12 / 12 | 1.00 / 1.00 | 0.90 / 0.90 | 100.2 / 100.2 |
| rock | kick, snare, hats, 8ths at 110 | 22 / 22 | 1.00 / 1.00 | 0.99 / 1.00 | 110.3 / 110.3 |
| shuffle | 12/8 shuffle, 90 bpm | 25 / 25 | 1.00 / 1.00 | 0.99 / 1.00 | 90.1 / 90.1 |
| swing | swung 16ths (.62), 120 | 17 / 12 | 1.00 / 1.00 | 1.00 / 1.00 | 120.2 / 120.2 |
| drift | 100 to 112 bpm | 44 / 44 | 1.00 / 1.00 | 0.73 / 0.76 | 111.5 / 111.4 |
| sloppy | rock beat, 22 ms loose, 6 % dropped, strays | -1 / 23 | 0.90 / 1.00 | 0.96 / 0.99 | 110.1 / 110.1 |
| five | 5/8, kick on 1 and 4 | 23 / 23 | 1.00 / 1.00 | 0.97 / 0.97 | 100.2 / 100.2 |
| offone | son clave begun on its third hit | 12 / 10 | 1.00 / 1.00 | 0.90 / 1.00 | 100.2 / 100.1 |

Both play every take on at the end (vox-cell 0.90 on the sloppy take, its hits at 22 ms near the edge of a part's timing; run 2026-12-21, the same at main @ bebc811 and with rhythm clusters).
Vox-cell starts its drums at 12 bits rather than 10, so it locks a tap or so later on the sparse takes; on the sloppy one a part stopping mid-bar is sometimes frozen a step early, which a bare model never is.
The learner it replaced (a predictor ensemble per part, started by three even taps) played two of the twelve on (#123's bench; that bench also renumbered fingers as one lifted, which read as drags and cost it some takes).

Random taps (gaps of 100 to 1000 ms, 50 runs of 60) lock it 1 % of the time on one channel and never on three; `lockBits` 12 brings that to 0.3 % (the bench prints both, with the taps a steady beat needs).
A fit costs 0.5 ms a tap on average on a desktop core and 1.6 ms at worst (64 taps in the window); not yet measured on an S3, where tens of times that is likely, on core 0, once a tap.

## Considered and not taken

- **A small neural network or sequence model over the bit stream** learns what it was trained on and says nothing it can be asked about; MDL's model is the musical object itself (a tempo, a loop, chance steps), costs no training data, and its tolerance and confidence are in its own units.
- **Autocorrelation or a comb filter alone** finds a period but not a phase, a swing, a stray or which period is the musical one; it is kept as the cheap first pass (the gap histogram) that proposes grids.
- **A PLL alone** follows a beat it is given but cannot find a loop; it is kept for the unwrapping.

## Next

1. Measured on the S3: a fit's worst time with a full window.
2. The cells text sent where it is wanted: saved with a scene, shown, or played by the cells interpreter as the loop itself.
