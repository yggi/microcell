# protocell

microcell's reference device: a Waveshare **ESP32-S3-Zero** and a **MAX98357A** amplifier with a speaker, for writing sound engines, running cells' microcode, measuring both, and trying cell-universe against something small.
The plan it follows: [protocell](https://claude.ai/artifact/4BFxsFaUsp9WqEWcv6qX8C) (approved 2026-12-21). It is at step 5: the sound path and its proof, cells instruments played over USB MIDI, slots a host sends instruments to, the free pins as keys and controllers, cells' step sequencer before an instrument, and whole plays kept and played without a computer. Chains of effects come next.

It has no Wi-Fi: the radio's tasks and interrupts would be in every measurement.

The sound, an instrument's keys, sending one from universe and every touch pin have run on hardware ([runs](runs/README.md)), and so have switching instruments and playing them by touch. Learning a pin has kept touch for a copper mesh and a bowl, and resistance for a wet sponge; charge time has felt a touch but never been the one kept, and playing by touch has been confirmed. Every pin has been read all three ways in one round, and four instruments have played at once. The three ways joined into one contact play every pin, over a long session with all of them touched and no loss of the USB connection (2026-12-23). The pins have played drums, different touches told apart, and been a MIDI controller (2026-12-23). `learn all` finds every pin at rest, and the resonators play from the pins without the sound breaking up (2026-12-23). That no note hangs or is missed, pressure and proximity have yet to be confirmed, and so has the step sequencer: only its planning has been timed there ([the run](runs/2026-12-22-plan.md)). Whole plays have not run on hardware yet.

## Wiring

| GPIO | To |
| --- | --- |
| 1 | the amplifier's GAIN: high about 3 dB, open 9 dB, low 12 dB |
| 2, 3, 4 | its DIN, BCLK, LRC |
| 5, 6 | MIDI out and in, later; joined by a jumper now, which the hardware test plays through |
| 7 to 13 | free, for touch and voltage (7 to 10 on ADC1) |
| 43, 44 | UART0: the console, beside the USB one |
| 21, 0 | the board's LED and its BOOT button |

The amplifier's Vin is on 5V, its SD on 3V3: it plays the left slot, and only a stopped clock silences it. Both slots carry the same mono signal.

3.3 V on GAIN is two thirds of the amplifier's 5 V, at the lower edge of its 3 dB band (the datasheet), so that setting may not hold; the `gain` check lets you hear it. The amplifier may read GAIN only as it powers up; the check tells that too.

A limiter keeps every sample under a ceiling that follows the gain (-3.1 dB of full scale at 9 dB, -6.1 at 12, none at 3): 2.5 V RMS into the speaker, 1.6 W at 4 ohms, about what a 500 mA USB port can feed beside the board. The numbers are the datasheet's, not measured.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -t upload -t monitor       # the console: help lists what it does
pio test -e native
```

The first flash: hold BOOT while plugging it in, then upload. Once protocell runs, the USB-C is its own USB device, and a later upload resets it into download mode through its serial port; if that fails, BOOT again. The [flasher](../../web/flasher/README.md) does both, and updates over MIDI.

## Playing it

The USB-C carries two MIDI ports and a serial port. **protocell** plays: notes with velocity, the sustain pedal and pitch bend (2 semitones); a program change picks a channel's instrument, CC 70 to 77 turn its knobs, CC 7 is the volume. **protocell Config** is the control protocol's configuration port ([control-protocol.md](../../docs/control-protocol.md)): identity model 7, the manifest, NRPNs, updates. The manifest says what is inside too, as a `stage`: a part a channel, by its program and its level, into the volume and the limiter.

A lost connection is a warning on the console once it is back, and a line in `log`; `usb` counts them, and those with the pins touched. A sleeping computer and a pulled cable count too: the board can't tell them from a fault.

A tap on BOOT plays a short phrase, two take the next instrument (the slots' after the built-in ones, then the [whole plays](#whole-plays) and the [songs](#songs)), holding it silences everything. With a whole play chosen, a tap starts it or stops it. While a note is held the LED has its colour, of several the first one's still down: the family's pitch colour, C rose-red, D orange, E yellow-green, F green, G light blue, A blue-violet, B magenta, the same in every octave. Between notes it is the sound's health: green, amber under strain (over 80 % of a block). Red, at any time, is late. It is blue while an instrument is being built.

## The instruments

Eight of cells' seed instruments are built in, and five resonators made for the pins (`instruments/*.cells`). `tools/instruments.sh` writes `src/instruments.h` from both with cells at microcell's pin; its list is the program numbers:

| Program | Instrument | What it is there for | Knobs from CC 70 |
| --- | --- | --- | --- |
| 0 | ensemble_keys | two voices mixed, a room | bright, bite |
| 1 | synthbass | a saw through a filter | cutoff, res |
| 2 | synthlead | an echo and a room | cutoff, echo, space |
| 3 | synthpad | long notes, a room | cutoff, space |
| 4 | synthstab | the dearest voice of the bench | cutoff, res, space |
| 5 | clarinet | a plain pitched note | |
| 6 | ensemble_kit | the dearest note; drums on 36, 38, 42 | snap, tone |
| 7 | drumkit | six drums on 36 to 40 and 42 | snare, hats, space |
| 8 | kalimba | eight tines on one board, each ringing the others | |
| 9 | bowls | seven singing bowls, long | |
| 10 | pipes | seven pipes, to blow | |
| 11 | metal | a kit of struck things: box, plate, bar, spring, wire, bell, fork on 36, 38, 42, 45, 46, 49, 51 | |
| 12 | nautilus | two coupled resonators, played by [strikes and gestures](#nautilus) | bend, ring, strike, glow, shell, echo, space |

Programs 8 to 11 are physical models, played with every value a pin has: **velocity** strikes, softly with a softer mallet; **pressure** damps, a tap rings on and a firm hold stops it (after the first 0.2 s); a hand **near** the wire, just before it touches, bows it or blows it. They have the notes the pins play as they come (C4 D4 E4 G4 A4 C5 D5); another key plays the nearest. Not yet on hardware: `probe seeds` says what they cost.

Programs count from 0, as MIDI sends them; many hosts show them from 1. The one chosen is kept over a restart.
An instrument is built on core 0 while nothing sounds; the first with a new wave or noise takes longest, and `instrument` says how long the last one took.
At most 8 keys sound at once (`keys N`, up to 32); past that the oldest is let go. When the sound runs late fewer do, one less at a time, but for nautilus: its resonators ring each other and cost the same whatever is held, so it keeps its keys. ensemble_keys, two voices a key, plays those 8 at 81 % of the core and breaks up at 12; a single voice has room for more.
A key's start costs a block and a half (measured), so a chord's keys start one after another as the blocks allow, a few milliseconds apart; `load` says how long one waited.
`engine sine` puts the test sine on the keys instead, to compare; the hardware test always plays the sine.

## Nautilus

`instrument nautilus` (program 12) is an ambient voice for bare pins: a chamber of fourteen tuned forks, two and a half octaves of D minor pentatonic, and a hull, a low bell, each ringing the other. Its first run on the board broke up, at 81 to 91 % of the core on average and up to 3.6 times a block at the worst ([the run](runs/2026-12-24-nautilus.md)). At half the instructions it takes 61 to 69 % of the core on average as it is played, single blocks up to 2.5 ms, and nothing is lost: the output has blocks in hand.

The pins aren't a note each before it but strikes (the library's `keys/strikes.h`, `src/hands.h`), whatever notes they are set to:

- **A pin is a tone of the scale**, pin 7 the lowest to pin 13 the seventh: D F G A C D F. The first touched plays its own tone, each further one the nearest of its kind above the pin touched last, coming in underneath past the top. So the order they are touched in makes the chord, its inversion and its spread: seven pins have 13,699 orders, which give 1,539 different sets of tones.
- **The scale and its root are a choice**: `strikes scale 1` to `7` (dorian, aeolian, lydian, mixolydian, minor pentatonic, major pentatonic, in sen) and `strikes root D`, from A below that D to G# above it. The forks are tuned along, so every tone of any of them has a fork of its own; what rings goes with them.
- **A strike rings the tones held again**, softer, one after another: the last touched first, or from the lowest up or the highest down.
- **No two strikes are alike**: their order, time and force vary, and where the resonators are struck. A chord held rings by itself every few seconds, softly, on one of its tones or that an octave up. `strikes vary 0` ends that, but for the place; it starts at 70 %.
- **A tap rings on. A hold** is breathed on within a second or so, more so pressed, and the breath carries the chord for as long as it is held. **A finger lifted out of a chord** damps its tone a little; a chord let go within 60 ms rings on, its breath running out over 2.5 s.
- **Pressing** bends the whole of it up, by two semitones at most. **A hand coming near** any pin opens its tone, and bows the tone that pin would strike.

Pressing and coming near lift a knob from where it is set, for as long as they last: bend (knob 1) and glow (knob 4), or whichever `strikes.press` and `strikes.near` name.

| Knob, CC | Does |
| --- | --- |
| bend, 70 | the pitch of both resonators, to two semitones up |
| ring, 71 | how long they ring: the forks 1 to 24 s, the hull 2 to 32 |
| strike, 72 | how hard the mallet is |
| glow, 73 | the low-pass, 300 to 9000 Hz |
| shell, 74 | how much of the hull is heard |
| echo, 75 and space, 76 | what goes to the echo and the room |

All seven are followed while it rings. `strikes` on the console says how the strikes are set, and changes it; for a host they are the controls `strikes.*`, kept over a restart. `strikes every` puts them before any instrument that isn't a kit, `strikes off` gives the pins their notes back. A pin with a channel of its own stays a note. A step sequencer on the channel comes after them. The computer is still sent the pins' own notes.

## Its slots

Programs 13 to 127 are slots for instruments sent from a computer: cell-universe's *Send to a device* on an instrument's page, over the configuration port ([control-protocol.md](../../docs/control-protocol.md#cells)).
One sent is read whole before it is kept: a piece this firmware can't play is refused with the reason, and the slot stays as it was.
They live in the flash's `library` partition (LittleFS, 896 KB; an instrument is 100 to 600 bytes, and takes 4 KB there), a file a slot, and stay through an update of the firmware. A full flash of the merged image keeps them too, as long as the flash isn't erased first.
The one chosen plays again after a restart. If the device crashed while playing a slot's instrument, it starts without it (channel 1 with program 0) and says so on the console, so a bad piece can't keep it from starting.
An instrument too big for the memory left is refused and named; the built waves of others are let go first.
A firmware that brings more instruments of its own moves what is in the slots up by as many, the programs chosen with them.
`instrument list` on the console lists the slots and the room left.

## Four instruments at once

A program change on a channel gives that channel an instrument of its own; its knobs, pedal, bend and pressure reach that one alone.

- **Channel 10** starts with ensemble_kit.
- **A channel nobody gave a program** plays channel 1's instrument.
- **Four play at once**, channel 1's among them. A fifth is refused, and its channel goes on playing channel 1's; `channel 3 off` frees channel 3's place.
- **The keys are shared:** `keys` counts them over all four, and the oldest goes first, wherever it is.
- **CC 7** on channel 1 is the device's volume, on a channel with its own instrument that instrument's level.
- **Each channel has a level** (`ch3.level`), which CC 7 moves too; channel 1's own instrument has one beside the volume. It is kept over a restart, and while the channel has no instrument of its own.
- An instrument is built while the others play on.

`channel` lists them, `channel 3 synthpad` sets one; for a host they are controls (`ch3.program`, 128 for channel 1's). They are kept over a restart.
The knob controls are channel 1's; another's knobs are turned by CC 70 to 77 on its channel. The control protocol's `playing` answer is of the channel asked about.
On the board four instruments with 6 keys between them take 77 % of the core; 12 keys break up ([the run](runs/2026-12-22-ways.md)). `probe parts` plays a bass, a pad, a lead and a kit together and says so, without the limit of `keys`.

## The clock

It keeps a tempo, 24 ticks a beat, each at an exact frame of the sound. The step sequencer plays by it, and its click.

- `clock start`, `clock stop`, `clock 96`: its own tempo, 40 to 240 beats a minute.
- `clock usb` follows the MIDI clock a computer sends on the **protocell** port, with its start, stop and continue; `clock own` goes back. A computer's ticks arrive unevenly, so each is weighed against the line through those before it, and its next one is played from that line, before it is heard. Where the computer falls silent, so does this. The song position isn't read.
- `clock click on` plays each beat on the sine, a fourth one higher.
- `clock` alone says the tempo, how far ahead each tick was told, and how unevenly the computer's come.

For a host they are controls (`clock.bpm`, `.play`, `.source`, `.click`); the tempo and the source are kept over a restart.

## The step sequencer

`processor 1 sequencer` puts cells' own [Sequencer](https://github.com/yggi/cells/blob/main/docs/language/processors.md#sequencer) before channel 1's instrument, sixteen steps in time with the clock, with nothing on them until a computer sends some (cell-universe's Flow draws them, or takes them from a score). `processor 1 off` takes it away.

**How it is run** (`run 1 transport`, the control `ch1.run`), always in step with the clock:

- `transport`: it plays while the clock runs, keys held or not. `clock start` and `clock stop`, a host's play button or a computer's transport start and stop it.
- `gate`: the same, heard only while a key is held. Muted it steps on, so a key opens it where the beat is.
- `trigger`, as it ships: the first key starts it from its first step, at the next sixteenth where the clock runs already; each further key starts it again, the keys of one chord once; the last one let go stops it. With the device's own clock stopped, the key starts that too.

**What it is transposed by** (`run 1 trigger bar`, the control `ch1.transpose`) is a switch of its own, the same for all three:

- `off`: keys change nothing, it plays as it is written.
- `beat`, as it ships, `bar` and `loop`: by the key struck last of those still held, counted from middle C, taken up at the next beat, at the next bar of four beats, or when the sequence comes round. With none held, not at all. A key struck a few milliseconds before the bar is still in time for it, its first note a little late. A key that starts it or opens its gate is what it is over at once.
- `chord`: all the keys held are handed to it at its next note, for a piece that plays a chord (an arpeggiator); cells' Sequencer plays over the first of them.

- **A kit** plays only the notes it has a drum for, so the pattern suits a pitched instrument.
- **The pedal, bend, knobs and CC** go to the instrument itself; a key's own aftertouch is dropped.
- **Each channel with an instrument of its own** has its own choice (`ch3.processor`, kept over a restart); a channel without one plays through channel 1's. Four may run at once.
- While a probe or the hardware test runs, keys play as they are.

**Its steps** come from a computer over the configuration port ([control-protocol.md](../../docs/control-protocol.md#cells)), as the piece of cells they are written in, each channel its own; any other processor of cells may be sent in its place. One sent while it plays is taken up on the beat: the notes laid already play on for the tenth of a second it takes to build.
It is kept in the flash's `library` partition once nothing has sounded for two seconds, since a write is heard. If the device crashed with one in place, it starts with that channel's off and says so.

`step 1` lists channel 1's steps, `step 1 5 0 4 7` puts a chord on its fifth, `step 1 5 off` makes that a rest, `step 1 long 8` cuts it to eight: changed on the device itself (`cells/steps.h`), heard as one sent is, and what a computer then reads back.

**Recording** writes the keys of one channel into its steps, whoever plays them: a computer, a keyboard through it, or the pins. `record 1` starts it, `record off` ends it; the LED is cyan meanwhile while no key is held. The rules are cell-universe's Record's (`cells/step_writer.h`):

- While the clock runs, a key goes on the step nearest to where it was struck, beside the notes there. Held for more than a step and a half, its note lasts over the steps it was held through.
- While it stands, a key goes on the step chosen (`record step 5`); once every key is up the next is chosen, so a chord goes on one step. With `record toggle on`, a key whose note is there takes it off instead.
- `record clear step` empties the step chosen, `record clear` all of them; how the sequence is transposed by its own control stays.
- Keys only write meanwhile: they neither start nor transpose the sequence, which runs with the clock over middle C, and they are heard as they are struck. A note is heard from the pattern the next time it comes round.
- A channel whose notes passed nothing before is given the sequencer. A piece without such steps, an arpeggiator say, can't be recorded, and the console says so.

For a host they are the controls `steps.record`, `.step`, `.toggle`, `.clear_step` and `.clear`. Without one, control changes do, each a button that acts when it is pressed past 63:

| CC | Does |
| --- | --- |
| 80 | records its channel, or ends that |
| 81 | clears the step chosen |
| 82 | clears every step |
| 83 | starts or stops the device's own clock |
| 84 | takes its channel to the next pattern of the bank |

So two pins make it an instrument to record on alone: `pin 12 cc 83` and `pin 13 cc 80`.

**The pattern bank** holds sixteen sequences, each whole: its steps, how many, its rate. A channel plays its own until it is given one of them, `pattern 1 5` or the control `ch1.pattern`; `pattern 1 0` goes back to its own.

- While the sequence runs, the other starts when the one playing comes round, on its own first step; one too short to leave the 0.4 s it takes to build plays another lap or more. Standing, it changes at once.
- What is recorded, drawn on a computer or set by `step` goes into the pattern the channel plays. Two channels on the same one play the same.
- `pattern 1 store 5` copies what channel 1 plays into pattern 5, `pattern 1 clear` empties what it plays, `pattern` lists what the bank holds.
- By MIDI, CC 85 chooses on its channel by its value, 0 to 16, and CC 84 is a button to the next one that has something, then the first with nothing on it, then the channel's own.

`processor` alone says how long planning its notes takes and whether any came late.
It is cells' piece, some 550 bytes with nothing on its steps, run by the library (`cells/processor.h`), which plays any processor of cells that makes notes with an end of their own; this firmware carries the one. Its cutoff, resonance and send steps (CC 74, 71, 91) aren't sent.

## Whole plays

A play is a whole piece: up to four instruments, their notes, levels and knobs, and a tempo. A computer sends it once (cell-universe's *Send to a device* on a play's page), into one of sixteen slots of its own beside the instruments'; from then on protocell plays it alone.

- `play 1` chooses the first, `play start` and `play stop` run it, `play 0` gives the channels their own instruments back; `play` alone lists what is there and what the chosen one is made of, `play clear` erases it. For a host it is the control `play.whole`, for a pin or a pad CC 86, a button to the next one, then none; CC 83 starts and stops the clock.
- **It is kept over a restart**, so with a play chosen a powered board needs one tap on BOOT.
- **It plays by [the clock](#the-clock):** choosing it sets the clock's tempo to its own, to be turned from there, and `clock usb` makes it follow a computer's. The clock waits while its instruments are built, then it starts from the top. One that doesn't come round stops the clock at its end.
- **Each part is an instrument on a channel**, as those of the channels are: keys on its channel play along, CC 70 to 77 turn its knobs, CC 7 its level over the one it was sent with. A channel without a part plays the first.
- While it is chosen, the channels' own instruments and sequencers wait, and no keys are recorded. An instrument chosen by a program change ends it.
- **`keys` counts its notes too:** past 8 at once the oldest is let go, and a play of many held notes may want `keys 12`, if the core has the time (`load` says).
- If the device crashed with one chosen, it starts without it and says so.

Its notes are worked out before they are sent, a line of a score at a time through whatever processors it had, and kept as a list (`cells/play.h`), 4 to 5 bytes a note, 16 KB a play. As pieces of cells, planned here, four parts would not fit the memory: one of 240 notes held 480 KB on a computer. So what a score does to its instrument while it plays (a knob swept, a bend) isn't in it.

## Songs

A song is what [fifth](../fifth/README.md) keeps on its card and cell-universe sends there: clips put together as scenes, the scenes in an order, a folder of files ([the family's contract](https://github.com/yggi/music-commons/tree/main/contracts/song)). protocell takes the same files and plays them alone, as [a whole play](#whole-plays).

- **They arrive as files** over the Config port ([control-protocol.md](../../docs/control-protocol.md#files)), into `/songs/<name>/` beside the slots, a file at most 16 KB. The partition has 896 KB for all of it and gives a file 4 KB at least where it is not tiny, so a song of twenty clips takes some 90 KB.
- `song 1` chooses the first by name, `play start` and `play stop` run it, `song 0` gives the channels their own instruments back; `song` alone lists them. For a host it is the control `play.song`; CC 86 goes on to the songs after the last whole play, and so do two taps on BOOT.
- **Every note is where fifth plays it**: steps with their ties, ratchets, chances and swing, Euclid lanes, notes off the grid, each clip starting again, going on or running free as it says, mute and solo by the scene. `tools/brain_song` holds the two to each other.
- **A track plays where its sound is an instrument of cells** protocell has: one the song brings, one in a slot, or one of its own by that name. The MIDI channel is the track's number.
- **What it leaves out, the log says**: tracks on fifth's other sounds and the gear beside it, more than four tracks at once (those with the fewest notes), chains of processors, and the controls a scene sets beside mute, solo, swing and chance. A tempo a scene sets is among those.
- It is worked out once, as it is chosen: a chance falls the same each time round, and a clip that runs on past the song's end goes on over up to 16 rounds before it starts again with the song.

Songs have not run on hardware yet.

## The free pins

Pins 7 to 13 play what is wired to them, nothing added: at first the notes C4, D4, E4, G4, A4, C5 and D5.
Put about 1 kΩ in series with any wire that people touch, against static.

Every pin is read three ways, one after the other, some 250 times a second:

| Read by | Feels | How |
| --- | --- | --- |
| Touch | foil, fruit, wires, a bare pin, a hand coming near | the chip's touch counts; on the board a touch raised them by 12 to 1012 %, one on a copper mesh at the end of 20 cm of wire by 258 % |
| Charge | large metal things, long cables | the time the chip's own pull-up (about 45 kΩ) takes to fill the pin, up to 0.3 ms, about 6 nF |
| Resistance | pressure and light sensors, conductive rubber, a wet sponge, two bare contacts | from the pin to GND, the pull-up as half of a divider: about 1 to 300 kΩ |

The three are joined into one contact and its speed by a Kalman filter: a way that is moved says how far, the steadier the more it counts, and one that feels nothing has no say. Nothing has to be set or learned first. What a pin reads at the start is its rest, "off". Three things run at three speeds from there:

- **Slow: where it rests.** The rest follows what drifts (warmth, damp) over seconds, only while nothing touches the pin, and never far from its base. `learn all` measures that base with your hands off everything, and keeps it: then a hand on a pin at the start does no harm, and the rest can't wander off.
- **Medium: proximity and pressure.** Untouched, a pin says how near a hand is, 1 being about to touch; touched, how firm it is, from the threshold on. Its range, one for each way, comes from how it is played: the first touch sets it, a harder one widens it by half the difference, softer ones narrow it slowly.
- **Fast: the gate.** A sudden rise by the threshold opens it: a tenth of the range, for the touch count between 3 and 10 %, and always eight times what the pin wanders by itself. A hand that comes slowly is near until it has come a quarter of the range. It closes at the threshold again, or once two thirds of the touch are gone, so a neighbour still held or a hand still close hangs no note; what is left is where the next touch rises from.
- **Velocity** is how steep the flank is, against the strikes before it: a slow press is soft, a tap is hard.
- **Something clipped to it while it runs** sounds at most one note. After 10 s in which it stands stiller than a hand can, it is the new rest. Two contacts shut are as still, and stay shut.

What it has found is kept over a restart, saved once nothing has sounded for two seconds. `pin 9 auto` makes pin 9 forget it and start over. `pin` shows the three readings, and which way feels the touches best.
`learn all` takes some three seconds: hands off every pin and its wires while the LED is violet. Where something moves meanwhile it tries again, three times at most, and else leaves everything as it was. Do it again when you wire something else to a pin; `pin 9 auto` forgets pin 9's base too.
`learn N` finds one pin's ranges beforehand: hands off while the LED is violet, then touch and hold while it is white. It prints what each way felt; a pin that felt nothing in 10 s stays as it was. `pin 9 resistance` has that way alone heard.

A finger that raises the count makes its reading take longer, so a round of 4 ms grows by a few with every pin held; one that conducts to GND takes 6 ms at most.
Should the chip refuse to be read so, the console says it and the pins go on by touch alone.

What a pin plays is a note, or a controller, which follows how near and how firm. CC 70 to 77 are the instrument's knobs, 7 the volume.
A note's velocity is its strike, and pressing on is aftertouch: the held note swells by up to 6 dB, a resonator is damped. A keyboard's aftertouch over USB does the same, a key's or the channel's.
A hand near a pin is that key's aftertouch while the key is up: the resonators sound by it, others don't. It goes to the engine alone.
How near is its own reading of the touch count (the library's `sig/approach.h`), which decides no touch and so can listen far closer than the gate: from what just stands out of the pin's wandering, about a thousandth, to what it reads 12 ms before a finger lands on it. Every touch teaches it that end. Between them it is a logarithm, as a hand's effect falls steeply with distance. What stands perfectly still for 6 s is no hand. While one pin is touched the others feel only what is about to touch them, since the rest of that hand is near them all.
`reach 80` sets how much of that zone is used, in percent (`pins.reach`): 0 is only the last stretch before a touch. Hovering works on the board (2026-12-24, pins read 2.8 to 6.8 % above their rest just before a touch); how many centimetres that is has yet to be measured. `reach` alone lists each pin's two ends, and the touches that taught it nothing: those with another pin touched too, and those with no hand seen coming.
Where a pin's channel plays a kit, its note is one of its drums instead: pin 7 the first, pin 8 the second and so on, round again past the last (`pin 9 drum 1` changes one). The computer is still sent the pin's own note.
`pin 9 cc 70 resistance` sets all three on the console, `pin` alone lists every pin with its reading and its range; the same are controls for a host (`pin9.plays`, `.number`, `.drum`, `.way`, and `pins.learn`).

The pins play channel 1, or the one `pins channel N` sets; `pin 9 channel 10` gives one pin its own, so it plays a drum beside the others' notes.

**As a controller:** `pins both channel 3 pressure channel` sends what the pins play to the computer too, both on channel 3, pressure as channel aftertouch (`pins.to`, `pins.channel`, `pins.pressure`).

**Pressure to a knob:** the pins are the device's inputs, so a host can route one's pressure to a CC beside what it plays (`docs/control-protocol.md`, `32`): CC 70 on the pin's channel is that instrument's first knob. The knob goes from the route's low end to its high end as the pin is pressed, and back when it is let go.
It goes where the pins play: here, to the computer, or both. A route may also turn the volume or a knob of channel 1's as a control (type `float`); other controls are left alone. cell-universe's Pins page sets them, and shows every pin as it stands.

`usb` instead of `both` leaves the engine silent; `pressure key` is polyphonic aftertouch, `pressure off` none. All of it is kept over a restart.

While a probe or the hardware test runs, the pins play nothing.

## The hardware test

`test` runs every check, `test NAME` one, `test list` says what they are, `test stop` ends it. It takes a little over two minutes, a line a check: `pass`, `FAIL`, or `yours` where only you can say.

| Check | What it does |
| --- | --- |
| `memory` | 4 MB of flash and 2 MB of PSRAM are there |
| `usb` | a computer took the USB device |
| `amp` | GPIO 1 let go and read: the amplifier holds its GAIN pin at about half its supply |
| `gain` | the same chord at 3, 9 and 12 dB: yours |
| `speaker` | five octaves in semitones: yours |
| `loop` | 64 MIDI messages out of 5 and into 6, each timed |
| `led` | red, green, blue: yours |
| `steady` | a minute of eight voices, the chord changed every half second: no late block, no underrun, no message late or lost, and as many blocks as 48 kHz makes |
| `clock` | ten seconds of its own clock at 137 beats a minute, clicking under a chord: no tick missing, each told a block ahead of its frame at least |
| `plan` | cells' step sequencer planned for eight seconds as it would play, the chord held changed eight times: four of them fit in one window of 43 ms at worst, the keys of one changed in it. Then a step changed in a pattern of 32 full ones as it plays: built beside it in a second at most, and put in its place with its first notes in one window. It isn't heard |
| `touch` | pins 7 to 13 at rest, then touched: their raw counts and how far they rise |

## Measuring

- `load`: what the audio task's blocks cost since the last look (mean, worst, the engines and the output stage apart), its stalls, its health. It ends with what was playing: the whole play chosen, whether the clock runs, and the instrument on each channel.
- `mem`: the heaps, the allocations of each core, the stacks.
- `probe parts`: four instruments at once, from one with 2 keys to four with 3 keys each, and the memory they leave.
- `probe notes`: the instrument playing, from silence to 32 keys held, and 8 with every touch pin read beside them. Its last column, `fit`, is how many keys like these half a core holds, the bench's measure; the row where underruns start is how many really play. `key us` is the dearest key's start.
- `probe seeds`: every instrument with 8 keys held (a kit: each of its drums once).
- `ways`: every free pin read by touch, charge time and resistance in turn, at four lengths of the touch reading, beside Arduino's `touchRead`. Hands off for its 10 s. A length passes where a round of the seven takes 4 ms at most and no pin's count wanders by more than 0.3 %, a tenth of the lowest threshold. The pins play by 100 charges.
- `probe sine`: the same for 0, 1, 4 and 8 sine voices.
- `instrument [N|NAME|list]`, `knob N PERCENT`, `keys N`, `engine cells|sine`: what plays; `instrument` alone also says how long it took to build and where its memory went.
- `chord N`, `note N`, `volume`, `gain`, `pin`, `log`; `scan on|off` has the pins read while a probe runs, to see what that costs.

A run worth comparing with goes into [`runs/`](runs/README.md), with its commit and board.

[docs/realtime.md](../../docs/realtime.md) says what the figures are. For cells' own cost on this board, `pio run -d tools/cells_bench -e s3-psram-quad -t upload` ([the cells bench](../../tools/cells_bench/README.md)).

## Inside

| File | What it is |
| --- | --- |
| `src/board.h` | the pins |
| `src/channels.h` | which instrument each MIDI channel plays, and how loud; pure |
| `src/controls.h` | the controls and the identity |
| `src/output.h` | the output stage: mono, volume, limiter; pure |
| `src/audio.h` | the audio task: the library's engine stage (the cells engine in the first slot, the sine in the second), the output stage, I2S |
| `src/loader.h` | an instrument built on core 0 by a task made once, its memory placed, handed to the cells engine |
| `src/slots.h` | the slots, of instruments and of processors: their files, and what a host asks of them (the library's `cells/library.h`) |
| `src/songs.h` | songs, as files a host sends: kept, and one made into a whole play (the library's `brain/song_play.h`) |
| `src/sensing.h` | the free pins read all three ways, their contacts and ranges found, on a task of its own |
| `src/clock.h` | the clock (the library's `engine/beat.h`), its click and what it measured |
| `src/processors.h` | what a part's notes pass before its instrument: a place each, planned by a task of its own |
| `src/recording.h` | keys recorded into a channel's steps, from the midi task to the loop; pure |
| `src/planning.h` | the `plan` check's sequencer |
| `src/held.h` | the notes held, and a note's colour on the LED; pure |
| `src/pins.h` | what a pin's touch plays, here and on a computer; pure |
| `src/hands.h` | the pins as strikes and gestures before an instrument; pure |
| `src/ways.h` | the console's `ways` |
| `src/instruments.h` | the built-in instruments' bytecode, and the `plan` check's sequencer's, generated |
| `src/checks.h`, `src/hardware_test.h` | the checks' verdicts (pure), and the measuring |
| `src/main.cpp` | the tasks, MIDI, the console, the LED, the button |

**When the sound runs late** (a window of 85 ms with an underrun, or over 90 % of its time), the key held longest is let go, one a window, until it fits; the room is given back after a calm while. `load` says how many. A probe and the hardware test measure without it.

**Core 1 is the audio task's alone**: 64 frames at 48 kHz, 1.33 ms, with four such buffers in DMA (5.3 ms). A task made without naming a core is put on core 0 (`main.cpp` wraps the call): TinyUSB's own is one, at the highest priority there is, and would otherwise run before the audio when it landed on core 1.
Only the midi task writes to the engines; the console, the button and the test hand it their messages.

An engine of your own implements `mc::engine::Engine` (`lib/microcell_core/src/microcell/engine/engine.h`) and takes the sine's place in `audio.h`; everything above measures it.

The flash (4 MB): two 1.5 MB app slots, 896 KB for the slots.
