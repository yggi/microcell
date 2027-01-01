# fifth

The DAW-less brain on an **M5Stack Tab5** (ESP32-P4, 5" 1280 × 720 touchscreen). It grows out of companion: the Launchkey stays the hands, the Tab5 adds a screen, a USB host with room for a hub, a USB MIDI device port to cell-universe, a stereo codec and a 6–24 V input. The proposal it follows: [Tab5 as the central brain](https://claude.ai/artifact/Yau6GC9yAj77bWMFyjKqbq).

fifth has two modes in one image. **The brain** runs companion's engine (the library's `brain/`: clock, eight tracks, keys, the Cells loop, the gear on bus A, B and C, more on bus D, the Launchkey's pages and the controls) on the Tab5's ports, with the screen as its face. **The hardware test** checks every part the brain needs, on screen, one by one; all 17 checks passed on a Tab5 (P4 v1.3, ST7121 panel) on 2026-12-14. The plan it follows: [fifth: plan for the real firmware](https://claude.ai/artifact/P5DH5NkmftGU3phvnDwh47).

Hold the screen while fifth starts to run the hardware test; *Hardware test* on the brain's Settings screen does the same, and the test's header (*tap here to leave*) goes back. The mode is kept across restarts.

## The brain

| Port | What it carries |
| --- | --- |
| Bus A (Port A, Unit MIDI) | the SAM2695 and the Unit MIDI's DIN out, as on companion; opened the way round the hardware test's *Swap Port A* left it |
| Bus B (M5-Bus G6) | the LiveTrak L6max's TRS out, as on companion |
| Bus C (M5-Bus G52) | external gear's TRS out, as on companion |
| Bus D (M5-Bus G17) | a second TRS out for external gear, fifth's own: a track's route `D`; companion has no such port |
| USB-A | the Launchkey MK4 over TinyUSB's host: the first MIDI device, a Novation one first; its pages are companion's, and one more for [scenes](#scenes-on-the-launchkeys-pads) |
| USB-C cable "fifth" | MIDI clock out (with bus B, C and D) |
| USB-C cable "fifth Config" | the configuration port: NRPN and SysEx of the microcell control protocol (identity model 6, the brain's controls at companion's NRPN) |

The brain runs in a task of its own on core 0, every millisecond; the clock ticks in esp_timer's task, as on companion. The screen runs on core 1 and reads a snapshot the brain task writes every 20 ms (every control's value, the active track's steps, the track labels).

The screen is a face in cell-universe's DeviceFace shape, `layouts/face.json`, compiled in as `src/face_json.h` (`tools/fifth_face/embed.py` writes it; a test fails when the two differ), read at boot (the library's `ui/face.h`) and drawn by `src/face_view.h`. Along the top, the screen does what the AtomS3R's did: transport and tempo with the beat, MIDI on each port (U the controller, A B C D the buses), the Cells badge, the active track with its route's colour and its sound, the transposition (lit while the keys transpose) and the value changed last; beside it Play, Record, Tempo, Swing and Panic. Below, a key a page: *Play* (the tracks, the active track's steps, a keyboard), *Touch* (a scale's notes under the fingers, below), *Sound* (the instrument editor: the active track's sound picked from the SAM2695's GM families and patches, its drum kits on channel 10, or an external instrument's program and bank by number; volume, pan, reverb, chorus, the filter as a curve (cutoff and resonance one handle), the external macros, transposes, scale lock, mute, solo), *Tone* (the envelope as a curve, attack, decay and release each a handle; the vibrato as a curve, its delay one handle and its rate and depth another; glide, expression, and a keyboard to hear it), *Steps* (a melodic track's steps as a piano roll, a drum track's with their velocity, locks and ties and its sixteen lanes, a tap writing the chosen lane's note; a step held for note-edit or its details (below); the track's length, rate, swing, gate and probability bias; rotate, copy 1-16 to 17-32, clear the lane or all), *Euclid* (the track's lanes as a strip of keys, eight or a drum track's sixteen, each with its hits: a tap chooses one, a hold mutes it; under it the chosen lane's steps, sixteen to a row as on Steps, with the playhead and a tap flipping one; its steps, pulses, rotation, gate, probability, mutation, arp or velocity and rate; the probability, accent and new lanes' defaults of all lanes), *Cells* (the piece's bars: the one playing, the loop window; a bar held jumps there and loops it, let go plays on; bar, loop length, mute, transposes, cue reset), *Mixer* (the eight tracks' faders, pans, mutes and solos), *L6max* (its eight strips), *FX* (the SAM2695's reverb and chorus, the Circuit's filter, and the performance effects: the tracks they reach, reverb and chorus throws, dark, vibrato, the rolls and kill, a tap latching, a hold playing while held), *Keys* (root, scale, lock, when transposing takes effect, the Cells loop, the L6max's channel), *Routes* (each track's route, channel, program, bank). Controls bind by NRPN to fifth's own controls; a binding with `"follow": "track"` is the active track's, so the Sound and Tone pages edit whichever track is chosen. An enum shows its option's name, a pan C, L or R. The manifest carries the same face as `"layouts":{"face":...}`, so cell-universe draws these pages too (fifth's own types, `tracks`, `steps`, `program`, `perform`, `drums`, `euclid`, `cells`, `encoder`, `action`, as labels). A touch is queued as an action the brain task applies: a control set (as one from the configuration port), a step toggled, a track chosen, a pad of a bank's page pressed or let go (the performance effects are the FX bank's pads), a key played as the Launchkey's keybed plays it (on the active track, transposing or recording as it does), an encoder of the Steps, Euclid or Cells bank turned (an `encoder` node names its `bank` and `enc`; a drag of 14 px, up or right, is one detent, each sent as the Launchkey's relative turn), a step's lock, a tool (an `action` by its id); the names are `src/face_names.h`'s, and `tools/brain_touch/run.sh` checks each touch changes what the controller's would. Knobs follow a finger from where they were, up or right for more (a short knob is a bar; one that goes both ways from its middle, a pan, one below zero or one whose `view` is `bipolar` (the Circuit's filter), fills from the top); a fader slides from where it is, and a tap on its track goes there.

Each control tells a tap from a hold and a drag (the library's `ui/gesture.h`, which cell-phone's shell can share): a bar along its top fills while a hold comes. What a hold does is the node's `hold`: `reset` (a knob's and a curve's default: the value back to its default), `mute` (a track key: its volume shows as a slider, to be slid; let go where it was, the track is muted or let sound), `confirm` (an action that cannot be undone, outlined red: a tap says *Hold to do it*, a hold does it; *Clear lane*, *Clear all*), `none`; a step held is edited (below). How a knob is drawn is its `view`: `spinner` (a minus and a plus, a tap one step, held again and again and faster; a drag from anywhere on it slides the value; channels, programs, banks, length, root, scale), `slider` (a track with a minus and a plus: a tap on a half is one step, a drag slides it; tempo, swing) or `segments` (every option of a short list side by side; the routes, when transposing takes effect). A `curve` node draws a shape from several controls, each binding's `role` saying which (`lowpass`: cutoff, resonance; `envelope`: attack, decay, sustain, release; `vibrato`: rate, depth, delay; the shapes are the library's `ui/curves.h`, cell-phone's DIALTONE pads draw the same), and is played by dragging its handles. `format: "note"` shows a value as a note (48 is C3). Colours follow the family's wheel (the library's `color/wheel.h`, `ui/theme.h`): a dark grey ground with bright greys on it, low dark and high bright; hue is direction, a thing's angle on a ring (a note's pitch, 30 degrees a semitone, C red, D orange, E yellow, F green, G blue, A violet, B pink, as cells and ChromaField place pitch; a page's place among the pages; a route's); saturation is specificity: a note fully saturated and as light as its octave is high, a route or a port clearly coloured, a page a wash, a switch grey with a tint of its page. Each page has its colour (its choice's `tint`, the wheel's wash at its place), and a node may have its own: `"#rrggbb"`, a point on the wheel (`"@angle/saturation/lightness"`, the last two in percent: `"@150/62/56"`) or a hue of the picture chip's palette by name (`ui/hues.h`: `amber`, `violet.deep`), cell-phone's colours. Text too long for its control is set smaller, then cut short with `..` (`ui/text.h`). `test_face` checks each view, hold and role is one the screen knows; `tools/fifth_face/touch.sh` plays each kind of control with a finger on a computer and checks what it asks of the brain. Each control is drawn again only when what it shows changed, into a back buffer in PSRAM, and copied to the screen whole, so nothing shows half drawn. `tools/fifth_face/run.sh` draws the pages on a computer; `screenshots/` (the homepage's gallery) are some of them. The header shows the USB ports, the song playing, *Songs* and *Settings*.

**A track key is its volume too**: a tap chooses the track (as the finger lifts), a finger that slides on it, at once or after a hold, up or right for more, sets that track's volume without choosing it, and its volume is the bar along its bottom.

**Magnify**: the control a finger works on is drawn large while it does, and goes on release (after 150 ms, so a tap shows none). How is the node's `magnify`, else its kind's (the library's `ui/magnify.h`): `ring` (a knob: a dial round the finger), `track` (a fader, a slider, a track key's volume: the very track the finger slides along, its cap under the finger, its value beside it), `words` (a spinner, an encoder, a segmented knob, a step, a step's lock: its name and value clear of the finger), `none`; a curve marks its own handle: the axes it slides along, and the envelope's attack, decay and release each slide on a horizontal axis a third of the field wide. A value slides the way the finger first goes, up or right for more (a fader and a slider along their own track), and every value is in reach wherever on the screen the control lies (`ui/slide.h`): the way to each end is shortened to the room on that side, and a finger held at the screen's edge (its last 2 mm) keeps the value running.

**A finger's size**: the screen is 5" across, 11.56 pixels a millimetre (`src/screen.h`), and everything touched is at least 6.5 mm each way (`ui/finger.h`'s `FINGER_MM`; sixteen steps across the screen are 6.8 mm each). A finger between two controls, or on the frame round them, means the nearest, so a control answers over its half of the gap too. `tools/fifth_face/fingers.sh` measures every target of every page by asking the hit test itself, and CI fails when one is smaller. Piano keys and a melodic pattern's steps past sixteen are let through: the black keys and the details' keys are about 4 mm wide, a column of a 32-step piano roll 3.3 mm. So are *Touch*'s sixteen drums, 6.3 mm each, and its notes when they lie up the surface, 3.2 mm.

A step's helper shows its note and gate. Play and Record are one key each (`view` `play` and `record` on a switch): the key is the indicator, lit while it plays or records, pulsing on the beat. The keyboard has octave keys either side with the octave between them (-4 to +4); on a drum track it is sixteen pads (2 by 8, General MIDI's kit notes, on channel 10). Keys and pads light when the controller plays them. Up to six fingers play keys at once, each its own note; a finger slid off a key lets it go and plays the next. A track key shows its state: a small grid when it has steps, a ring when it has Euclid lanes, M and S when muted or soloed, a bar along its bottom as long as its volume, lighting with its notes while it plays. A melodic track's steps are a piano roll: a column a step, a row a semitone (the pattern's notes and at least an octave), each note a bar in its colour as long as its gate or across the steps it is tied over, the keys on the left in their colours; a drum step shows its velocity, its tie as a band. The step playing lights its notes on the keyboard (its drums on the pads), in their colours. A tap toggles a step, a drag left and right sets its gate and then its tie (24 px a detent), up and down its note (18 px a semitone; on a drum track, its velocity). A tie holds over the rests after it up to the next step that plays, never past the pattern's end. **Note-edit**: hold a step (0.4 s) and play keys, on the screen with another finger or on the controller: each toggles its note in the step (a drum pad its drum), sounding while held, and the keyboard shows the step's notes; let go and the keys play again. A step held and let go without a note toggled opens its **details** over the controls below the steps: its notes on keys of their own (a key toggles its note, as do the screen's other keys and the controller's), its locks (pitch, velocity, gate and ties, probability, cutoff, resonance, FX, ratchet; each slid up or right for more, 14 px a detent), its name, which switches the step on or off, *Clear locks*, *Clear step*, *Done*. While they show, a tap on another step opens that step's details instead of toggling it, a tap on the same step switches it on or off, and a step slid or held is opened too. A step switched off keeps its notes, gate, tie and locks: they show grey, in the details and among the steps, can still be set (a lock or a note taken away leaves it off, a note added switches it on), and come back when it is switched on. The details close after 5 s with nothing done to them (a line along their top shows the time left), with another page, or with the track (the brain task's `DETAILS_MS`; mc::brain::Surface::setEditStep is the note-edit, `tools/brain_touch/run.sh` checks it). With *Follow the controller* on (Settings, prefs `follow`, the default), turning the Launchkey's encoder bank to Sound, Tone, Steps and so on turns the screen to that page.

### Touch

*Touch* is one surface that plays, after Korg's Kaossilator, and shapes, after its Kaoss Pad. Each of its two ways, across and up, sets one of `TOUCH_AXES` (`brain/touch_rows.h`), chosen apart: *Notes*, *Chords*, or a value (cutoff, resonance, reverb and the SAM2695's reverb time, chorus and its depth, vibrato, attack, decay, release, pan, expression, volume, the roll, an external track's macros, the L6max's two sends). What sets the way up stands at the surface's left, what sets the way across under it, each on a plate in the colour of its axis, as its line, its mark and its name on the surface are.

**Notes** are the root and scale of the *Keys* page side by side, *Range* octaves from the root of an *Octave*, never more than sixteen: one octave chromatic, two of a seven-note scale, three pentatonic. Up the surface there are at most eight. On a drum track they are its sixteen drums. **Chords** lie over the notes in four zones, from the plainest to the fullest, in the scale's own steps: *Thirds* (the note, its fifth, the triad, the seventh), *Rich* (triad, sixth, seventh, ninth) or *Open* (fifth, sus2, sus4, 7sus4). A pentatonic scale takes its chords from the major scale it lies in, a chromatic one a dominant's on each note (`keys/chords.h`). Chords without notes play on the octave's root; drums have none. With either on a way, up to six fingers play, and the one that moved last sets the other way's value; with neither, one finger sets both values.

**Values** are laid over the tracks' own, which do not change: they spring back when the last finger lifts, to the mark at the edge (a performance effect's throw held there comes back as the throw). Each way *reaches* the active track, the tracks the performance effects reach (the *FX* page), or all, settled when a finger comes down; the reverb time and the chorus depth are one each for all of the SAM2695, the sends are the L6max channel's used last, on the controller or the screen. The roll repeats the pattern's last 1/4, 1/8 or 1/16, none in the first quarter of its way. The macros' CC 80 and 81 never go to the SAM2695, which reads them as its effects' types. fifth only hears what it sent: an aux turned on the mixer itself goes back to the value fifth last set, 0 at first. All of it is MIDI to the gear, no audio runs through fifth, and a port gives at most half of its 3 bytes a millisecond to the finger, so with *All* a value takes about a tenth of a second to reach every track. A step's lock on the same sound gives way to the finger.

The **ground** says what the two ways are: notes are columns in their pitches' colours, chords bands that lighten as they fill, a value a glow of its axis' colour that grows its way, and any two lie over each other. A note that sounds lights its column, from wherever it is played, so a chord shows its notes.

**Presets**: twelve keys over the surface, each on the ground it plays on. A tap recalls one: both ways, their reaches, octave, range, chords, beat, hits, length and the loop's length. They start as *Notes* (cutoff up), *Chords*, *Filter* (cutoff, resonance), *Space* (reverb, reverb time), *Chorus*, *Vibrato*, *Envelope* (attack, release), *Roll* (cutoff up), *Macros*, *Sends* and two of one's own. A dot on the chosen key says that its settings were changed since. Held, a key asks whether to save what is set there under a name, or to bring the built-in one back. They are fifth's, not a set's: `/touch/presets.json` on the card holds those that differ from the built-in ones (`brain/touch_presets.h`), and a set brings its own settings whatever the presets are.

*Beat* repeats the held notes, from 1/4 to 1/16T: on the clock's grid, swung as the steps are, while it plays, from the touch while it stands. *Hits of 16* spreads so many over sixteen repeats (Euclid's mask), *Length* is how long each sounds (100 % to the next hit). *Hold* keeps notes and values when the fingers lift, until the next touch, Hold off, a set loaded or Panic; the notes also go with another track. Under a preset without notes the held notes play on, so a chord can be held and then filtered; held values go with their axis.

*Motion* loops what the finger that moved last does, notes and chords too, over 1, 2 or 4 bars (*Loop*), a place for each of the clock's 24 ticks a quarter note: on the bars while the clock plays, at its tempo while it stands. Its path shows on the surface. Where the finger was off the surface nothing sounds and the values are back, or with *Hold* all stays where it was. Drawn longer than its length, the last time round stands; another preset, axis or reach takes the same path; a longer length repeats it. It goes on on other pages, until the next touch draws a new one, Motion off, a set loaded or Panic; with notes it belongs to its track, and another one chosen ends it. A set keeps the motion going round (`"motion"`: its path, the tracks each way reaches, its L6max channel, its track).

The notes go in as the keybed's do: with Record on they go into the active track's steps, each pass adding, and a step takes the cutoff, resonance or reverb laid there along as its lock. Like the keys they sound untransposed. The settings are fifth's own controls (NRPN 0x050 to 0x061, `brain/touch_rows.h`), so songs keep them; the L6max's auxes are controls of their own (`l6.ch1.aux1` and so on, NRPN 0x300 + 8 x (channel - 1) + 4 and 5). The library's `brain/touch.h` takes the fingers, `touch_notes.h` plays, `touch_shape.h` lays the values, `touch_gear.h` says what goes to which gear, checked by `tools/brain_touch/run.sh`. In the face, a node's `when` shows it only while a control has one of the values named, and its `way` says which way of the surface it sets. Not yet run on a Tab5.

### Songs

What fifth plays is always a song: clips put together as scenes, the scenes in an order (the family's contract, [contracts/song](https://github.com/yggi/music-commons/tree/main/contracts/song)).
A clip is what one track plays: steps with their length, rate and Euclid lanes (`microcell-pattern`), or notes at any time (`microcell-notes`), which a computer sends.
A scene says which clip each track plays and for how many bars, and may set controls of its own; a track it gives no clip is silent.
A scene starts on a bar line alone, its controls set before its first notes. A clip starts again with its scene, goes on from where it was (`resume`), or runs on all the time (`free`).

**The *Song* page** has the order along the top, the scenes under it, what each track plays with how far it is, and six keys.
A tap on an entry or a scene goes there: once the scene playing has had its bars, or at the next bar line where *A scene starts at* says so; at once while the song stands. The next one is outlined.
A scene the order doesn't have plays by itself and comes round until another is chosen.
The screen above says the scene, its bar and what comes next. *The song* keeps the scene going round (*stays here*) or goes on with the order (*plays on*). A song without `laps` goes round and round; one with them ends, and Play starts it again.

**Making scenes**, while the song plays or stands:

- *New scene* makes one of what plays now, the muted tracks off in it, and the song is in it from then on, nothing starting again. It comes round until it is put in the order.
- A track's clip has two halves: its name chooses the track, its notes put the next of the clips it plays anywhere in the song there, then off. It is heard from the next bar line.
- *Bars* is the scene's length. *Cut in two* makes a scene of its own of the rest from the bar playing on; the song sounds as before, the order has both.
- A scene held is renamed or removed; one that plays is played to its end first.

**The order**: the plus puts the scene playing at its end, *Repeat* is how often the entry playing is played, an entry slides along the strip to another place, and held it is taken out.
With Record on, the order is written as scenes are played, each to its end; once Record or the song stops, and a scene was chosen by hand meanwhile, fifth asks whether what was played is the order now.

#### Scenes on the Launchkey's pads

Sequence has a fourth bank here, *Scenes* (encoder ▼ from Cells; the screen follows to the *Song* page).

| | |
| --- | --- |
| A pad | goes to its scene, as a tap on the screen does: after the one playing, or at the next bar line where *A scene starts at* says so |
| Func + a pad | the other way round, this once |
| Pad ▲ / ▼ | the sixteen scenes before, and after |
| Encoders 1 to 4 | the scene's bars, how often its entry is played, along the order, the active track's clip |
| Hold `>`, top row | new scene, empty scene, to the order, cut in two, stay in this scene, start at the next bar; and once an order was recorded, keep it or leave it as it was |
| Hold `>`, bottom row | each track's next clip (Func: the one before), then off |

A pad has its scene's colour on the screen: near white while it plays, blinking while it was chosen and waits, brighter than the rest where it comes next.
The display says the scene, its bar and what follows. With Record on, the pads write the order.
Companion plays no songs and has no such bank (`Surface::attachScenes`).

**What is edited while a song plays stays in it.** Steps and lanes belong to the clip that plays. While *Vary* is on, a clip other scenes play too is left as it is there and the scene playing gets a copy of its own; off, it changes in all of them (*Vary* says how many scenes play the active track's). A control a scene sets itself changes in that scene, any other in the whole song. Something put on a silent track becomes a clip of the scene playing.
A track that plays a clip of notes plays steps put on it beside them, but they are gone with the scene and not saved.

**Songs on the card** are folders, `/songs/<name>/`: `song.json`, `clips/<id>.json`, `instruments/<name>.celb` for the cells instruments in slots that its tracks play, and `processors/<name>.celb` for the [chains](#chains) its tracks' notes pass. A song that brings one no slot here holds has it put in a free slot as it is loaded, also where one has its name and sounds otherwise.
`song.json` names a track's chain in order (`"processors":{"t1":[null,"Arp"]}`, null a link its controls say, as the track's own steps), so a song keeps its chains on another card, where the slots have other numbers (`brain/song_chains.h`).
The song playing is kept in `/songs/.playing/`, the files that changed every 5 s, and plays again after a restart.

**Sets** saved before there were songs (`/sets/<name>.json`, `brain/set.h`) are listed after the songs in the Library and open as a song of one scene whose clips run on, so they sound as they did. They are never written or erased; saving one keeps it as a song.

The library's `brain/conductor.h` says what plays at each bar line, `song_player.h` plays it on the tracks and changes it while it plays (`song_edit.h`), `song_shelf.h` keeps it on a card; `tools/brain_song/run.sh` plays the contract's songs on the brain and hears each note. Not yet run on a Tab5.

The card must be FAT32 (Arduino 4.0 reads no exFAT); the Library says so when none mounts. A face in `/layouts/face.json` on the card replaces the built-in one at boot, if it reads and stands (the manifest keeps the built-in one).

A host reaches the same files by path over SysEx 52 to 5F on the Config port ([protocol](../../docs/control-protocol.md#files), `src/card_files.h`): songs, scenes, sets, patterns, patches, the touch presets and the layout, listed, read, written and erased. A file is taken only where fifth's own reader takes it; touch presets that arrive play at once, a layout at the next start, the rest when it is loaded. cell-universe's Card page backs the card up and puts it back. The card's work, a host's files and the cells slots' writes, is done by a task of its own (`card`, core 1), so the brain's task answers the controller and the screen meanwhile.

### The Library

*Library* in the header is where everything fifth keeps is loaded, saved and started anew: a tab each for songs, scenes, patterns, instruments and the Touch page's presets, and on each the same list, the details of the one chosen and the same keys. *Patterns* on the Steps page and *Patches* on the Sound page open it at their tab.

| | Load | New | Put back | Kept as |
| --- | --- | --- | --- | --- |
| Songs | all that plays | an empty song | | `/songs/<name>/` |
| Scenes | a scene beside the song's own, gone to like any other | an empty scene | takes it out again | `/scenes/<name>/` |
| Patterns | the active track's steps, length and rate | no steps | the steps before | `/patterns/<name>.json` |
| Instruments | the active track's sound | the instrument's default | the sound before | `/patches/<what plays it>/<name>.json` |
| Touch | the pad's settings | the built-in one in its place | the settings before | `/touch/presets.json` |

The line over the list says what plays now, which is what *Save as new* and *Save over it* keep. *Save as new* asks for a name on an on-screen keyboard, *Save over it* asks before it overwrites. A load leaves the Library open, so the next can be tried while the music plays.

- **A song** replaces the one playing, so where that has changes not saved, fifth asks to save it first. *New song* then asks whether the instruments stay, or all sounds and settings are as new; a track's route and channel, how it takes the keys, and the L6max stay either way. It has one scene of four bars, and what is put on a track is in it.
- **A scene** by itself is a song of one, in the same files (`songedit::alone`). Loaded, its clips go on the tracks they were on and get names of their own; the tracks keep the sounds of the song they come into.
- **A pattern** is a track's steps without its sound (`"format":"microcell-pattern"`, version 1, the library's `brain/pattern.h`); a track's Euclidean lanes stay as they are. Five come with fifth: Four on the floor, for a drum track, Bassline, Chord pad, Arpeggio and Melody.
- **An instrument** is one track's sound, a patch: its program and bank, reverb and chorus sends, filter, envelope, glide and vibrato, and external gear's two macros. Its level, pan and expression stay the mix's, its route and channel the rig's. The list starts with the default of the SAM2695's instrument the track plays, then those saved for what plays the track: `sam2695`, `sam2695-drums`, `external`, `cells` or `chip`.
- **A touch preset** has one of twelve places. A preset held on the Touch page is saved over or put back as built in, too.

A kind is a row of `KINDS` in `src/brain_mode.h`: what it lists, says, loads, saves and starts anew; `src/library_view.h` draws them all alike.

```json
{"format":"microcell-patch","version":1,"name":"Dub bass","for":"sam2695",
"set":{"bank":0,"program":38,"reverb":20,"cutoff":41,"resonance":82}}
```

`set` names a value by its control id without the track (`t3.cutoff` is `cutoff`), as a cell-universe [layer](https://github.com/yggi/cell-universe/blob/main/docs/decisions/210-layer-pages-values-by-address.md)'s `set` does with the page and the track before it: `"[[devices/fifth]].t3.cutoff": 41`. fifth writes every value; a file written by hand may leave some out, and the instrument's default fills them.

**Defaults.** Each of the SAM2695's 128 instruments and five drum kits has a default (`brain/patch.h`, `defaultPatch`): filter, envelope, glide and vibrato as the ROM has them, and a reverb and chorus send chosen by family (a bass almost dry, a pad wide). They follow convention and have not been tuned by ear on the chip. Choosing another instrument, on the screen or with the controller's program and family encoders, brings its default, so the last instrument's filter does not stay on the next. A program set from the configuration port, by a set or by a patch is that number alone. `tools/brain_set/run.sh` checks both.

The clock: the RX8130 keeps two BCD digits of the year, and after its backup ran down it can hold a valid-looking date that is none (2080, the fourth run). A date before the build year or 20 years past it is set to the build time at boot (`src/rtc_clock.h`).

Not yet: the DIN ins (Port A RX, M5-Bus G7) and the music cable's input do nothing in the brain; the clock pulse on G16 is the test's alone. The brain, its face, sets and the app ran on a Tab5 on 2026-12-15; the Sound and Tone pages, the faders, the performance pads, the keyboard and the Steps, Euclid and Cells pages have not yet.

## Engines

fifth's own sound will come from engines it runs, chip and the cells interpreter, reached by route as the gear on its cables is ([plan](https://claude.ai/artifact/D5VUxiGTG6FwKNf6GAPoGX)). The library's `engine/` holds what they share: an engine's interface, a port the voices send to (each message stamped with the frame it is due at and queued for the audio task), and the stage that renders its engines, applies each message at its frame and mixes them to stereo. `src/audio.h` runs the stage on core 1 and streams it through M5Unified's speaker. The brain's Cells route (`CEL`, route 5) plays fifth's own cells instruments on it ([plan](https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj), step 2):

- A track on the Cells route sends to port E (`src/cells/parts.h`), which gives each MIDI channel a part of its own, up to 8; a channel past them is refused.
- The track's program picks the instrument: the 32 built-in ones first ([below](#the-built-in-cells-instruments); `src/cells/instruments.h`, written by `tools/cells_instruments.sh`).
- Each part is a `mc::cells::Engine` in the stage's slot of the same number, all of them one group sharing 16 keys at once; its instrument is built on core 0 by a task of its own, in PSRAM (`src/cells/sound.h`).
- A block that takes more than 85 % of its time lets the oldest key of the group go, and a second of blocks in time gives it back, so a busy part loses a note, never the sound.
- Volume and pan set the part's place in the mix; the speaker starts with the first message a track sends on the route.
- With headphones in the jack, the Cells and Chip routes are heard there alone: the codec plays both at once, so `src/audio.h` reads the jack every 50 ms and switches the speaker's amplifier off, and on again once they are unplugged (`src/jack.h`).

The cells bench on a Tab5 (2026-12-31, `tools/cells_bench`, env `p4`): a note costs 1.5 % of core 1 (a kit's 3.7 %), a voice 2 to 9 % more, PSRAM as fast as internal RAM; 20 to 32 notes of one instrument fit half the core. - Programs 64 to 127 are slots a host fills over SysEx 70 to 7D on the Config port (lib `cells/library.h`, `src/cells/slots.h`), kept on the card as `/cells/<slot>.celb`; the manifest's `cells` block says so (bytecode, dictionary, profile 4, 16 voices, bank 1, slots 64 to 127) and its `engines` names the built-in ones, so cell-universe's Slots and "Send to a device" reach fifth as they reach protocell. A slot written anew is built again on every part that plays it. Without a card nothing can be sent, and the built-in ones still play.

The brain's Chip route (`CHP`, route 6) plays the chip, as ChipCell has it, on the stage's last slot (`src/chip_sound.h`, lib `chip/engine.h`; [plan](https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj), step 3):

- A track on the Chip route sends to port F, one chip of four voices shared by every track on it.
- On channel 10 a note is a hit of chip_rhythm's kit and a program its kit's preset; on any other channel a note is chip_melody's and a program its preset. Volume (CC 7) is the chip's; pan isn't read yet.
- The chip runs at the stage's 48 kHz (`MC_CHIP_RATE`, lib `chip/osc.h`); ChipCell keeps 32 kHz, and the chip's tests run at both.
- The manifest's `engines` names chip_melody and chip_rhythm beside cells, on banks 2 and 3 of their own (the route, not the bank, chooses the engine on fifth).

Knobs ([plan](https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj), step 4):

- A track has eight knobs of its own, `t<n>.k1` to `t<n>.k8` (NRPN 0x200 + 0x20 x track + knob, lib `brain/controls.h`). On the Cells route a turn is CC 70 + knob on the track's channel, and its part turns its instrument's knob; on any other route it sends nothing.
- A turn before the instrument is built is kept until the track's next program, so a set or a patch that sets the program and then the knobs is heard as it says (`src/cells/parts.h`). Once built, where its knobs are is written back to the track, so the screen and a saved set say what is heard.
- The Sound page's *Engine* key shows the current track's route (SAM, L6M, EXT, A+C, D, CEL, CHP), and a tap moves it to the next one. Solo, which it replaced, is still on the Mixer.
- On a Cells track the Sound page picks the instrument by family (Keys, Bass, Lead, Pad, Stab, Pluck, FX, Kits: `src/cells/families.h`) and name. *Card* lists the slots that hold an instrument, eight at a time, with *More* when there are more. On a Chip track it lists the chip's twelve melody presets, or its six kits on channel 10, by name.
- Every cells instrument plays at one level, the chip's: each is heard once as it is built (a probe note, or a kit's kick, snare and hat, `mc::cells::Loudness` in lib `cells/loudness.h`) and its part set so that the probe's RMS is `TARGET` (`src/cells/sound.h`) at a full fader. That holds for an instrument a host sent as for a built-in one. The stage bends the mix above .6 of full scale instead of cutting it there (`Stage::setSoft`).
- On a track on the Cells route the Sound page shows the instrument's knobs 1 to 4 in place of reverb, chorus, the filter and the macros, and the Tone page knobs 5 to 8 in place of the envelope, vibrato, glide and expression, each named as the instrument names it (`layouts/face.json`, `sound-cells` and `tone-cells`, an `instead` that follows the track's route). The `7D` answer gives cell-universe the same knobs on the same controls.
- Port E reads no GM sound controller (its gear is `tonelessGear`), so a track's cutoff or attack never turns a knob there.
- The chip reads the GM sound controllers as the SAM does: the Sound and Tone pages' cutoff, resonance, envelope, vibrato and glide move chip_melody's preset about its own values, 64 being the preset's.

Patches (step 4): a track on the Cells route keeps its sound as a patch for `cells`, its program and knobs `k1` to `k8`, with the instrument its program played named beside them (`"instrument":"electric_piano"`); a load finds the program that plays that instrument now, the built-in ones first, then the slots, and refuses with its name where none does. A chip track's patch is for `chip`: its preset and the Sound and Tone pages' tone, which a preset chosen by hand puts back where the preset has it. Their folders are `/patches/cells/` and `/patches/chip/`. `test/test_set/patches.txt` holds one patch of each kind, as fifth writes it; cell-universe's translation to layers is held to the same file.

Processors (step 5):
- Every track's notes pass a chain of up to three cells processors before its route's gear, whatever that is (`src/cells/chains.h` over the library's `cells/places.h`). Each processor's notes are the next one's keys, and the last one's go to the gear on the track's route and channel. Keys come from the controller, the screen and fifth's own sequencer alike.
- Links `t<n>.p1` to `t<n>.p3` (NRPN 0x200 + 0x20 x track + 8 + link) are each the slot of a processor a host sent, 64 to 127 among the instruments' slots; 0 is none, and a track whose chain is empty plays as before. They are kept in sets.
- The manifest says so: `"plays":["instrument","processor"]` and `"chains":{"links":3,"control":"t{track}.p{link}"}`.
- The cells loader's task builds them in PSRAM, a planner task on core 0 lays their notes ahead, and the brain's task plays them every millisecond, timed to the clock's ticks.
- A link of value 1 plays the track's own steps and its Euclidean lanes in cells' Lanes instead of a slot's piece (step 6, lib `brain/track_cells.h`): the steps the first lane, each Euclidean lane one after it, on a clock of its own. It plays them by the clock, over no key, so fifth's sequencer's notes for the track become its keys and no longer sound. Its notes are transposed, scale-locked and muted as the sequencer's are. Every 50 ms the steps and lanes are checked for a change, made by hand, by a set or by a song, and the piece is rebuilt beside the one playing.
- It carries each step's notes, velocity (of its first note), gate, tie, probability and ratchets, and the track's length, rate and swing. It sends the steps' cutoff, resonance and send locks too, as CC 74, 71 and 91 before their notes, the same values the sequencer still sends. It does not carry the track's probability bias (cells#1315). The sequencer swings pairs of its own steps, cells its sixteenths, so a swing matches only at 1/16.
- Of a Euclidean lane it carries its hits over its length (rotation and flips), rate, velocity with the lap's accent, gate, a drum's ratchets, probability (with the global one), and its notes: a chord, or an arpeggio up, down or up and down over as many laps as fit in 32 steps. It does not carry the lanes' drift at the lap (mutation), and a random arpeggio is a fixed draw. The lanes don't swing, as fifth's don't, but cells swings a 1/16 lane where the track's swing is set.
- `tools/brain_steps/run.sh` plays fifteen patterns by both (nine of steps, six of Euclidean lanes) and finds each note's pitch and velocity the same, its start within a tick (cells times to the frame, the sequencer to its tick) and its length within a step.
- There is no face for them yet. cell-universe sets them, and the manifest's `"chains"` says `"steps":1`.

### The built-in cells instruments

Programs 0 to 31, by family. Each is written for fifth in `instruments/<name>.cells`, but for the three from cells' own seed: `acidbass`, `synthlead` and `synthpad`.

| Programs | | Knobs, in order |
|---|---|---|
| 0 to 3, keys | `tine_piano` | bright, bite, space |
| | `soft_keys` | bright, bite, space |
| | `drawbars` | bright, space |
| | `clav` | bright, bite, thin |
| 4 to 8, basses | `saw_bass`, `reese` | cutoff, res |
| | `finger_bass` | bright, bite |
| | `sub_bass` | bright |
| | `acidbass` | cutoff, accent, res |
| 9 to 12, leads | `synthlead` | cutoff, echo, space |
| | `super_lead`, `square_lead` | cutoff, res, echo |
| | `whistle` | bright, space |
| 13 to 16, pads | `synthpad` | cutoff, space |
| | `strings` | cutoff, res, space, thin |
| | `choir` | vowel, focus, space |
| | `glass_pad` | bright, space, thin |
| 17 to 19, stabs | `poly_stab`, `brass` | cutoff, res, space, thin |
| | `drive_stab` | cutoff, res, echo, thin |
| 20 to 25, plucked and struck | `pluck` | cutoff, res, echo |
| | `koto` | bright, bite, space |
| | `marimba`, `music_box`, `bell`, `gong` | bright, space |
| 26 and 27, effects | `siren` | cutoff, res, echo |
| | `wind` (the same on every key) | pitch, focus, space |
| 28 to 31, kits | `kit_808` | boom, snap, hats, space |
| | `kit_909` | punch, snap, hats, space |
| | `kit_room` | skin, snap, hats, space |
| | `kit_dust` | punch, snap, hats, echo |

What they were chosen by (`test/test_cells_instruments` holds them to it):

- **Every one has knobs**, at most four, so all of them are on the Sound page. 28 of cells' 52 standalone seed instruments have none: they are written for a piece's style, not for a panel.
- **A kit answers all sixteen drum lanes.** The seed's drum kits answer six at most, and its General MIDI kit has 47 voices, where a cells instrument plays 16.
- **Alike in loudness**: rendered with one phrase by the board's code, the ones written here sit within 1.5 LU of each other, the kits 1 to 2 above; the seed's 52 spread over 29 LU, two of them past full scale.
- **Cheap.** By the Tab5 bench (2026-12-31) a note costs 1.5 % of core 1 for each oscillator, a filter 1 %, an echo 1.7 % and a room 3 %, so none written here has both an echo and a room and none more than two oscillators a key. None uses FM: a board plays it frame by frame in double precision, some 40 times a plain note's cost on the computer. A dense arrangement still fills the core (kit, bass, chords, lead, strings and arpeggio together, estimated from the computer, not yet run on a Tab5): there the oldest key goes first, as above, and `strings`, `super_lead` and the kits are the dear ones.

A sound of cells that isn't here is sent from cell-universe to a slot. The order is what sets and patches count on: add at the end.

## Build and flash

```bash
nix-shell ../../shell.nix
pio run -e tab5 -t upload      # a Tab5: ESP32-P4 v1.x
pio run -e tab5x -t upload     # a Tab5X: ESP32-P4 v3.x
```

The two images are not interchangeable: an image for one chip revision does not boot on the other (Espressif PCN202600801). esptool names the revision when it connects (`Chip is ESP32-P4 (revision v1.3)`): v1.x takes `tab5`, v3.x `tab5x`. The display's sticker (ILI9881C, ST7123, ST7121) does not decide it; M5GFX 0.3.1 finds the panel by itself.

The first flash: connect USB-C, hold the power button until the green LED blinks (download mode), then upload. Once fifth runs, USB-C is fifth's own USB device (MIDI and a serial port), and a later upload resets it into download mode through that serial port; if that fails, use the power button again.

It builds on pioarduino 61.04.00 (Arduino 4.0, ESP-IDF 6.1): the first core that puts the USB device on the Tab5's USB-C port (`ARDUINO_USB_PORT=1`) and whose USB host can run full-speed only (`fsls_only`). The rest of microcell stays on 53.03.13 for now. `boards/` holds the two boards: pioarduino's `m5stack-tab5-p4` without its build script and USB flags.

## The hardware test

Tap a check on the left to open it. Checks marked *yours* wait for your **Pass** or **Fail**; the rest decide by themselves. **Skip** marks a check that doesn't apply yet (no card, no MIDI breakout). Tap **Report** at the top right for the whole report, on the screen and on both serial ports; tap a check to go back.

| Check | What it proves | How it decides |
| --- | --- | --- |
| Chip and memory | P4 revision, cores and clock, 32 MB PSRAM, 16 MB flash, which revision the image was built for | auto, at start |
| Internal I2C | ES8388 0x10, ES7210 0x40, RX8130 0x32, INA226 0x41, PI4IO 0x43/0x44, BMI270 0x68, and touch at 0x14 (GT911) or 0x55 (ST712x) | auto, at start; *Scan again* |
| Display | colour bars, gradients per channel, a 20 px grid | yours; *Next pattern* |
| Touch | every touch point drawn with its id; most points at once, contact size | auto: two or more at once |
| Speaker | a 440 Hz then 660 Hz tone through the ES8388 and the amplifier | yours; *Play tone* |
| Headphone jack | the jack's detect line (IO expander 0x43, pin 7) seen low and high, the tone in the headphones | yours; *Play tone* |
| Microphones | the ES7210's level as a bar | auto: a clap near the top edge |
| IMU | the BMI270's acceleration | auto: 0.85 to 1.15 g at rest |
| Clock (RTC) | the RX8130's date and time advancing | auto, within 3 s |
| Power | the INA226: battery volts and current, level, charging, VBUS | auto: a plausible voltage |
| microSD | a card mounts (SDMMC slot 0 with the P4 LDO 4 on: 4-bit 40 MHz, 4-bit 20 MHz, 1-bit; then SPI on the same pins), 256 KB written and read back, both speeds; the way that worked | auto, at start; *Test again* |
| Wi-Fi (ESP32-C6) | a scan through ESP-Hosted over SDIO; the C6's firmware version, and whether it is older than the host's | auto; *Scan* |
| USB-A host | every device that enumerates: address, VID:PID, speed, hub, MIDI, product; each MIDI device's message count and last message | auto: one device; *Try ...* restarts on the next host stack |
| USB-C MIDI device | a computer sees **fifth** with two MIDI ports (fifth, fifth Config) and a serial port; what it sends is echoed back on the same port | auto: mounted and one message in |
| MIDI in (UART) | messages on Port A (Unit MIDI) or the M5-Bus in, counted, the last shown | auto: one message; *Swap Port A* |
| MIDI out (UART) | a C4 note on bus A, B and C at once | yours; *Send note* |
| Timing under load | a 1 ms tick's worst and mean lateness while the screen redraws every frame; 24 ppqn pulses at 120 bpm on G16 | auto after 10 s: pass under 500 µs, otherwise fail |
| Engines' audio | the library's engine stage (`microcell/engine/`) on its own task on core 1, the test engine in its first slot played through a port, a chord changed every 2 s, streamed at 48 kHz in blocks of 128 frames to the ES8388 while the screen redraws every frame; gaps, late messages, clipped samples and the render's load | auto after 60 s: pass with no gap, nothing late and the worst block under half its time; *Restart* |

### The USB-A host and hubs

The USB-A host runs on one of three stacks, kept across restarts; *Try ...* restarts on the next: **TinyUSB** (Arduino 4.0's own host on the high-speed controller, its hub and MIDI host classes; the default), **ESP-USB HS** and **ESP-USB FS-only**. On a Tab5 (2026-12-14) ESP-USB saw a Launchkey connect (HPRT connected, full speed, its port interrupt taken) and never reset the port, in both of its modes; its full-speed-only mode is refused by the IDF this core bundles (6.1.1 lacks the HAL config), so fifth sets HCFG.FSLSSupp by hand there. ESP-USB's hub driver has no transaction translator, so a full-speed device behind a high-speed hub does not enumerate on it at high speed; whether TinyUSB's does (split transactions) is for the hardware to say. The panel shows the port (HPRT) and interrupt state and the last ESP-IDF errors when nothing enumerates. What to try, in order: the Launchkey alone; the Launchkey through a powered hub; two controllers through the hub.

The port's 5 V is switched on at start. Watch the Power check's current while the Launchkey is plugged in: that is the port's load on the battery.

### The report

Every result is also a line on both serial ports: the USB-C port's serial, once the USB-C check shows it mounted (`pio device monitor` on the port named fifth, not the one used to flash) and UART0 on the M5-Bus (G37 TX, 115200). *Report* prints them all:

```
fifth hardware test 0.0.1-spike, board Tab5
fifth check chip pass: P4 v1.3, 2 cores 360 MHz, PSRAM 32 MB, flash 16 MB, image for v1.x
fifth check usb_host pass: FS-only: 2 devices, 1 MIDI, 14 messages
...
fifth summary 13 pass, 1 FAIL, 2 skipped, 1 open
```

Paste the report into the project thread: it is what the next steps are planned from.

## MIDI wiring

fifth maps companion's buses onto the Tab5's ports. Pins are M5Stack's (their Tab5 page and M5Unified's tables), not yet confirmed on hardware:

| Bus | Tab5 port | Pin | M5-Bus pin |
| --- | --- | --- | --- |
| A, in and out | Port A (Grove), M5Stack's Unit MIDI as on companion | RX G54, TX G53 (*Swap Port A* swaps them) | |
| B, out (the L6max on companion) | M5-Bus Port C TX | G6 | 16 |
| C, out (external gear) | M5-Bus Port B out | G52 | 10 |
| D, out (more external gear) | M5-Bus Port B in, an output here | G17 | 4 |
| MIDI in | M5-Bus Port C RX | G7 | 15 |
| Clock pulse | M5-Bus | G16 | 2 |
| 3V3, GND | M5-Bus | | 12; 1, 3, 5 |

The TRS outs take companion's 3.3 V wiring (its README): 33 Ω from 3V3 to the ring, 10 Ω from the TX pin to the tip, ground to the sleeve, two resistors of its own for each jack ([diagram](docs/trs-midi-outs.svg)). The 33 Ω is a ½ W part, as the MIDI 3.3 V specification (CA-033) has it: a mono plug puts 0.33 W through it. The MIDI in needs the usual opto input (an H11L1 or 6N138 running at 3.3 V) between the jack and G7.

Without any MIDI gear, a jumper from G52 (M5-Bus pin 10) to G7 (pin 15) lets the two UART checks test each other: *Send note* on MIDI out, and MIDI in counts it.

## Layout

```
platformio.ini          tab5 and tab5x envs, Arduino 4.0, USB device on USB-C
boards/                 the two Tab5 boards (P4 v1.x, v3.x)
src/main.cpp            the common start (screen, prefs, USB-C), then one mode
src/common.h            what both modes share: palette, prefs, USB-C device, UARTs, the TinyUSB host
src/brain_mode.h        the brain on the Tab5's ports, its task, the snapshot, the header
src/face_view.h         the face on the screen: drawn from the snapshot, played by touch
src/songs.h             songs on the card, and the sets from before (list, load, new names)
src/library_view.h      the Library: tabs, a list, details, keys
src/library_details.h   what it says of a song, a scene, a pattern, a patch
src/header_view.h       the line over every screen: ports, the song playing, Library, Settings
src/sets.h              the card's smaller files: patterns, patches, touch presets, the layout
src/settings_view.h     the Settings screen: follow the controller, hardware test, about
src/screens.h           what the screens share: keys, a dialog asking before a step, an on-screen keyboard
src/card.h              the microSD card, mounted the one way the Tab5 takes it
src/rtc_clock.h         the RX8130: a believable date, else the build time
src/screen.h            the screen's size and palette
layouts/face.json       the face (DeviceFace's shape); src/face_json.h is its copy (embed.py)
src/controls.h          fifth's controls: the brain's rows, identity model 6 (tested natively)
src/tiny_midi_link.h    the Launchkey for the brain: mc::UsbMidiLink on TinyUSB's host
src/test/hardware_test.h the checks and their views, run by mc::hwtest (lib hwtest/: the list, the buttons, the report)
src/host_probe.h        what the USB-A check asks of a host stack; the controller's registers
src/tiny_host_probe.h   the USB-A host on TinyUSB: devices, hubs, MIDI read and queued
src/usb_host_probe.h    the USB-A host on ESP-USB: several devices, hubs, fsls_only, MIDI read
src/board_tab5.h        pins and addresses, with where each comes from
test/                   native tests of controls.h and the face (the test's bookkeeping: test/test_hwtest)
```

### Pins the USB-C device moves

`ARDUINO_USB_PORT=1` gives the full-speed PHY0 (G24/25, the USB-C socket) to the USB device and moves USB Serial/JTAG to PHY1, which is G26/27: the I2S data out and bit clock of the ES8388 and ES7210. fifth turns USB Serial/JTAG's pads off at start so the I2S keeps them (ESP-IDF 6.1.1 `usb_wrap_ll.h`, `usb_serial_jtag_ll.h`; read, not yet run). The speaker and jack checks' detail shows whether they are off (`USJ pads off`).
