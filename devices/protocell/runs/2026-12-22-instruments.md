# 2026-12-22, later: instruments, slots and touch

Sebastian's board again, `main` with pull request #153 in it (the commit wasn't noted). Its console's output, condensed.

- **An instrument sent from cell-universe works.**
- **Switching programs didn't**: every row of `probe seeds` sounded the same, and the probe took far longer than the 31 s it announces.
  Its rows for `synthbass` to `drumkit` are within 1 us of each other with 8 keys held, drum kits of 3 and 6 drums among them, so one instrument played throughout: they measure nothing and aren't kept here.
  Read from the code, not seen on the board: each load made a task with 16 KB of stack, and with internal RAM filled by the instrument's tables there was no such block left, so the console waited its 30 s and went on. The loader's task is made once at the start since.
- **Building took seconds.** Worked out from the code: the reverb's energy was measured by simulating 7.5 s of it, twice an instrument and once a voice; waves and noises were summed in double, which the S3 does in software. The energy is a constant and the sums are in float since; what a build takes now is for the next run to say (`instrument` prints it).

## `probe notes`

The instrument's name isn't in the output; its cost, two voices a key and a room each, is `ensemble_keys`'s, program 0.

| Keys | mean us | worst us | load % | underruns | dearest key's start, us | fit |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | 89 | 206 | 6.7 | 0 | | |
| 1 | 526 | 627 | 39.5 | 0 | 2118 | 1 |
| 4 | 759 | 862 | 56.9 | 0 | 2049 | 3 |
| 8 | 1081 | 1276 | 81.1 | 0 | 2166 | 4 |
| 8 and touch | 1122 | 1309 | 84.2 | 0 | | 4 |
| 12 | 1427 | 1597 | 107.1 | 180 | 2055 | 5 |
| 16 | 1754 | 1925 | 131.6 | 561 | 2141 | 5 |
| 20 | 2072 | 2258 | 155.4 | 817 | 2939 | 5 |
| 24 | 2405 | 2689 | 180.4 | 1014 | 2258 | 5 |
| 32 | 3046 | 3420 | 228.5 | 1272 | 2314 | 6 |

A key costs about 80 us a block (6 % of the core, 3 % a voice, near the bench's 2.8 %), the two rooms and the voices' own work about 360 us (27 %).
Eight keys play; twelve, the default of `keys` until then, are more than the core has.
A key's start takes a block and a half.

## Touch

| Pin | At rest | Wandering | Highest touched |
| --- | --- | --- | --- |
| 7 | 14432 | 8 | 94464 (+554 %) |
| 8 | 14556 | 8 | 69812 (+379 %) |
| 9 | 14161 | 11 | 87503 (+517 %) |
| 10 | 15209 | 14 | 113356 (+645 %) |
| 11 | 15943 | 16 | 106863 (+570 %) |
| 12 | 16495 | 9 | 27148 (+64 %) |
| 13 | 16315 | 12 | 18279 (+12 %) |

Pin 7 is as good as the others: the first run's +12 % was the finger. Here 13 was the light one, and it read +786 % then.
At rest every pin is within 0.5 % of the first run; the lightest touch (+12 %) is over 100 times the wandering.
