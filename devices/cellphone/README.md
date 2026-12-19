# cell-phone

The groove phone on a classic **Cheap Yellow Display** (ESP32-2432S028R): a retrofuturistic 8-bit pseudo-smartphone whose apps are sound toys on the chip synth, each playing on in the background so switching between them builds a groove. The plan: [docs/cell-phone.md](../../docs/cell-phone.md), tracked in [#42](https://github.com/yggi/microcell/issues/42). In code the device is `cellphone` (its working name was `pocketcell`).

Its look: an NES as the operating system of a 90s feature phone, in neon blocks on black. The whole screen is drawn by the **picture chip** (`lib/microcell_core/src/microcell/ppu/`), an NES-like engine: 8 × 8 tiles of 2 bits, a 64-colour master palette, eight background and eight sprite palettes of four colours, two background layers and 64 sprites, rendered line by line into only the cells that changed, so there is no frame buffer and the panel gets little to redraw. Changes of screen are tile wipes; flashes are palette effects.

The board: an ESP32 (4 MB flash, no PSRAM), a 2.8" 320 × 240 SPI panel held upright, an XPT2046 resistive touch panel, a CH340 USB serial bridge (so no USB MIDI, ever), a speaker plug behind an SC8002B amplifier on the DAC's GPIO26, a microSD slot, an RGB LED, a light sensor; an antenna (a wire) on GPIO27 if you add one. Pins in `src/board_cyd.h`.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -e cyd -t upload
pio device monitor              # at 115200
pio test -e native              # the shell and the band on the computer
```

Or from a browser: the flasher (microcell's Pages, `/flasher/`) lists cell-phone once a build is published.

The first start (and the first after the rename) asks for the touch calibration upright: tap the centre of four crosses (a stylus or a fingernail is best). It is kept; to redo it, press **BOOT** within two seconds of starting, while the screen asks (not held through reset: that is the ROM's download mode), or type **`calibrate`** on the serial port. The panel type and SPI clock chosen under the working name are taken over.

## Using it

- **The start screen**: *CELL-PHONE*, *PUSH SCREEN TO CONTINUE*. The phone is silent from the first frame until it is pushed; then every app opens and plays.
- **The button bar**: three big hardware keys along the bottom of every screen (rounded, lit on top, a deep bevel below that sinks when pressed), each an icon and its name: *BACK* on the left, *HOME* in the middle (*FIX* while the glass is broken), and the screen's action on the right (*POWER* on home, *CALL* or *REDIAL* in the phone, *SAVE* in Options). A place with nothing to do stays black. Above it, **one line of tips** says what the screen does, a few in turn.
- **POWER** (home, right) switches the phone off: the glass mended, every sound stopped at once, and back to the start screen (silent until it is pushed again).
- **Home is the mixer**: a 3 × 3 grid, one card an app (seven apps; two places for apps to come). Each app is a track of the groove; its card flashes on its notes. **Tap** opens it, a **vertical drag** sets its level (the meter; every level starts at half). Home plays every app; **an open app plays in front**: the others step into the background in 0.2 s (a third as loud, still in time), so a change to the open app is clearly heard, and come back on the way home. On top, a **colour LCD** of the late 90s (four colours, the Siemens S25's: grey-green glass, black, red, blue dots on a pixel grid): the signal bars, the SIM, the loop's name, bar and beat, the loop's four chords (the playing one red and underlined) and the bar's sixteen steps running under them. It is home's glass: a crack in it kills lines of dots.
- **Apps close when left alone**: an app nobody touched for a minute (its card or its screen) fades out gently over eight seconds (an eased curve) and closes; apps doze one at a time, at least twelve seconds apart, never all at once (its card goes grey, *Z Z Z*, and its chip stops), so a phone nobody touches turns quiet. Touching it opens it again.
- **Every touch sounds**, minimally: a short click on the finger going down (a little brighter higher up the screen), a softer tick on lifting it, a short crunch when the glass cracks.
- **Breaking the screen**: only a screen's view-only part is glass: the phone's LCD, home's LCD, an app's view (the arcade's field, the lab's flasks, the dance's scoreboard, the jets' sky, the modem's terminal, the office's wall), Options' title, About's text. **Hold** it still for 0.6 s and it cracks, with a flash and a crunch; the crack is an effect on the whole mix for as long as it stays, liquid crystal oozes out, and the app's own voice breaks up with it (its crack macro: the phone's *BAD LINE*, the arcade's *GLITCH*, the lab's *MELTDOWN*, the dance's *SCRATCH*, the jets' *DIVE*; the modem's line gets noisier, the office's ink smears). Which third of the glass breaks picks the effect, each app its own three, tuned where they start (`src/sounds.h`): **stutter** (X the slice, a quarter to two sixteenths; Y how much replaces the groove), **crush** (X the bits, Y the samples held), resonant **low-pass** (X the cutoff, Y the resonance), **ring** (a ring modulator: X its carrier, 30 Hz to 2 kHz, Y the mix) and **warble** (a worn tape: X the wow and flutter, Y the depth). Home: stutter, crush, low-pass; the phone: low-pass, warble, crush; the arcade: crush, stutter, ring; the lab: stutter, crush, ring; the dance: stutter, low-pass, warble; the jets: ring, crush, stutter; the modem: crush, ring, stutter; the office: warble, stutter, low-pass. Dragging shifts the effect from where it was. Lifting the finger closes the crack partly (less of the effect); holding it again (0.25 s) opens it, and it stays wider each time. Two cracks at most: with two, a hold opens the nearer. **FIX** mends the glass.
- **Phone** (the bass): a phone first. A dot-matrix LCD (pixel grid, ghosting; the ridged wheel beside it is its contrast), and soft keys under it: the other page (*DIALTONE* or *NUMBER*), and on *NUMBER* also *STORE* and *CLEAR*.
  - The phone's own sound (the first line, *DTMF Line*, the default): each digit of the number plays its DTMF tone pair, the low tone two octaves over the scale degree and the high one a DTMF ratio above it, over a body on the degree itself, through a resonant low-pass (`src/line.h`; an octave lower than before 2026-12-18). The other two lines are chip basses: *Rotary* (a saw through a squelchy low-pass, gliding) and *Pager* (a triangle that chirps up into each note).
  - *NUMBER*: a 12-key keypad. Each key plays its real DTMF tone pair (697 to 941 Hz with 1209 to 1633 Hz) and sounds its step as it goes down, its meaning on the LCD's last line: digits 1 to 9 are scale degrees over the bar's chord (8 the octave, 9 the ninth), *0* a rest, *\** accents the step before it, *#* slides into it. **CALL** loops the number dialed as the 16-step pattern (repeated to fill; at most 16 digits); *REDIAL* calls it again. **CLEAR** takes back the last key while dialing; on a call, it ends the call (the line goes quiet). The LCD shows the number with the digit playing now lit, its steps with the playhead, and the call's time.
  - **Contacts** live on the SIM, nine of them on the keys 1 to 9 (MOM, PIZZA, TAXI, MATE, DR ACID, BANK, RADIO, HOTLINE, ALIENS; a new phone knows the first four): *STORE*, then a key, keeps the number there; **holding a key** speed-dials its contact.
  - *DIALTONE*: the line's sound as two XY pads with their curves: *TONE* (X cutoff, Y resonance: the filter's response) and *RING* (X decay, Y envelope: its shape), around the chosen sound's preset; the three lines (sounds); the waveform on the LCD.
- **Lab** (the drums): a mad scientist's cellar, point and click. The drums are what his machine does: the steam hammer thumps (kick), the vent blows steam (snare), sparks fly across the Tesla coils (hat), the tanks of goo flare (zap). Each part is driven by a peg wheel in the boiler's window, turning with the beat (a Euclidean rhythm: its pegs spread round 16 steps, the wheel turned some notches). Pick a verb, then a part or its wheel, and the scientist walks over: *LOOK* says what it is and how its wheel is set; *PUSH* adds a peg, *PULL* takes one; *TURN* turns the wheel a notch; *USE* fires the part once, and the flywheel starts and stops the machine; *KICK* a wheel and it is set anew at random (its pegs and its turn); *KICK* a part and it changes its sound (another drum of the kit, heard at once); anywhere else every wheel is knocked round and the room shakes. **Holding** a part breaks it: KRRRK, and from then on it fires when it likes, not when its wheel says; *USE* on a broken part mends it. The two **Tesla coils** are sliders: drag a coil's charge (the crackling orb) up or down; the left one is *CHARGE* (the kit's pitch, an octave either way, and more), the right one *HOLD* (its decay, and more), each cartridge its own way. The pockets hold three cartridges, the machine's moods: **HOT** (Steam: a low, dark, boomy kit; the cellar glows red and orange), **ION** (Tesla: snappy, metallic, high; indigo and violet as before) and **GOO** (Acid: crushed and bright; teal, lime and magenta): tap one to load it, and the machine changes its colours and its sound. The wheels and the coils are saved on the SIM (the drum track's knobs and sliders). The shelf of flasks is the glass to crack.
- **Arcade** (the chords): a dig under the city, and the chords are where you dig. The ground is a map of the harmony: seven columns of earth, one for each degree of the network (numbered on the sky), and four layers going down, one for each colour of chord: topsoil triads, clay sevenths, rock sus4, magma sus2. So every spot underground is a chord, and the line under the field names the one under the digger. The **pad** moves him in four directions (through earth he digs, slower, with a scrape pitched by the depth; through his tunnels he runs). The big button acts on his spot: **FLAG** plants the flag of the bar playing now there, and that bar of the loop becomes the spot's chord (an empty chord voice starts stabbing); with a bug ahead in the tunnel it **PUMPS** it instead (four pumps and it pops, with a stab). Bugs roam the tunnels and send the digger back to the surface; a rock wobbles and falls once the earth under it is dug away, crushing what is below. Gems change colour as they glow; one dug up picks the chords' style by the colour it had: ruby stabs (power fifths), sapphire pads (strings, let ring), emerald plays the off-beats (the C64 arp), topaz breaks the chord (low, high, middle, high, as the NES accompaniments did), amethyst runs it up and down like a harp. The chords are voiced close (each tone in middle C's octave), so the changes move by steps. The four flags are the chord loop in the ground; the row under the field names its bars, the playing one lit. The **pad** is one cross, its arm held lit. The dig plays the chords' sound itself, on three gauges beside the button: *LAMP* (the deeper the digger, the darker the chords: their cutoff), *AIR* (filled at the surface, breathed away underground: long chords, then short of breath: their decay) and *BUGS* (the nearer a bug, the more the chords bite: their resonance). The field is the glass to crack.
- **Office** (the main percussion, beige): a step sequencer as an office. Four machines process paper: the trash can (the kick: a thump and a tin crash), the stapler (the closed hat), the stamp (the tom) and the shredder (the snare). Under the desk, the *PAPERWORK* calendar: four weeks of 8 days, a week a machine; tap a day to book the machine (it fires when the day comes). Each week runs at its own pace, switched with **-** (slower) and **+** (faster): a day every 1, 2, 3, 4, 6 or 8 sixteenths, so weeks drift against each other (x2 … 1:4). The knobs: *PAPER* (heavier paper: lower and longer) and *INK* (more ink: brighter, louder hits); the room button moves the office (CORNER dry, OPEN PLAN with an echo, CELLAR crushed); **PRIORITIZE** reshuffles everything (the days, the paces, the knobs and the room; the bin always on day 1). The office plays on its own foley synth, not a chip. The wall over the desk is the glass to crack.
- **Dance** (the melody): a dance-mat challenge on a disco floor, played over the whole band. Big arrows rise up four lanes (left, down, up, right) to the targets on top in time with the groove, 16 pixels a sixteenth; tap a lane as its arrow meets its target (anywhere in the lane counts; half a sixteenth either way is *PERFECT*, a sixteenth and a quarter *GOOD*). Each lane is a tone of the chord playing, left the lowest; a step caught is a note kept in the melody's loop at its step, a step missed takes it out again. The **combo** (steps caught in a row) is the dancer's form, and the form is the melody's sound: from 4 it *SHINES* (vibrato, longer notes), from 12 it *DOUBLES* (unison), from 24 it *ECHOES* (a dotted-eighth echo, the pulse width moving); a miss starts over. The chart starts with a step every half bar and gets busier with the form: the beats, then a few eighths, never sixteenths; the arrows are red on the beat, blue between. Every step caught keeps the band awake. *PERFECT* scores twice a *GOOD*, more in a lusher form. The knobs under the floor: *LIGHTS* (the melody's cutoff) and *SMOKE* (its decay). The scoreboard is the glass to crack.
- **Jets** (the arps): a vertical shooter, and the arpeggio is the squadron. Sixteen aliens fly in two rows of eight, each a step of the arp: shoot one down and its place becomes a star (a note on); shoot a star and the alien comes back (the note off). Now and then an alien dives at the plane, and if it rams it a star goes out. **Drag the plane** (it flies just above the finger and fires once a sixteenth while the finger is down): its altitude is the note a shot writes, eight rungs of the chord's ladder marked at the sky's right edge (low the chord's root, each rung a chord tone higher), so a line is written by flying up and down while firing and it follows every chord; left to right is how the gaps are filled: *PLAIN*, *BOUNCE* (every other note an octave up), *ECHO* (a rest repeats the note two steps back, softer). The scoreboard names the note and the motion. The **HANGAR** has three planes, each a sound with its own two macros under the sky: *PROP* (THROTTLE revs the engine: the pulse width wobbles faster and the notes ring longer; FLAPS darken it), *JET* (THROTTLE spools each note up; FLAPS whistle: resonance), *ROCKET* (THROTTLE burns: crushed; FLAPS swoop: glide and vibrato). Each note is itself a fast chip arpeggio (an octave, a triad, a fifth, flickered at 30 Hz), and every plane's THROTTLE plays it faster still, at 60 Hz. The stars blink as their steps play. The scoreboard is the glass to crack.
- **Modem** (the noise and ambience): a data session to a bulletin board. A monitor shows the session in a green terminal, from the BBS's banner on, with the terminal's status line at its foot (*OFFLINE*, *DIALING* and the number, *TRAINING*, *ONLINE* with the time online, the speed and the encoding, *COMMAND MODE*); under it the modem's grey case: its vent, its badge, its round front panel lamps (HS AA CD OH RD SD TR MR), the *BAUD* and *ENCODING* knobs, the *LINE* switch, the packet and the AT commands as keys. **ATDT** dials the BBS (the dial tone, the number in real DTMF, the ringback, then the whole handshake: the 2100 Hz answer tone, the V.8 menus, line probing, the ranging tones, the training hiss) and connects; **ATA** answers (the handshake alone); **+++** escapes (the data stops, the carrier drones on; again: back online); **ATH** hangs up; **ATZ** resets (the modem retrains). Dialing or answering lets the modem into the groove. Online, the line carries random data at the baud rate (75 to 8000 symbols a second) in the encoding (FSK warbles between two tones, PSK jumps a carrier's phase, QAM its phase and loudness, PCM is grainy hiss; in between they blend), so the noise is never still. The **packet** is two bytes, its sixteen bits the track's steps: *0* a quiet carrier, *1* a burst, a held bit (tap again) a long one; the bytes show as hex and as the character they spell. *LINE*: CLEAN, TUNED (the carriers follow the chord), STATIC (crackle and mains hum). It plays on its own line synth (`src/dialup.h`), through the telephone band. The terminal is the glass to crack.
- **An incoming call** rings now and then while the band plays (Options: *CALLS* never, rarely: every 3 to 5 minutes, often: every 1 to 2; with *CALLS* picked, the bar's *CALL ME* rings now): from the next bar a ringtone in the key (the chord's third and fifth trilled, ring-ring) for two bars, and the call screen comes over whatever is open, a contact calling. While it rings, the whole band ducks to a quarter and the ringtone is louder. How you pick up plays the next bars, live, back on a bar's one: **ANSWER** a fill (the caller mumbles the chord's tones on a gliding wave, the drums roll into the one), **DROP** a break (everything but the drums cuts out until the bar after next), **SPEAKER** a build-up (the mix through a narrow telephone band opening up), **MAILBOX** a stutter (a beep, then the beat before replays, halving: a beat twice, eighths, sixteenths). *IGNORE* goes back and lets it ring out. All of it pattern-level: no audio is recorded.
- **Light and contrast play the mix**: the room's light is the **master filter's cutoff** (a resonant low-pass on the whole mix: bright opens it, dark closes it down to 200 Hz, within the range of light seen lately, so any room spans it) and the **colours' drift** (darker, every colour of the wheel drifts round it, up to three hues; grey, wood and the LCD's green stay). A flash (a torch) rolls the step playing for a beat. The phone's contrast wheel turns the sound with the LCD: washed out is a darker, muffled mix, hard drives it into a soft clip. (On the CYD a darker room reads higher: confirmed on Sebastian's unit.)
- **Options** opens from the status bar on top (tap it, or pull it down); *BACK* returns to where you were. It holds what every app shares: tempo, swing, the root (the key), the network (the scale), the chord loop, the volume (1/16 to start), how often a call rings (step 7), the SIM slot, and *About + Test*. Tap a row to pick it; then its left half lowers the value and its right half raises it (hold to repeat). *SAVE* keeps the groove in the SIM slot shown; choosing a slot loads it, and an empty slot keeps the groove playing for *SAVE* to put there.
- **About** shows the version, the panel, the audio task's budget and the voices sounding, and the button into the hardware test.
- **BOOT** and *HOME* are home; *BACK* goes back.
- **The antenna**: a wire (or a strip of foil, a metal part of a case) on CN1's **GPIO27**, the board's one free captouch pin (T7). A hand coming near plays the open app's own antenna macro, smoothly, all of it when the hand touches the wire; taking it away glides back. At home it bends the whole band like a theremin, up to an octave. In an app it plays that app alone: the phone bends like a theremin (the DTMF line too); the arcade's *TORCH* brightens and stirs the chords; the lab's *STATIC* charges the kit (higher, snappier, noisier); the dance's *THEREMIN* bends the lead with vibrato (the wave lead morphs its wavetable, the sync lead tears); the jets' *AFTERBURNER* bends up a fifth with a sweep and the fastest arpeggio; the modem's line goes faster and denser; the office's paper goes up in pitch. While a hand is near, the status bar's signal bars show it: reception. No wire, nothing happens. The first readings after start are taken as "nothing near", so keep hands away for a moment (or type **`antenna again`**). About 10 to 30 cm of insulated wire is a good start; a longer one reaches further and picks up more hum.
- The picture is **turned 180°** from how the board was first held (since 2026-12-18); the serial command **`turn`** turns it back (kept in prefs "turn"). The touch calibration remembers the way up it was taken in, so turning needs no new one.
- **Sounds and macros** (`src/sounds.h`): each app has three sounds of its own, made from more of the chip than ChipCell's factory set (pulse-width sweeps, ring and sync modulation, wavetables, the chip's arpeggios, glide, unison, crush, filter envelopes), and every control is a macro turning several of the sound's parameters at once (`mc::chip::Macro` and `Patch`, `lib/microcell_core/src/microcell/chip/macro.h`): the knobs and pads (the phone's TONE and RING, the arcade's gauges, the dance's LIGHTS and SMOKE, the planes' THROTTLE and FLAPS), the lab's coils, the antenna and the crack. The office and the modem play their own synths; their antenna and crack push their knobs.
- Every press answers at once on screen too: a ring at the finger, the block it hit sunk into its shadow.
- Every start is a **new SIM**: every voice empty (the drum machine's wheels without pegs, no number dialled, no chords played), the default chord loop, and the four contacts a new phone knows (MOM, PIZZA, TAXI, MATE). *SAVE* in Options keeps the groove in a SIM slot; choosing a slot there loads it. Five SIM slots live in NVS, each holding a groove until saved over (NIGHT DRIVE, ARCADE, BOSS FIGHT, SUNDAY, DIAL-UP); the tempo starts at 100; the SIM format is version 4 (each track's two sliders added); a version 3 save is still read, older ones are not. The slot last chosen is remembered.

### Sound and budget

Six chips (one a track, 11 chip voices: phone 1, arcade 3, lab 3, dance 2, jets 2), the office's foley synth (`src/foley.h`, four machines), the modem's line synth (`src/dialup.h`), a seventh chip for the touch sounds with the keypad's DTMF (`src/line.h`), and an eighth for a call's ringtone and caller (rendered only during a call) render on core 0 at 32 kHz in blocks of 64 samples, stepped by the groove's clock exactly where each sixteenth begins, summed with a soft knee, through the cracks' effects (`src/glitch.h`), and played through the DAC at the master volume. A closed app's chip is not rendered. After 0.2 s of silence the DAC turns off (it hisses when idle) while the clock runs on. The budget is printed every ten seconds and on **`budget`**:

```
cellphone budget: render <avg> us (at most <max>) of 2000 us = <n>% of a core; voices <v> at most
```

### Serial commands (115200, then Enter)

| Command | What it does |
| --- | --- |
| `panel N` | the panel type (below), kept, with a restart |
| `spi N` | the panel's SPI clock in MHz (10..80), kept, with a restart |
| `turn` | the picture upside down (the calibration is turned with it) |
| `antenna` | the antenna's raw count, its baseline, a touch's rise, how near a hand is and the bend now |
| `antenna again` | the antenna measures "nothing near" again (hands away) |
| `calibrate` | the touch calibration again |
| `test` | the hardware test, once |
| `budget` | the audio task's budget now |

### The panel type

Revisions carry different panel controllers, and the wrong one shows a scrambled, mirrored or inverted picture rather than failing. The type is kept in prefs; change it without touch in either of two ways:

- **BOOT** on the test mode's calibration screen tries the next type and restarts;
- **`panel N`** typed on the serial port (115200, then Enter), from any screen.

| N | Panel | Seen on |
| --- | --- | --- |
| 0 | ILI9341 | the original micro-USB board |
| 1 | ILI9341, colours inverted | |
| 2 | ST7789, colours inverted | some later batches |
| 3 | ST7789 | |
| 4 | ILI9342 (320 × 240 natively) | the USB-C revision (openHASP issue 544, ESPHome users); as ILI9341 it shows a mirrored portrait picture with noise along the bottom |
| 5 | ILI9342, colours inverted | |

The test's Display check has a *Panel* button that cycles the same list.

The panel's SPI write clock is 80 MHz (Sebastian's unit ran it in the hardware test); **`spi 40`** on the serial port goes back to the safe clock (kept, with a restart). The CYD has no tearing-effect line from the panel, so the shell redraws only the cells that change.

## Test mode: the hardware test

*Options > About + Test > Hardware test* (or **`test`** on the serial port) restarts into the hardware and capabilities test, landscape, with its own touch calibration; the next restart is the phone again. The list of checks fills the screen in two columns; tap one to open it. **< label** at the top left goes back to the list, **Report** at the top right shows the whole report (and prints it). Checks marked *yours* wait for your **Pass** or **Fail**; the rest decide by themselves. **Skip** marks a check that doesn't apply (no card, no antenna).

| Check | What it proves | How it decides |
| --- | --- | --- |
| Chip | ESP32 revision, cores and clock, flash, PSRAM, free heap and its largest block, the app against its slot | auto, at start |
| Display | colour bars, gradients per channel, a 10 px grid; what the controller answers to RDDID and ID4 | yours; *Next*; *Panel* tries the next panel type and restarts |
| Touch | three taps in a row within 12 px of a target | auto; *Calibrate* |
| Speaker | two bars of bass, kick and hat from the chip synth, 32 kHz, through the DAC and the amplifier; the DAC off after half a second of silence (an idle DAC hisses through the amplifier) | yours; *Play*; *Volume* (1/64 to ×2 in doublings, 1/16 to start) |
| Synth budget | one chip (4 voices, all sounding) rendered for a second of audio: its share of a core, and how many voices fit in 60 % of one at 32, 22 and 16 kHz | auto: pass when 10 voices fit at 32 or 22 kHz (the concept's five apps) |
| Frame rate | a 320 × 240 sprite pushed to the panel, 16 colours (38 KB) or 8 bits (77 KB); the time a full frame takes at the SPI clock set | auto: pass at 25 fps or more; *8 bit* / *4 bit* |
| Timing | a 1 ms tick's worst and mean lateness while the screen redraws every loop (and the audio runs, once the Speaker check started it) | auto after 10 s: pass under 500 µs |
| RGB LED | red, green, blue and white in turn | yours |
| Light sensor | the reading moves when you cover the sensor and light it | auto: a span over 200 |
| microSD | a card mounts on VSPI, 32 KB written and read back | auto, at start; *Again* |
| Wi-Fi | a scan sees networks | auto; *Scan* |
| USB serial | a line typed in a terminal at 115200 comes back: the way a browser would talk to it (Web Serial) | auto |
| Antenna | a wire on GPIO27 (captouch T7): a hand comes near (past half way), then goes | auto; *Again* measures anew; Skip without a wire |
| BOOT button | the BOOT button reads pressed and released | auto |

The test itself is `mc::hwtest` (`lib/microcell_core/src/microcell/hwtest/`), the mechanism fifth's spike introduced, made general: a device declares its checks and hands over its screen.

## The report

Every result is also a line on the USB serial port; *Report* prints them all:

```
cellphone hardware test 0.0.2-shell, board CYD (panel ILI9341)
cellphone check chip pass: ESP32 rev 3.1, 2 cores 240 MHz, flash 4 MB, PSRAM 0 KB, ...
cellphone check budget pass: a chip takes 9.5% of a core; voices in 60%: 24 at 32k, ...
...
cellphone summary 12 pass, 0 FAIL, 2 skipped, 0 open
```

It ran on a USB-C CYD (panel `ILI9342 inv`) on 2026-12-15; the results are in the plan.

## On the computer

`tools/shell_walk.cpp` runs the handset's own shell and band with a scripted finger at 30 frames a second: every frame pushed through the same `flush()` the panel gets, checked against a full render, written as a picture, and the groove written as a WAV. `tools/render_screens.cpp` draws the concept art (the apps' screens to come) the same way:

```bash
g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/shell_walk.cpp -o /tmp/shell_walk
mkdir -p /tmp/shell && /tmp/shell_walk /tmp/shell                 # frame-NNNN.ppm, groove.wav
g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/render_screens.cpp -o /tmp/render_screens
mkdir -p /tmp/cellphone && /tmp/render_screens /tmp/cellphone   # PPM stills, a walk-through, the CHR sheet
g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/shots.cpp -o /tmp/shots
mkdir -p /tmp/shots && /tmp/shots /tmp/shots                     # home.ppm and an <app>.ppm each: screenshots/ as PNGs
```
