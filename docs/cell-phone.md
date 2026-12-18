# cell-phone: the plan

cell-phone is a retrofuturistic 8-bit pseudo-smartphone on the classic Cheap Yellow Display (ESP32-2432S028R).
Its apps are sound toys on the chip synth, and each one keeps playing in the background, so switching between them composes a groove.
The goal is a catchy 8-bit groove from someone with no musical background; the apps only need to be barely playable, and sound comes first.

Its name is **cell-phone** (Sebastian, 2026-12-15); in code the device is `cellphone` (`devices/cellphone/`, target `cellphone/cyd`), renamed from its working name `pocketcell` in step 2.

This page is the plan after the hardware test, and what the test changed in the concept (Sebastian's concept doc of 2026-12-14).
Progress is tracked in [issue #42](https://github.com/yggi/microcell/issues/42).

## What the hardware test showed

Run on Sebastian's unit (USB-C revision, panel `ILI9342 inv`) on 2026-12-15 with the hardware test, then `devices/pocketcell` (PRs #33, #35, #37, #38, #40, #41):

| Area | Result | What it means for the plan |
| --- | --- | --- |
| Synth budget | one chip (4 voices sounding) takes 10.9 to 11.6% of a core at 32 kHz: 20 voices fit in 60% of a core, 28 at 22 kHz | the concept's 10 voices fit at 32 kHz with room for a sixth app; stay at 32 kHz |
| Frames | full-screen sprite at SPI 80 MHz: 4-bit 36.4 ms (27 fps, 155 KB heap left), 8-bit 31.6 ms (32 fps, 110 KB left); 40 MHz gave 17 fps | 80 MHz becomes the default (`spi 40` stays as the way back); 4-bit paletted sprite, and only changed rectangles are pushed outside the games |
| Tearing | the panel has no TE line wired | no sync is possible: small dirty rectangles keep it invisible, full-screen pushes only in the games |
| Display | panel variants and touch calibration in NVS work; the panel is 320×240 native | the shell reads the same `panel`, `spi` and `touchcal` prefs; portrait (240×320) by rotation as planned |
| Touch | calibrated, 2 px off; no visual answer to a touch yet | every touch gets a visible answer (below) |
| Speaker | full scale is far too loud through the SC8002B; 1/16 is comfortable; the DAC hisses when idle and is quiet when turned off | master volume in 64ths with 1/16 as default; mix with headroom; the DAC turns off after 0.2 s of silence |
| Timing | a 1 ms tick's worst lateness 9 µs while the screen redraws | sequencers run in the audio task on core 1, as planned |
| Wi-Fi | works, but its bursts are noise on the speaker | the radio stays off; updates come from the web flasher over the CH340 |
| SD | no card on the bench | grooves ("SIM cards") live in NVS; SD stays optional |
| LED, light sensor, BOOT | all work | beat LED, night mode, BOOT as a hardware "home" button |

## What changed in the concept

- **Settings is a global app.** It holds what every app shares: tempo (tap and wheel), swing, key, scale, master volume, the SIM slots, and the handset's own settings (panel, SPI clock, touch calibration, night mode, and the hardware test under *About*). The phone's bass macros (cutoff, resonance, env, decay) move into the phone app as its own "volume wheels" screen.
- **A sixth app for chords and pads.** It plays the chords and owns the shared chord loop (below), so the harmony is something you play, not only a preset.
- **Touch answers every press.** A pressed widget inverts or sinks at once; anywhere else a small ring marks the touch point and fades within 200 ms; a long press fills a ring around the finger before it fires; a drag shows its value next to the finger. The shell does this, so every app gets it.
- **An incoming call** rings now and then (below): a fill or a break the groove takes, played live by how you pick up.
- **No headphone out** for now: the speaker plug alone.
- **Every touch sounds, apps close when left alone, and the screen can be broken** (step 2b): the phone answers a touch with a bell in the key; an app nobody touched for a minute fades out and stops, so the phone goes quiet when left alone; holding the screen cracks it into an effect on the mix (stutter, crush, low-pass), played as an XY pad by dragging around the crack, until FIX SCREEN.
- **The DAC turns off sooner**, after 0.2 s of silence instead of 0.5 s, and only when every app is silent or muted.

## The apps

Each app is one track of the groove: a chip instance, its own pattern and sound. One clock, one key and one chord loop are shared, so nothing can be out of time or out of key.

| App | Plays | Screen and play | Voices |
| --- | --- | --- | --- |
| Phone | the bassline (303-like) | a phone: dot-matrix LCD with a contrast wheel; NUMBER: DTMF keypad, digits are scale degrees, `*` accent, `#` slide, CALL loops the number as a 16-step pattern, contacts on the SIM (STORE, hold a key to speed-dial); DIALTONE: TONE and RING XY pads (cutoff and resonance, decay and envelope) with their curves, three lines, the waveform | 1 |
| Arcade | chords and pads | a dig: the ground is the chord map (columns the network's degrees, layers down the chord kinds), a flag planted on a spot makes it the playing bar's chord, gems pick the style (stab, pad, off-beats, broken, harp); bugs and falling rocks around it; depth, air and the nearest bug play the sound. Built in step 4, instead of the first plan's 4×4 button grid | 3 |
| Adventure | drums | the mad scientist's lab, point and click with LOOK / PUSH / PULL / TURN / USE / KICK; the machine's four peg wheels are Euclidean (kick hammer, snare vent, hat coils, zap tanks); cartridges in the pockets are the kits | 3 |
| Dance | the melody | a dance-mat challenge (slow: at most eighths): arrows rise up four lanes (the chord's tones), caught steps are kept in the loop, the combo makes the melody lusher (shine, double, echo) and the chart busier; LIGHTS and SMOKE knobs | 2 |
| Jets | arps | vertical shooter: the squadron's sixteen aliens are the steps (shot down = on), the plane's altitude is the note a shot writes (a rung of the chord's ladder), its side the motion (plain, bounce, echo), three planes with THROTTLE and FLAPS macros each | 2 |
| Modem | noise and ambience | a data session to a BBS: terminal, front-panel LEDs, BAUD and ENCODING knobs, LINE, a two-byte packet (the 16 steps), AT command keys (ATDT, ATA, +++, ATH, ATZ); its own line synth | 0 chip voices |
| Office | the main percussion | a beige office: four machines (trash can = kick, stapler = hat, stamp = tom, shredder = snare), a calendar of 4 weeks × 8 days (a week a machine), each week's pace switched slower or faster (1 to 8 sixteenths a day, so weeks drift); knobs PAPER and INK, the room (corner, open plan, cellar), PRIORITIZE reshuffles; its own foley synth | 0 chip voices |
| Settings (Options) | (nothing) | the global parameters above, opened from the status bar (tap or pull down), not a home card | 0 |

That is 13 voices: 4 chip instances' worth, about 45% of a core at 32 kHz by the bench's numbers.
Whether an instance with fewer voices sounding costs proportionally less is measured in step 2; if not, apps share instances (4 voices each), and 22 kHz is the fallback.

The chord loop has two sources: a named preset chosen in Settings ("Arcade", "Night drive", "Boss fight", "Sunday"), and Arcade, which edits it bar by bar. Editing in Arcade copies the preset into the SIM.

## The incoming call

Now and then the phone rings: a ringtone in the key, on a phrase boundary, ringing for up to two bars wherever you are. The call screen slides over the current app with four buttons, and each one plays the next bars differently, live:

| Button | What the groove does |
| --- | --- |
| **Answer** | a fill: the drums and bass play a variation for a bar or two while the caller "talks" as a DTMF melody in the key, then the groove comes back on the one |
| **Drop** | a break: everything but the drums cuts out for a bar, then drops back in at once |
| **Speaker** | speakerphone: the whole mix goes through a narrow telephone band-pass that opens back up over the call, a build-up |
| **Mailbox** | the answering machine: the last beat repeats in halving slices (a stutter), then the groove carries on |

Not picking up lets the ringtone ring out as its own two-bar phrase. Settings sets how often it rings (never, rarely, often) and has a *Call me* button that rings now.
Everything a call does is pattern-level (sequencer events replayed, levels, one filter on the mix), not recorded audio, so it costs no RAM for buffers.

## The handset

- Held upright (240×320) with a status bar (master level as signal bars, CPU load as the battery, bar:beat, key and tempo) and a drawn home/back bar; BOOT is home too.
- The home screen is the mixer: icons pulse with their app's notes; tap opens, long press mutes, vertical drag sets the level.
- A SIM card is a saved groove (tempo, swing, key, scale, chord loop, every app's pattern, levels and sound): a few slots in NVS, a dice button for a random start.
- The RGB LED blinks on the beat in the colour of the app that played last; the light sensor is the master filter's cutoff and drifts the colours, a flash rolls a step (step 7b); a wire on GPIO27 is a theremin's antenna (step 7c).
- The hardware test stays in the firmware as a test mode: from Settings > About, or with BOOT held through the start screen, as fifth does.

## How it fits microcell

- **Library, pure and tested natively**: the shared groove (`groove/`: clock with swing counted in samples, key and seven-note scales, the chord loop, tracks and the SIM format; `mix/sum.h` sums the chips with a soft knee), the apps' music logic (dial sequencer, chord grid, Euclidean machine on `seq/euclid.h`, melody catcher, arp ghost, modem modes).
- **Library, drawn**: the picture chip (`ppu/`), an NES-like engine for the whole UI: 8×8 tiles of 2 bits, a 64-colour master palette, 8 + 8 palettes of four, two background layers and 64 sprites, rendered line by line into the cells that changed (no frame buffer); palette effects and tile wipes instead of costly transitions. The hardware test's `in/resistive_touch.h` and `out/audio_dac.h` as they are.
- **Device** (`devices/cellphone/`): the band (`band.h`: a chip a track on the groove's clock), the shell (`shell/`: the Memphis look on the picture chip, home, Options, About, the apps' screens), the CYD's panel and pins; the shell and band run on the computer too (`test/test_shell`, `tools/shell_walk.cpp`).
- **Releases**: the `cellphone/cyd` target (model 0, full flash only over the CH340). It gets a real version line in step 8.
- **cell-universe**: nothing until there is a transport (MIDI over Web Serial, BLE MIDI or a TRS jack on CN1's GPIO22/27). The device declares a control table anyway.

## Order of work

1. ~~Hardware and capabilities test~~ (done 2026-12-15).
2. **Shell** (PR #44; run on Sebastian's CYD 2026-12-15: six chips take 43% of a core, 860 to 880 µs of a 2 ms block on average, 1.36 ms at most, 9 voices sounding at most): home screen as mixer, app switching with a push transition, touch feedback, the Settings app, the shared groove, the audio task mixing several chips with the idle-off DAC, SIM slots in NVS, the hardware test as a test mode, and a measured budget with every app's voices sounding.
2b. **Interaction** (Sebastian after the first run): a game-style start screen; the calmer look (no Memphis confetti or zigzags); a sound on every touch, hold and release; apps untouched for a minute fade out and close, so the phone turns quiet; breaking the screen as a performance effect (a hold cracks the glass and glitches the mix, the drag around it is the crack's XY pad, liquid crystal oozes out, FIX SCREEN mends it).
2c. **Phone, sleep and the button bar** (Sebastian after the second run): the start screen silent at once; three big buttons along the bottom of every screen (back, home or FIX SCREEN, the screen's action); SLEEP on home plays a cadence (the fifth degree's seventh chord, then the tonic) and sends every app to sleep; the phone app: a DTMF keypad dials the bassline (digits are scale degrees, `*` accent, `#` slide, `0` a rest), CALL loops it, a wheels page sets cutoff, resonance, envelope and decay around the sound's preset (kept in the SIM, format version 2). Contacts (saved numbers) are not built yet.
2d. **Game first** (Sebastian after 2c): every musical feature has a game or gadget logic behind it, and the music is its byproduct: the phone dials numbers, the lab runs its machine, the modem opens a data session, Arcade's moves jump to chords, the jet's stick drives the arpeggiators. Musical names stay as values or subtitles (Options: *ROOT*, *NETWORK*). The phone now: a dot-matrix LCD (grid, ghosting, contrast wheel) as its only virtual screen, with no buttons on it; pages *NUMBER* and *DIALTONE* as keys under it; phone-style keys (ABC…); contacts on the SIM (STORE, hold a key to speed-dial; SIM format version 3); DIALTONE as two XY pads with the filter's response and the envelope's shape, and the line's waveform on the LCD. Everywhere: one line of tips over the button bar; cracks only in a screen's view-only part, two at most, closing partly when let go and opening wider when held again, dragging shifting the effect.
3. **Adventure** (the phone came first, in 2c): the lab (`src/shell/lab.h`). The concept's cellar painted on the desktop (`tools/lab_art.h`) and baked into flash (`tools/bake_scenes.cpp` writes `src/face/lab_scene.h`: 132 tiles copied into CHR-RAM when the lab opens); the four peg wheels are the drum track's knobs (`groove::wheel`, `wheelsPattern`), drawn into the surface as they turn; verbs LOOK, PUSH, PULL, TURN, USE, KICK and three cartridges (the kits); the scientist walks to what he works on; hammer, steam, sparks and flaring tanks fire with their voices.
3b. **Empty start** (Sebastian after 3): the phone starts with a new SIM every time, every voice empty; a groove is kept by saving it to a SIM slot and comes back by loading that slot.
4. **Arcade** (`src/shell/arcade.h`), a dig instead of the button grid (Sebastian's suggestion: four directions and an action on the spot, the environment to play with). The ground is the chord map: 14 columns of 16 px, two per degree of the network, and four layers down, one per chord kind (triad, seventh, sus4, sus2); every spot is a chord. FLAG writes the spot's chord into the bar playing now (`Settings::loop`, shared with every app); gems dug up write the CHORDS track's pattern and sound (stab, pad, off-beats); bugs (pumped four times) and falling rocks are the game around it. It draws on bank-0 tiles and sprites only, so it shares no CHR-RAM with the lab or the phone's panels.
4b. **Touch and mix** (Sebastian after 4): the touch sounds a short click and tick only; an open app plays solo and home is the mixer (`Band::solo`); icons on the bar's buttons; the phone's CLEAR; the lab's Tesla coils as two sliders for the kit's pitch and decay (`Track::slide`, SIM version 4, version 3 still read); every level starts at half.
4c. **Remaining apps, shared parts and Office** (Sebastian's brief after 4b): apps doze one at a time (12 s apart at least) on an eased fade; tempo 100; five SIM slots preloaded with grooves (NIGHT DRIVE, ARCADE, BOSS FIGHT, SUNDAY, DIAL-UP) until saved over; Options leaves the home grid and opens from the status bar (tap or pull down); real DTMF tone pairs on the keypad; MATE on speed dial 4; the Office app (`src/shell/office.h`, `src/foley.h`) as the main percussion engine: 4 machines × 8 slots, a pace per tray, PAPER, INK, ROOM.
5. **Modem** (`src/shell/modem.h`, `src/dialup.h`): a data session to a BBS on a terminal; AT commands as keys and effects (ATDT dials: dial tone, DTMF, ringback, the V.34/V.90 handshake squeezed into 16 sixteenths; ATA answers; +++ escapes to a carrier drone; ATH hangs up; ATZ retrains); BAUD (75 to 8000 symbols a second) and ENCODING (FSK, PSK, QAM, PCM, blended) shape random data, so the noise is never static; the packet's 16 bits are the NOISE track's steps (0 quiet carrier, 1 burst, held long); LINE clean, tuned to the chord, or static. Its own line synth replaces the noise chip.
5b. **Dance** (`src/shell/dance.h`): a dance-mat challenge, four lanes on the chord's tones; arrows caught write the MELODY track's steps, missed ones clear them; the combo sets the melody's form (`Band::setLush`: vibrato and release, unison, echo and PWM), and the chart's density follows the form; not soloed, the band is its backing and caught steps keep it awake; knobs LIGHTS (cutoff) and SMOKE (decay).
5c. **Jets** (`src/shell/jets.h`): sixteen aliens in formation are the ARPS track's steps (shot down: a star, a note on; a star shot: off; a diver ramming the plane puts a star out); the plane is the stick, its place the arp's shape and span (knobs 2 and 3, read by `groove::play`); three planes in the hangar (PROP, JET, ROCKET = the track's sounds) with their own THROTTLE and FLAPS macros (`Band::planeMacros`). Arcade gets its knobs too: LAMP (cutoff) and AIR (decay) under a shorter action button. Every app now has its own screen; the track editor is left only as the fallback.
5d. **Round 2** (Sebastian's ratings after 5c, 2026-12-16): an open app plays in front, the others in the background (`Band::focus`, a third as loud); the phone's own DTMF line as its default sound (`Keytone` in `src/line.h`) and the digit playing lit; the office as a calendar (4 weeks × 8 days), new foley (bin crash kick, shredder snare, stapler hat, stamp tom), rooms CORNER / OPEN PLAN / CELLAR, PRIORITIZE; the lab's KICK sets a wheel or a part's drum anew (`groove::setDrumVariant`, the high nibble of steps 0..3), holding a part breaks it (`Band::setBroken`), USE mends it; the dance much slower (at most eighths, 32×32 arrows, wide windows); the arcade's pad one cross, its sound played by the dig (LAMP depth, AIR, BUGS), two more gem styles (broken chords, harp runs), chords voiced close (`groove::voicedChord`); the jets' shots write rungs of the chord's ladder by altitude, the motion PLAIN / BOUNCE / ECHO (`groove::arpNote`, `arpMotion`).
7. **Incoming call** (`Band::ring`, `pickUp`; the shell's CALL screen): rings from the next bar, two bars, a ringtone on its own chip; ANSWER a fill (the caller's mumble, a snare roll into the one), DROP a break, SPEAKER a telephone band-pass opening up, MAILBOX a beat repeat in halving slices (steps replayed: no audio buffer); CALLS in Options, CALL ME.
7b. **Light and contrast** (Sebastian's round 2, changed after his run on 2026-12-18): the light as the master filter's cutoff and the colours' drift (`Shell::light` within the range seen lately, `Band::setLight`, `Ppu::setHueDrift`), a flash rolls the step for a beat; the LCD's contrast wheel as the mix's tone (`Band::setContrast`: low-pass when washed out, drive when hard).
7c. **The antenna** (Sebastian, 2026-12-18): a wire on GPIO27 (the CYD's one free captouch pin, T7, on CN1) read by the shared `mc::in::TouchAntenna` (`sig::Proximity`: a baseline with hands away, the learned rise of a touch, closeness 0..1), bends the pitch like a theremin (`Band::setBend`, up to an octave: the open app's track if it plays notes, else all four that do; `Keytone::setBend` for the phone's line); the signal bars show it. The hardware test's CN1 jumper check became the antenna check.
7d. **Cleanup and macros** (Sebastian, 2026-12-18): every control a macro (`mc::chip::Macro`, `Patch` in `chip/macro.h`: a preset plus up to eight macros, each turning several parameters, summed, clamped and written to a chip); each app's three sounds and its knob, slider, antenna and crack macros in one table (`src/sounds.h`), using more of the chip (ring and sync modulation, wavetables, arpeggios, unison, sweeps, crush); the antenna and the broken glass each app's own (two new glass effects, ring modulator and tape warble; a crack breaks the app's voice too); the lab's cartridges HOT / ION / GOO change the machine's colours and sound; the jets' arpeggios faster; the phone's DTMF line an octave lower; a ringing call ducks the band and is louder; POWER instead of SLEEP (silence, the start screen); the bar's buttons as hardware keys; home's top a four-colour LCD (`Ppu::setBgPaletteAbove`, a palette split by row); the modem's monitor, status line and lamps; the phone in its own class (`src/shell/phone.h`) and the track editor (the fallback no app used) gone.
8. **Release**: a version line, flasher text, a short how-to-play in the README.

Each step is one pull request, run on Sebastian's CYD before the next one starts.
