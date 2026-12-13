# SoundPal Color

A handheld microcell: left thumb on a joystick, right thumb on five touch pads, a push encoder in the middle and an 8×8 LED matrix as its screen. It plays the chip synth (`chip_melody`, `chip_rhythm`, the same engine and patches as ChipCell) through a piezo or a line out, and the chroma field (`chroma_melody`, `chroma_rhythm`) lights the matrix from what is played. On USB it is a MIDI controller (the hands go out as notes, pressure, bend and CCs) and an instrument (notes in play the synth and the light).

It is the first device built only from the library's components: the inputs (`in/`, `sig/`), the route table (`route/`), the outputs (`out/light.h`, `out/ws2812.h`, `out/audio_pdm.h`) and the engines (`chip/`, `chroma/`). Nothing here has been run on hardware yet: the pure parts are tested on the computer (`pio test -e native`), the firmware builds.

## Playing it

| Hand | Does |
|---|---|
| Pads | the five notes of a pentatonic scale from the root (velocity from how fast the thumb lands, then pressure, which brightens the Tone); in rhythm mode kick, snare, clap, closed and open hat |
| Joystick X | pitch bend (springs back) |
| Joystick Y | Motion (vibrato and PWM), pushed up |
| Joystick click | the next scale: major, minor, suspended, Hirajoshi, In |
| Encoder turn | the next or previous patch (or kit, in rhythm mode) |
| Encoder tap | pads between melody and rhythm |
| Encoder held + turn | the root, a semitone a step |
| Encoder held + joystick | up or down an octave (Y), transpose a semitone (X) |
| Encoder double tap | stores a snapshot (the next of eight, round) |
| Encoder long press | latch: pads hold their note until touched again |

The matrix shows what changed for a moment: the patch number (cyan for melody, amber for rhythm), `ME` or `RH`, the root's name, the scale (`MA`, `MI`, `SU`, `HI`, `IN`), the octave and transpose (beyond ±9 the number turns red when negative), `LA` for latch (green on, red off), `S1`…`S8` for a stored snapshot. A blinking red corner means the battery is low; the light then halves its current limit.

## MIDI

USB shows two ports: *SoundPal Color* (music) and *SoundPal Color Config* (the control protocol on every channel, [docs/control-protocol.md](../../docs/control-protocol.md)). Identity: family microcell, model 3.

- **Out:** the routes in `src/controls.h` decide what the hands send: each pad a note with poly pressure on channel 1 (on the rhythm channel while the pads play rhythm), the joystick pitch bend and CC 1, the encoder relative CC 16 (64 ± steps), and a Program Change when the encoder picks a patch. A host edits the routes with SysEx 30 to 35; the device keeps them.
- **Local play** (`play.local`, CC 122): the routes also play the synth and the light. Off, SoundPal is a controller only.
- **In:** notes on the melody channel (1) play `chip_melody`, on the rhythm channel (10) `chip_rhythm`; pitch bend, poly and channel pressure, Program Change (the patch) and the controls' CCs as on ChipCell. The light follows.

A route to a control (`T_CONTROL`) sets it; a modulation route (`T_MOD`) is kept but silent until the layers take modulation.

## Build and flash

```bash
cd devices/soundpal_color
pio run -e esp32-s3 -t upload     # the Super Mini over USB (hold BOOT while plugging in the first time)
pio test -e native                # the play model, the routes, the overlay, the battery
pio run -e ota -t upload          # later, over Wi-Fi (soundpal.local)
```

