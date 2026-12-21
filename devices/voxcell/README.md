# vox-cell

An ambient synth on the **Guition ESP32-4848S040C_I**: a 4-inch 480 × 480 IPS panel with capacitive touch on an ESP32-S3. The calm end of the family: shimmering pads, a minimal beat, playful touch, and the coloured Game of Life from cell-overview behind it. It boots into the **instrument** (below), with the device's icon growing on the ground from its middle under the title **Vox-Cell** and "a microcell" (1.5 s), held still; from 2.6 s the dream rises under it and the icon and title fade by 3.6 s (a touch ends it at once). The field starts empty: nothing of the boot is a cell that sounds; the board's **hardware and capabilities test** (`src/hardware_test.h`, on `mc::hwtest`) is its other mode.

The board: an ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB octal PSRAM), an ST7701S panel on a 16-bit RGB bus (set up over 3-wire SPI), a GT911 touch controller (five fingers; its INT and RST are not wired, so it is polled), a microSD slot (SPI), an NS4168 I2S amplifier on a speaker plug, an IP5306 battery charger, and a CH340C serial bridge on the USB-C. The S3's own USB pins carry the touch bus and a colour line, so there is **no USB MIDI or USB audio** on this board. Pins in `src/board_4848.h`, from the vendor's schematic as the [4848S040 lab](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab) reads it (docs/02-pinout.md @ a5be6af). First run on Sebastian's unit 2026-12-18/19: chip, display (16 MHz), backlight, touch, sound (through a CJMCU-1334 on H1), frames, steady sound and Wi-Fi pass.

## The connectors on the back

