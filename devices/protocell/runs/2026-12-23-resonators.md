# 2026-12-23: the four resonators' cost, and the pins overrunning the sound

Sebastian's board, `main` of the day after #185 (the commit wasn't noted). Its console's output, condensed.

## Seven keys held by the pins

`load`, the instrument not in the output: engines 1327 us of 1333 on average (2869 at worst), 322 underruns in the report's 4.6 s, 16108 stalls since the start.
Seven keys held and 0 notes sounding, which only a resonator gives.
Without a hand on them the same keys cost 624 to 1052 us (below); a hand that damps or bows made each mode dearer (inferred from the code, not measured).

## `learn all`

Every pin rested within 0.02 to 0.03 %, at 6798 to 9184 counts; none was disturbed.

## `probe seeds`

| Instrument | Keys | mean us | worst us | load % | underruns | fit | mean us on 2026-12-22 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| silence | 0 | 190 | 319 | 14.3 | 0 | | 70 |
| ensemble_keys | 8 | 1422 | 1838 | 106.7 | 192 | 3 | 1086 |
| synthbass | 8 | 653 | 958 | 49.0 | 0 | 8 | 459 |
| synthlead | 8 | 849 | 1132 | 63.7 | 0 | 5 | 596 |
| synthpad | 8 | 778 | 1082 | 58.4 | 0 | 6 | 549 |
| synthstab | 8 | 748 | 1076 | 56.1 | 0 | 6 | 555 |
| clarinet | 8 | 655 | 806 | 49.1 | 0 | 8 | 458 |
| ensemble_kit | 3 | 608 | 927 | 45.6 | 0 | 3 | 437 |
| drumkit | 6 | 890 | 1258 | 66.8 | 0 | 4 | 684 |
| kalimba | 8 | 828 | 971 | 62.1 | 0 | 5 | |
| bowls | 8 | 879 | 1069 | 65.9 | 0 | 5 | |
| pipes | 8 | 624 | 877 | 46.8 | 0 | 8 | |
| metal | 7 | 1052 | 1554 | 78.9 | 54 | 3 | |

- **A resonator's mode** cost about 46 cycles a frame (bowls: 56 modes in 689 us), for some ten products and sums: its state was read and written back every frame. It is computed in blocks since.
- **Everything is dearer than on 2026-12-22**: 120 us at rest, and each instrument a fifth more on top. At rest it is four parts where there was one, each rendered and mixed though silent; that is left out since. The rest isn't explained: less internal RAM left for an instrument's tables and delay lines, beside a second instrument on channel 10, would do it (a guess). `instrument` and `mem` would tell.