The web page (join the *SoundPal-Setup* access point, password `12345678`, then http://192.168.4.1, or http://soundpal.local once it is on your Wi-Fi) shows every control, the patches and snapshots, a keyboard and drum pads to audition, and the battery.

## Wiring (ESP32-S3 Super Mini)

The Super Mini's headers bring out GPIO 1 to 13, 43 and 44: fifteen pins, and SoundPal uses all of them. There is no room for DIN MIDI; USB carries MIDI both ways.

| Part | GPIO | Notes |
|---|---|---|
| Joystick X | 1 | ADC1 (ADC2 can't be read while Wi-Fi runs); the pot's ends to 3.3 V and GND |
| Joystick Y | 2 | ADC1 |
| Audio B (bridged piezo) | 3 | a strapping pin: an output only after boot, so nothing on it may pull it at power-on (a piezo doesn't) |
| Battery sense | 4 | the cell through a divider of 2 × 100 kΩ (pin sees half), 100 nF from the pin to GND |
| Joystick click | 5 | to GND (internal pull-up) |
| Encoder A, B | 6, 7 | to GND through the encoder's common pin (internal pull-ups); read by the pulse counter |
| Encoder push | 8 | to GND |
| Touch pads 1 to 5 | 9, 10, 11, 12, 13 | touch channels T9 to T13; each a copper pad, wire as short as you can |
| Audio A (line or piezo) | 43 | U0TXD: the boot ROM's log makes a click at power-on |
| WS2812 data | 44 | U0RXD; through 330 Ω, the matrix's DIN |

The joystick centre is wherever it rests at power-on: leave it alone while switching on.

### Touch pads

Five pads in an arc under the right thumb, about 12 mm across with 3 mm between them: PCB pads, copper tape, or screw heads. Keep their wires short and apart from the audio and LED lines; a thin layer of tape or lacquer over the copper is fine (it lowers the reading, which the pads learn). The pads take their baseline at power-on, so keep thumbs off for the first second.

### Audio

As ChipCell ([devices/chipcell/README.md](../chipcell/README.md#wiring) has the details):

```
Piezo bridged (default, out.mode "Piezo bridged"):
  GPIO 43 ──[470 Ω]── piezo ──[470 Ω]── GPIO 3

Piezo from one pin (out.mode "Piezo"):
  GPIO 43 ──[470 Ω … 1 kΩ]── piezo ── GND

Line out (out.mode "Line out"):
  GPIO 43 ──[1 kΩ]──┬──[10 kΩ]──┬──┤├──── jack tip
                  10 nF        1 nF   10 µF
                    │           │
                   GND         GND ─────── jack sleeve
```

A 20 to 35 mm piezo disc in a small chamber behind a grille is loud enough for a handheld; bridged is about 6 dB louder than one pin.

### The matrix and power

An 8×8 WS2812 matrix (65 × 65 mm) draws about 3.8 A at full white, far more than USB or a small cell gives. So the light output caps it: `light.max_ma` (400 mA by default, halved when the battery is low) scales each frame down to fit, and `light.brightness` starts at 40 of 255. Power the matrix from the battery's + (or the board's 5 V pin on USB), not from the board's 3.3 V regulator; a 470 µF capacitor across the matrix's supply; its ground to the board's. If the colours come out wrong, set `light.color_order` (GRB is the default, as most WS2812 are); `light.test` shows a pattern to check the orientation by (red top left, green top right).

### Battery

```
 LiPo + ──── charger board (TP4056 with protection) B+ ──── slide switch ──┬──── Super Mini 5V pin
 LiPo − ──── charger B−                                                    ├──── matrix +5V
                                                                           └──[100 kΩ]──┬── GPIO 4
                                                                                        [100 kΩ]  100 nF
 Super Mini GND ──── charger OUT− ──── matrix GND                                       │       │
                                                                                       GND     GND
```

- One LiPo cell, 1000 mAh or more (the light at 400 mA and the S3 with Wi-Fi at about 100 mA give an hour or two; less light, more time).
- A charger board with protection (TP4056 with DW01, USB-C) charges it; its output goes through a slide switch to the Super Mini's 5V pin, which feeds the board's regulator, and to the matrix.
- Charge through the charger's USB port. Plugging the Super Mini's own USB in while the battery is switched on puts USB's 5 V and the cell side by side: fine with a Schottky diode (1N5819) from the switch to the 5V pin, which most builds add.
- The divider on GPIO 4 reads the cell: the web page shows its voltage and charge, and below 3.45 V the matrix's corner blinks red (it clears above 3.6 V).

### Bill of materials

| Part | |
|---|---|
| ESP32-S3 Super Mini | 4 MB flash, native USB |
| 8×8 WS2812 matrix | with a 330 Ω in its data line, 470 µF across its supply |
| Joystick module | two 10 kΩ pots and a click (a thumb stick, as in game controllers) |
| EC11 encoder with push | detented |
| 5 touch pads | PCB pads, copper tape or screw heads |
| Piezo disc and 2 × 470 Ω | or the line out's 2 resistors and 3 capacitors |
| LiPo cell, charger board, slide switch | 1000 mAh or more; TP4056 with protection; optional 1N5819 |
| 2 × 100 kΩ, 100 nF | the battery sense |