Seen from the back with the cover off, USB-C on the left and the BAT plug on the right (the vendor's schematic p2 and the lab's back photo, [esp32-4848s040-lab](https://github.com/Figment-Sieve-Industries/esp32-4848s040-lab) docs/vendor/schematic-2.png and docs/images/esp32-4848S040C-back.jpg; H1 confirmed by Sebastian's DAC playing, 2026-12-19).

| Name | Where | Pins | Notes |
|---|---|---|---|
| H1, 2 × 4, 2.54 mm | lower right, beside BAT | see below | Made for the relay board. IO1, IO2 and IO40 are the I2S lines when links R25-R27 are fitted (the default); with R21-R23 they go to the amplifier instead. RXD and TXD are UART0, shared with the CH340 and P1. |
| P1, 4-pin 1.25 mm | right edge, upper | 1 VIN (5 V), 2 TXD, 3 RXD, 4 GND | With USB plugged in, 5 V is fed back onto pin 1. |
| P6 BAT, 2-pin 1.25 mm | right edge, lower | B+, B- | A 1S Li-ion with its own protection. |
| P7 Speak, 2-pin 1.25 mm | left edge, between the microSD slot and USB-C, beside the NS4168 (U4) | the amplifier's bridged output | Silent unless R21-R23 are fitted. Never ground either side. |

**H1**, pin 1 top left (the dot); the right column is labelled GND, RXD, TXD, 5V on the board, the left only GND:

| Left | | Right |
|---|---|---|
| 1 GND | top | 2 GND |
| 3 IO40: I2S DIN (relay1) | | 4 RXD (IO44, U0RXD) |
| 5 IO2: I2S WS / LRCLK (relay2) | | 6 TXD (IO43, U0TXD) |
| 7 IO1: I2S BCK (relay3) | bottom | 8 5V |

The links sit next to the NS4168 (U4): look which three are fitted. Bridging both sets gives the speaker and H1 at once.

### A CJMCU-1334 (UDA1334A) DAC on H1

Stereo line out, run on hardware (Sebastian, 2026-12-19):

| CJMCU-1334 | H1 |
|---|---|
| VIN | 8 (5V) |
| GND | 2 (or 1) |
| BCLK | 7 (IO1) |
| WSEL | 5 (IO2) |
| DIN | 3 (IO40) |

PLL, DEEM, SF0, SF1 and MUTE stay open (I2S, its clock from WSEL). If it stays silent or hisses, tie its SCLK to GND, as many of these boards need.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -e 4848s040 -t upload
pio device monitor              # at 115200
pio test -e native              # the bench, the instrument, the Game of Life, the GT911's bytes on the computer
g++ -std=c++17 -O2 -I src tools/render_bench.cpp -o /tmp/render_bench && /tmp/render_bench pad.wav 12   # hear the bench
```

Or from a browser: the flasher (microcell's Pages, `/flasher/`) lists vox-cell once a build is published. The CH340 resets the board into download mode by itself; if not, hold **BOOT**, tap **RST**.

## Playing

The touch control scheme Sebastian approved on 2026-12-19 ("vox-cell: touch control scheme"), built in four steps, all four in. The whole screen is a 24 × 24 field of the coloured Game of Life, and the field is the score:

- **A cell's colour is its note**: a degree of the scale (pentatonic minor on D), drawn on the family's pitch wheel (`mc::color::note`). Its row band is its register (four bands of six rows, D2 to D5, low at the bottom), its column its place left to right, its age how bright it sounds.
- **The field starts empty**; the first touch plants the first seed. A cell grows from nothing when it is born and shrinks away when it dies, over about half a generation.
- **The cells breathe**: they swell and settle with the breath (six generations), with a quick lift on its first, the field's edge a little behind its middle.
- **Touch shows**: a ring under each finger in the colour it paints (larger as a held finger presses; white in a hand's gesture), a ripple where a tap lands.
- **Hints**, on the top line: each gesture the field recognises, named as it plays out (1.4 s) by its gesture and its effect ("Double Tap - Spawn"); while nothing touches for 12 s and the field is empty, a ghost hand showing the gestures one by one with the same names, the corners last, each saying what it holds, "Touch to Play" between them; the line sits on a dark pill so it reads over the dream; while a corner is open, the name of the item under the finger, or what the corner holds. The corners' items are icons: the moods' (flower, waves, maze, drops, coral), each scale on the pitch wheel in its colours, kept scenes as small fields.
- **Rest**: left alone for 90 s (no touch, no MIDI note in), the device winds down to its idle state: the field dissolves over three breaths (as an exhale, slower, thawed first) and the drum loops fade over 12 s and are let go. A touch wakes it: what is left of the field stays, the loops left play at full level again.
- **The dream** (lib `microcell/screen/dream.h`): while nobody plays (from the boot, and 12 s after the last touch once the field is empty), the empty ground is an endless zoom into a field of coloured tiles, 6 a side, each filled with a pattern of its own (checks, stripes, nested squares, diagonals, scattered dots, a gradient, a cross), in muted colours slowly turning round the wheel: as a tile grows to fill the screen its pattern's tiles dissolve out of its colour one by one (a ripple from its middle and a scatter, each swinging round the colour wheel on the way), and the zoom goes on into one of them, 16 s a level. A touch slows it to a stop at the depth it reached and lets it sink back into the ground; idle again, it goes on from there. It is never the field's cells, so nothing in it looks as if it should sound. Drawn whole at 30 frames a second at most, only while it moves or fades. Watch: project files `voxcell/dream/`.
- **The screen** is three layers: the ground (dots drifting on a slow wave, the drums' waves running over them), the field (the cells as glowing squares) and the overlay (corner rings, finger and tap rings, the ghost hand, the hint). They are composed per 40 px tile in a sprite in internal RAM and pushed whole, only the tiles whose cells or shapes changed, so nothing tears or is left behind.
- **Each generation** (0.9 s, six to a 5.4 s breath) the living cells are counted into notes (a degree in a band); the twelve heaviest get the pad's voices, each gliding to its note's level (from its cell count), filter (young cells brighter) and pan.
- **Tap** (seed): plants five to seven cells around the finger in the colour of the nearest living cell (or the next of the scale on an empty spot), and sounds at once.
- **Drag** (draw, hurry): paints the cells the finger crosses in one colour; a fast stroke sparkles (opens the filters for a second) and hurries the generations (up to 1.8 times as fast), which slow back over a few seconds.

- **Double tap** (spawn): a glider, heading away from the field's centre: a melody walking through the scale. The second tap may land up to 0.45 s after the first lifted, 64 px from it, and slide 20 px.
- **What a gesture did** shows on the ground for 1.4 s, from where it happened, in a pattern and colour of its own: a glider green diagonal stripes running out, a brush an amber disc under the finger, the rate cyan rings, the key violet spokes turning, an exhale a pale wave sweeping the way the hand went, a clear a red ring closing in on the hand, freeze an ice-blue grid (thaw a warm one). a tap a small ripple, tapping a beat a checkered ripple, a quadrant muted its grid fading (unmuted, swelling in). Each gesture has a name and its effect's: Tap - Seed, Drag - Draw, Hold - Paint, Double Tap - Spawn, Spread - Tempo, Twist - Key, Swipe - Exhale, Double Swipe - Clear, Palm - Freeze (and Thaw), Tap a Beat - Drums, Hold - Mute (and Unmute) while drumming.
- **Hold** (still for 0.3 s; paint): a living brush; the cells under the finger stay alive, its note swells and opens the harder it presses (the GT911's contact size against its first; the range is a guess until read on the board). Moved up or down while held, it paints a scale step higher or lower a cell of travel.
- **Two fingers**: spread apart (spread: tempo, bend), the generations slow (0.25 to 4 s) and every pitch bends with the span (2 semitones a doubling, 3 at most), springing back past rest and home within a second once they lift; turned (twist: key), the field transposes, 30 degrees a fifth (the colours follow).
- **Three or more fingers swiped** 80 px (swipe: exhale): every cell gone over one breath (six generations), the ground's wave sweeping the way the hand went. A second swipe within 1.5 s (double swipe: clear) empties the field at once.
- **Four fingers or more held still for 1.2 s** (palm: freeze, thaw): the field freezes, its chord held as a drone; again to let it live.

Once a second finger lands, the contact is a gesture of the hand until every finger lifts: no taps, strokes or holds.

**The corners** (step 3): a finger held 1 s in a corner opens its ring (the corner swells under it as it rests, full when the ring opens), which slides out of the corner (0.22 s, and back in as it closes), circles drawn over the field (which lives on beneath, at half light): buttons, and knobs. A knob is grabbed by a finger resting on it 0.15 s (so crossing it on the way elsewhere leaves it be) and turns with the finger's angle round its middle, 300 degrees end to end, until the finger lifts, wherever it goes; its value is a bright arc ending in a white dot. Lifting on a button picks it. After a lift the ring stays out 1.2 s: land on a knob again and it turns at once, on a button and lift to pick it, anywhere else and the ring goes in (that touch never reaches the field). A quick touch in a corner still reaches the field as a tap. The screen's shapes speak one language: the field's cells are squares, the overlay's controls circles, the ground a grid of dots.

| Corner | Ring |
| --- | --- |
| Top left | The voice: six knobs round the corner, three near and three further, each with its icon: **bloom**, **air**, **glow**, **weight**, **grit** (the voice's macros) and **life** (how far the field moves them). On a macro's knob the small grey dot outside is your setting and the bright arc what plays: the field pulls it (`src/living.h`): bloom by the population, air by the living cells' mean age, glow by the births, weight by the life in the lowest band, grit by the churn, each followed over a breath, bloom and glow swinging a little with it. Kept in Preferences as `macros` when the ring closes. Beyond the knobs, the moods as small buttons: a rule and its sound. **garden** (B3/S23, Conway's: drones, pulses, melodies; glass grains), **tide** (B36/S23, HighLife: replicators, longer echoes, more shimmer), **moss** (B3/S12345, a maze: deep held drones, few bell grains; as it settles still, a hold there digs round the finger and a spawn blasts a 7 x 7 hole for its glider), **rain** (B2/S, Seeds: no pad, bells high and plucks low, no pulse), **coral** (B35678/S5678, Diamoeba: swelling chords) |
| Top right | The scale on the outer arc: pentatonic minor (the default) or major, dorian, lydian, whole tone; each cell keeps its degree. Inside it, the drums' five knobs: **drums** (their level), **tone** (an octave down to an octave up), **decay** (shorter to longer), **snap** (the noise's share and brightness), **evolve** (how freely the learnt loops vary; below). Kept in Preferences as `drums` |
| Bottom left | Three knobs, vol, light and speed (light runs from `BL_FLOOR` up, speed from 4 s to 0.25 s a generation), test (the hardware test), midi (MIDI on H1 on or off, below) |
| Bottom right | Eight scenes in Preferences (`scene0`..`scene7`: the cells, mood, scale, key and rate): lift on a slot to load it; rest on it 1.5 s (a ring fills round it) to keep the field there |

Mood, scale, volume, light (`bright`, percent) and MIDI are kept across restarts. If the sound can't start, the field's bottom line says why.

**Births, shimmer and the breath** (step 4):

- **The voice**: over the pads, the loudest notes (four by default) are played by a cells instrument, [`voice/vox.cells`](voice/vox.cells), read from its bytecode by microcell's cells library at the pads' 24 kHz: a body (a saw), a sub an octave down and a triangle glass an octave up, each a layer pressed for the note. Its pad voice fades out as the voice takes the note, and costs nothing while silent. The macros reach the whole sound, each at its default as it was before they did (`src/engine.h`): **bloom** (the body's filter and attack; the pads' filters opened or closed), **air** (the reverb's length and wet around the mood's), **glow** (the glass louder and brighter, the pads' saws spread wider, the reverb's octave-up shimmer, the grains louder), **weight** (the sub's share; the pads tilted to their low notes) and **grit** (the body's resonance driven into a soft clip; the pads' filters resonant). Listen: project files `voxcell/macros/`; `tools/play_session.cpp` takes the five as a fourth argument. `tools/voice.sh` writes `src/voice_cells.h` from it with yggi/cells at microcell's pin; CI checks it is current. Edit `vox.cells` (Cell studio plays it as it is), run `tools/voice.sh`, build.
- **Finger drums** (rhythm: drums; `src/perc.h`, learnt by tap-rhythm, [docs/tap-rhythm.md](../../docs/tap-rhythm.md)): every tap on the field is also heard as rhythm, on a channel for where it lands (taps within 120 px of each other share one; fingers struck together count too). Once the taps are evidently a rhythm rather than taps at random (the shortest description of them as a grid and a loop saves 12 bits over taps anywhere: a steady beat after about six taps, a pattern after a bar or two, random taps 0.3 % of the time), drumming starts: the cells those taps seeded are taken back, the tap sounds, and the field's generation becomes the rhythm's beat (two beats under 250 ms). From then every finger landing is a hit, no seed, and the rhythm follows the tempo, its swing and its drift. A drag or two bars without a hit end it; a finger held still (450 ms) while drumming mutes its quadrant's loops, held again unmutes them (no hit, no paint). A hit sounds the four corners' drums as vectors, blended by where it lands: a kick bottom left, a snare bottom right, a metal hat top left, the mood's body (in the colour under the finger) top right, the middle a mix of all four. Hits within 120 px of each other are a part, and how the part is played shapes it: slow and steady makes it heavy (lower, longer, a deeper drop, a kick's MIDI note), fast and varied light (shorter, brighter, quieter, a hat's note). **Loops**: the rhythm keeps one model of everything played: a step grid, a loop length (powers of two cheapest, 4 to 32 steps), and for each part a chance per step. A step the model is surest of (0.92) a part plays on time, ahead of you: your hit within 80 ms after it is that hit (counted, not sounded twice), so a steady pattern you stop goes on without a gap. The moment you stop a part, wherever that is (a step it was sure of passes its timing tolerance without your hit), it plays on from that very step as a loop: its chances at that moment, on the grid as it was, kept on the rhythm's grid while you play on elsewhere. Playing in a part again takes it back. With evolve up, each step plays as likely as it is strong, now and then lends some of itself to a neighbour, and the loop slowly fades; heavy parts stay as played. The field plays along: births ghost soft hits between a light part's steps, its churn makes the loops lend more, a busy field accents them. Each mood has its kit over the corners: tide longer and lower, moss short and muffled, rain short and bright, coral long. A swipe (exhale) halves every loop; a double swipe clears them with the field. Each hit sends circular waves over the ground in its corner's colour; where waves meet they add up, crest on crest brighter, crest on trough dark. Hits go out on MIDI channel 2 (General MIDI drum notes; the body's own pitch top right).
- **The field drums along** (`src/perc.h`): an unseen sweep passes the 24 columns twice a breath. Where a cell was born since it last passed (above the lowest band), it strikes once: the mood's kit gives the middle bands' body and the top band's (garden wood and glass, tide a tine and a shaker, moss felt and wood, rain glass, coral a bell and glass), at the cell's note, panned by its column, and a faint wave runs out from the cell. On columns 0, 6, 12 and 18 the lowest band thumps while it lives there (or anywhere once it holds more than 12 cells): four soft beats a sweep. The bodies are modal (two or three decaying partials behind a 1.5 ms mallet; glass and the shaker a breath of noise), named as cells' resonators are. Strikes go out on MIDI channel 2. `perc 0` on the serial console turns it off (prefs `perc`).
- **The ground breathes too**: a faint dot in each empty cell, its light drifting in a slow wave across the field (24 s a lap), with the drums' waves running over it.
- **Every birth rings**: the cells the rule gives birth to each play a short grain an octave over their pad note (two sines, one modulating the other: glass, a bell, or a pluck in the lower two bands of rain), at most eight a generation (chosen at random, the rest dropped), spread over its first two thirds; a crowd of births rings softer each. Twelve grains sound at once at most; a new one takes the quietest's place.
- **The reverb shimmers**: a share of its feedback comes back an octave up (a two-tap pitch shifter on the delay lines' common part, mixed at equal power, high- and low-passed so nothing low or steady goes round again), so the tails rise as they fade; how much is the mood's.
- **The breath's first generation thumps**: a soft low sine (the key's root an octave under the lowest band), falling an octave into its pitch, as loud as the field is busy (silent under 24 cells, full at 164).

**MIDI** (the bottom-left ring's midi): UART0 runs at 31250 baud on H1's RXD (pin 4) and TXD (pin 6), so the serial console is silent until midi is picked again. In: a note on (any channel) plants a seed in its colour (the scale's nearest degree) and register (its octave over D2; beyond the bands, the nearest), at a random column; CC 1 sets the rate (0 the slowest, 4 s a generation, to 127 the fastest, 0.25 s; the default sits near 68). Out: each grain as a note on channel 1, 180 ms long, when it rings. Wiring needs a MIDI board for 3.3 V logic (its opto's output pulled up to 3.3 V: the S3's pins are not 5 V tolerant; H1 has 5 V but no 3.3 V). Not yet run on the board: RXD is also driven by the CH340's TX, so MIDI in may only work with the USB-C unplugged from a computer (read from the schematic, not tried).

`src/instrument.h` (the field, the gestures, the scoring and voice allocation, births and the breath, MIDI in, moods, scales, scenes), `src/rings.h` (the corners), `src/engine.h` (the targets played by the pad, the grains and the reverb), `src/grains.h` (the grains and the thump), `src/look.h` (the colours) are pure; `src/play.h` hosts them on the board. `tools/play_session.cpp` plays a scripted minute (touches, then MIDI notes and CC 1) on the computer to a WAV, with frames of the field (three are `screenshots/`, the homepage's gallery), in a mood by name:

```bash
g++ -std=c++17 -O2 -I src -I ../../lib/microcell_core/src tools/play_session.cpp -o /tmp/play_session && /tmp/play_session /tmp rain
```

Serial (115200): a console (microcell's realtime backbone, `lib/.../rt/`; `help` lists every command). Opening the port resets the board (the CH340's lines), so keep one session open.

- **Settings**: `vol N` (0-100, kept), `voice N` (0-8, kept as `voice`: how many of the loudest notes the voice plays; 0 the pads alone), `notes N` / `notes kept` (the same for now, not kept), `perc 0` / `perc 1` (the field's own percussion, kept), `test` restarts into the hardware test (as the bottom-left ring's test does). The test's header's left plays again.
- **Load**: `load` prints, since the last `load`, the sound task's blocks against the 1333 µs each may take (mean, worst and what the loop was doing then, blocks over, underruns) section by section: `control` (the loop's hand-offs), `notes` (a voice note pressed or let go, one at a time), `pads`, `grains`, `perc`, `voice` and inside it `v.turn` (its knobs) and each layer (`v.body`, `v.sub`, `v.glass`), `upsample`, `reverb`, `pcm`, and `wait` (blocked on I2S: the slack); then the loop's turn (`touch`, `field`, `draw`), the governor, the parts, the voice's notes and memory.
- **Parts**: `parts` lists the optional parts, `off NAME..`, `on NAME..`, `only NAME..`, `baseline` (all off). `scan` (the panel's DMA from PSRAM; off: a 2 MHz pixel clock), `draw`, `touch`, `field` (the generations and what they ring), and the engine's `pads`, `reverb`, `voice`, `grains`, `drums`. Not kept. `scan MHZ` / `scan kept` sets the pixel clock for now.
- **Fixture**: `fix N` (1-12) holds N steady notes of D minor's pentatonic and a grain and a strike every 250 ms, the field's own sound held back; `fix 0` gives the field back. The same load every time.
- **The governor** (`gov`): every quarter of a second it reads the sound's load; late (an underrun) or over 90% it sheds a step, one each window while it is late: the voice's tails, the grains' pool to 8, the voice's notes down to two (the rest on the pads), the grains to 4, every other strike, then the voice's last notes; it gives them back one by one once the load plus what the step cost stays under 70%. `gov hold` / `gov auto`, `gov shed`, `gov restore`, `gov reset` (all back). While it sheds, or the sound broke up in the last two seconds, the screen says so at its foot ("sound eased", amber; "sound late", red).
- **Stalls and memory**: `load` also gives the worst block section by section (its biggest sections, its time in none of them, the allocations core 1 made in it) and the memory in a line; `stalls` lists the sound's last eight blocks of 4 ms or more (and the loop's of 100 ms or more) the same way; `mem` the heaps (free, the least free since the start, the largest block and how fragmented), what each core allocated, let go and kept since the last `mem` and its time in the heap's calls (every malloc is counted: `-Wl,--wrap=malloc...` in platformio.ini, `MC_RT_COUNT_ALLOCATIONS` in main.cpp), and the tasks' stacks at their lowest.
- **The arena**: the voice's notes allocate from a 14 KB arena of internal RAM reserved at boot (lib `rt/arena.h`, installed for the sound task after the voice's set-up): a press's heap time a third of what it was, the worst press 2.7 ms (4.0 without). `arena off` / `arena on` switches it for a measurement; `mem` says what it holds, refused and split.
- **Probes**: `probes` lists the measurement plans, `probe PLAN [SETTLE_MS MEASURE_MS]` runs one (the governor held, the fixture on), each step a line of commands, each measured span a row, a table at the end with each row's change from the first: `parts` (each part alone, then added up to the whole device), `voices` (the voice alone, 0 to 8 notes), `scan` (the pixel clock 2 to 16 MHz, then drawing), `governor` (it on its own through an overload), `memory` (the field and 12 notes in turn, five times: whether internal RAM comes back). `measure [MS]` measures one span as things are.

The first probes (2026-12-21, this unit, pixel clock 16 MHz; fixture 4 notes, µs of a 1333 µs block): the sound's core (upsampler, samples, task) 86, the reverb 90, the voice 343 (with the screen idle: about 120 once a note sounds, then 55 a note), the grains 297 (a full pool: twelve 9-second glass tails), the drums 60; all of the sound 884, then the field +7, touch +45, the panel's scan +63 and drawing +143 (the voice 343 to 534: its tables are in PSRAM, which the scan and drawing keep busy; the reverb, in internal RAM, doesn't move). A voice note pressed costs 1.5 to 3.7 ms (cells' Synth::press), more than a block: eight at once (a chord, a key) stalled the sound 12 ms and broke it up, so the engine presses one every 4 blocks.

The stall and the memory (2026-12-21): the 9.5 ms stall was the voice letting go of a chord at once (a release costs about 1.1 ms and 50 allocations; eight in one block, 9 to 10.6 ms), so releases go one a block too (presses one each 4 blocks); the worst blocks left are a single press, about 4 ms. Rendering allocates nothing; a press makes about 60 allocations, a release about 45, at about 8 µs a call on core 1 (0.7 to 0.9 ms an event, a third of a press). The internal RAM that went (45 to 36 KB) is no leak: a held note keeps about 1.1 KB (its three layers), given back as it ends (eight pressed: +8.6 KB, let go: +0), and five cycles of 12 notes and the field settle at the same 37 KB; neither core keeps anything over 90 s idle. The internal heap is about half fragmented (its largest block 19 to 24 KB of 40 to 48 KB free), and the voice's tables get 11 to 13 KB of it, the other 40 to 43 KB in PSRAM, depending on how the boot left it.


## The test

Two columns of checks; a tap opens one, the header's left goes back, **Report** shows every line (also sent to the serial port). Checks you judge have **Pass** and **Fail**; every check has **Skip**.

- **Chip**: the S3, 16 MB flash, 8 MB PSRAM, internal RAM free.
- **Display** (yours): colour bars (white, yellow, cyan, green, magenta, red, blue, black: a red and blue swap or a byte swap shows here), gradients, a grid. **Clock** steps the pixel clock (8, 12, 16 MHz) and restarts; flicker or drift says it is too high.
- **Backlight** (yours): **Frequency** steps the PWM on the driver's EN (20 kHz down to 250 Hz, kept in prefs `blhz`; 1 kHz by default); a finger held on the panel dims it, letting go sets it full and says the duty. At 20 kHz the driver cut out below 838 of 1023; at 1 kHz it dims evenly down to about 166.
- **Touch**: rings follow up to five fingers; passes at three at once.
- **Sound out** (yours): eight pad voices with the reverb at 48 kHz over I2S. **Side** plays both, left only or right only: the NS4168 plays the right side; a DAC on H1 plays both. A drag sets the volume.
- **Synth budget**: a pad voice and the reverb timed on core 1; passes when 12 voices and the reverb fit half a core.
- **Cells note**: the seed's heaviest instruments (`src/cells_instruments.h`: ensemble_kit, synthstab, clarinet, written by `tools/cells_instruments.py` from cells' native vectors at microcell's pin) read from their bytecode and played by microcell's cells library (`lib/microcell_core/src/microcell/cells/`, in float), each timed on core 1 with one key and with eight on its voice; passes when 24 notes of the heaviest fit half a core. `tools/cells_vectors/run.sh` proves the library against cells' own renders (bit-exact in double). `src/cells_note.h`, the first spike of it, stays with `tools/cells_golden/run.sh`, its proof (-92 dB).
- **Frames**: a full frame timed, then the Game of Life (32 × 20 cells of 15 pixels, fading in and out, only changed cells drawn); passes at 30 frames a second. A finger drops cells.
- **Steady sound**: 12 voices playing for 10 s while the lower screen is redrawn in full every loop; **+ Flash** adds flash writes, **+ Wi-Fi** a scan. Passes with no underrun (a DMA buffer sent as silence).
- **microSD**: 256 KB written and read back, timed (skipped without a card).
- **MIDI on H1**: **Start** puts UART0 at 31250 baud (the serial report pauses until **Stop**) and sends a note every half second; a wire from TXD to RXD loops it back, a keyboard on a 3.3 V MIDI board's input shows what it sends.
- **Wi-Fi**: a scan, then the radio off.

Serial commands (115200): `report`, `pclk N` (6 to 20 MHz, kept, restarts).

## How it is built

- **The panel**: `src/display_4848.h` sets the ST7701S up over 3-wire SPI (the list lifted from LovyanGFX 1.2.7's `Panel_ST7701_guition_esp32_4848S040`), then runs the RGB bus with ESP-IDF's `esp_lcd` from one frame in PSRAM through two 10-line **bounce buffers** in internal RAM; the lab found the picture flickers without them whenever the CPU draws. LovyanGFX draws straight into that frame.
- **Cores**: the audio task alone on core 1 at a high priority; the loop, the panel's bounce buffers, touch and Wi-Fi on core 0.
- **Sound**: `mc::out::AudioI2s` (`lib/.../out/audio_i2s.h`), stereo 16-bit at 48 kHz, 64-frame blocks, eight queued (about 10 ms), underruns counted.
- **Touch**: `mc::in::Gt911` (`lib/.../in/gt911.h`), polled each loop.
- **The bench** (`src/bench.h`): a pad voice (three band-limited saws, a state-variable low-pass, a slow envelope) and a stereo reverb (four delay lines in a Hadamard mix, two all-passes a side), float. It is for measuring; the instrument's engine is to come.
- **The Game of Life** (`src/life.h`): cell-overview's rule (a newborn takes its parents' majority colour) and palette.
