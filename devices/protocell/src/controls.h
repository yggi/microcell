#pragma once
// protocell's controls, declared once (microcell control protocol v1): the manifest and the NRPN each answers to come
// from this table. NRPN numbers are pinned: never renumber or reuse one. The device's own are 0x000-0x0FF, the cells
// engine's 0x100-0x1FF. Pure.
#include <microcell/cells/dictionary.h>
#include <microcell/controls.h>
#include <microcell/route/decl.h>

#include "instruments.h"
#include "output.h"

#ifndef PROTOCELL_VERSION
#define PROTOCELL_VERSION "0.1.0"  // a release sets it (docs/releases.md)
#endif

namespace protocell {

using mc::CTL_NO_CC;
using mc::CTL_PERSIST;
using mc::CtlType;

enum Nrpn : uint16_t {
  N_VOLUME = 0x001, N_GAIN = 0x002, N_ENGINE = 0x003,
  N_BPM = 0x010, N_PLAY = 0x011, N_CLOCK_SOURCE = 0x012, N_CLICK = 0x013, N_MGMT_CHANNEL = 0x020, N_PANIC = 0x030,
  N_PINS_REACH = 0x03B, N_PINS_PRESSURE = 0x03C, N_PINS_CHANNEL = 0x03D, N_PINS_TO = 0x03E, N_PINS_LEARN = 0x03F,
  N_PIN = 0x040,  // three a pin, 7 to 13: what it plays, its number, how it is read
  N_DRUM = 0x058,  // one a pin: which of a kit's drums it plays
  N_PIN_CHANNEL = 0x060,  // one a pin
  N_PROGRAM = 0x070,  // one a channel, 2 to 16 at 0x071 to 0x07F: channel 1's is N_INSTRUMENT
  N_LEVEL = 0x080,  // one a channel, 1 to 16 at 0x080 to 0x08F
  N_PROCESSOR = 0x090,  // one a channel, 1 to 16 at 0x090 to 0x09F
  N_RUN = 0x0A0, N_TRANSPOSE = 0x0B0,  // and how it is handed its keys, likewise
  N_RECORD = 0x0C0, N_STEP = 0x0C1, N_TOGGLE = 0x0C2, N_CLEAR_STEP = 0x0C3, N_CLEAR = 0x0C4,
  N_PATTERN = 0x0D0,  // one a channel, 1 to 16 at 0x0D0 to 0x0DF
  N_WHOLE = 0x0E0,
  N_SONG = 0x0E1,
  N_STRIKES = 0x0F0,  // to 0x0F9: how the pins strike an instrument (lib microcell/keys/strikes.h)
  N_INSTRUMENT = 0x100, N_KEYS = 0x101,
  N_KNOB = 0x110,  // the first of KNOBS
};

enum Scope : uint8_t { DEVICE = 0, CELLS = 1 };

// The two engine slots of the plan, as the `play.engine` control counts them (audio.h): the cells instruments, and the
// sine, until an engine of one's own replaces it.
enum Slot : uint8_t { SLOT_CELLS = 0, SLOT_OWN = 1, SLOTS = 2 };

static constexpr uint8_t CC_VOLUME = 7, CC_KNOB = 70;  // the knobs' are 70 to 77
// Buttons on any channel, for a pad or a pin: pressed, its channel is recorded or no more, the step chosen or all of them
// cleared while it is, the clock runs or stops, its channel plays the next pattern
static constexpr uint8_t CC_RECORD = 80, CC_CLEAR_STEP = 81, CC_CLEAR = 82, CC_PLAY = 83, CC_NEXT = 84;
// And the pattern its channel plays, by its value: 0 the channel's own, 1 to 16
static constexpr uint8_t CC_PATTERN = 85;
static constexpr uint8_t CC_WHOLE = 86;  // a button to the next whole play, then the songs, then none
static constexpr uint8_t KNOBS = 8;                    // an instrument's first eight, in the order it writes them
static constexpr uint8_t BANK_INSTRUMENTS = 1;
// The bank's programs: the instruments the firmware carries, then the slots a host fills (cells/library.h)
static constexpr uint8_t SLOT_FIRST = instruments::COUNT, PROGRAM_LAST = 127;

static const char* const GAINS[] = {"3 dB", "9 dB", "12 dB"};
static const char* const ENGINES[] = {"Cells", "Sine"};
enum ClockSource : uint8_t { CLOCK_OWN = 0, CLOCK_USB };
static const char* const CLOCK_SOURCES[] = {"Own", "USB"};
// The free pins: what each plays, how it is read (lib microcell/sig/sense.h Way, in its order, or found by the pin
// itself), where it goes, and what the computer is sent of a key's pressure
enum PinPlays : uint8_t { PLAYS_OFF = 0, PLAYS_NOTE, PLAYS_CC };
enum PinsTo : uint8_t { TO_ENGINE = 0, TO_USB, TO_BOTH };
enum PinsPressure : uint8_t { PRESSURE_OFF = 0, PRESSURE_KEY, PRESSURE_CHANNEL };
static constexpr uint8_t WAY_AUTO = 3;
// The instruments that play at once, each on an engine of its own (channels.h), and what a channel without one is set to
static constexpr uint8_t PARTS = 4, AS_CHANNEL_1 = 128;
static constexpr uint8_t DRUM_CHANNEL = 10, DRUM_PROGRAM = 6;  // ensemble_kit
static constexpr uint8_t NAUTILUS = 12;  // the instrument made for the pins' strikes (instruments/nautilus.cells)
// Before which instruments the pins are strikes, chords and gestures (lib microcell/keys/strikes.h), not a note each
enum StrikesBefore : uint8_t { STRIKE_NONE = 0, STRIKE_NAUTILUS, STRIKE_EVERY, STRIKING };
static const char* const STRIKES_BEFORE[] = {"No instrument", "Nautilus", "Every instrument"};
// The scale and root of those tones, which nautilus' forks are tuned to
static const char* const STRIKE_SCALES[] = {"Dorian", "Aeolian", "Lydian", "Mixolydian", "Minor pentatonic", "Major pentatonic", "In sen"};
static constexpr uint8_t SCALES = 7, SCALE_MINOR_PENTATONIC = 4, ROOT_D = 2;
static const char* const ROOTS[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
constexpr int fromD(uint8_t root) { return (root + 12 - ROOT_D + 5) % 12 - 5; }  // semitones, the nearest way: A is below
// A root by its name in either case, -1 for none
constexpr int rootNamed(const char* w) {
  const char c = w[0] >= 'a' ? static_cast<char>(w[0] - 'a' + 'A') : w[0];
  for (int r = 0; r < 12; ++r)
    if (ROOTS[r][0] == c && ROOTS[r][1] == w[1] && (!w[1] || !w[2])) return r;
  return -1;
}
static constexpr uint8_t DRUMS = 16;  // as many as a kit may have (INSTRUMENT_VOICES)
// What a channel's notes pass before its instrument (processors.h): the piece a host sent for that channel, whatever
// processor of cells that is, or until one is sent cells' own Sequencer with nothing on its steps
enum Processing : uint8_t { PROCESS_OFF = 0, PROCESS_SEQUENCER, PROCESSES };
static const char* const PROCESSORS[] = {"Off", "Sequencer"};
// How it is run, and what it is played over (the library's cells/processor.h follow(), its Run's and Transpose's order)
enum RunBy : uint8_t { RUN_TRANSPORT = 0, RUN_GATE, RUN_TRIGGER, RUNS };
static const char* const RUN_BY[] = {"Transport", "Gate", "Trigger"};
enum Transposes : uint8_t { TRANSPOSE_OFF = 0, TRANSPOSE_BEAT, TRANSPOSE_BAR, TRANSPOSE_LOOP, TRANSPOSE_CHORD, TRANSPOSES };
static const char* const TRANSPOSE[] = {"Off", "Beat", "Bar", "Loop", "Chord"};
// The slots they are read and written at (cells/library.h): the empty Sequencer after the first, and what a host sent for
// a channel after the second, by channel
static constexpr uint16_t PROCESSOR_OWN = 1024, PROCESSOR_OF = 1040, PROCESSOR_EMPTY = PROCESSOR_OWN + 1;
// The bank of patterns any channel may play in place of its own, past those: 1 to PATTERNS
static constexpr uint16_t PATTERN_OF = PROCESSOR_OF + 16;
static constexpr uint8_t PATTERNS = 16;
constexpr uint16_t processorSlot(int channel, uint8_t which, uint8_t pattern = 0) {
  return which == PROCESS_OFF ? 0 : static_cast<uint16_t>(pattern ? PATTERN_OF + pattern : PROCESSOR_OF + channel);
}
// Whole plays a host sent (plays.h, the library's cells/play.h), past those: 1 to WHOLES
static constexpr uint16_t WHOLE_OF = 2048;
static constexpr uint8_t WHOLES = 16;
// Songs a host sent as files (songs.h), by number in the order of their names, and the folder and size those files may have
static constexpr uint8_t SONGS = 16;
static const char* const SONG_FOLDERS[] = {"/songs"};
static constexpr uint32_t SONG_FILE = 16 * 1024;  // (read as JSON it takes some twenty times that of the PSRAM)
static const mc::FilesDecl FILES_DECL = {SONG_FOLDERS, 1, SONG_FILE};
static const char* const PATTERN_NAMES[] = {"Own", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
static const char* const PIN_PLAYS[] = {"Off", "Note", "CC"};
static const char* const PIN_WAYS[] = {"Touch", "Charge", "Resistance", "Auto"};
static const char* const PINS_TO[] = {"Engine", "USB", "Both"};
static const char* const PINS_PRESSURE[] = {"Off", "Key", "Channel"};
static const char* const PINS_LEARN[] = {"Off", "Pin 7", "Pin 8", "Pin 9", "Pin 10", "Pin 11", "Pin 12", "Pin 13", "All, untouched"};
static const char* const MGMT_CHANNELS[] = {"Off", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};

static const mc::Control CONTROLS[] = {
  {"out.volume", "Volume", "Output", DEVICE, CtlType::Float, 0, 1, 0.7f, N_VOLUME, CC_VOLUME, CTL_PERSIST, nullptr, 0, ""},
  {"out.gain", "Amplifier gain", "Output", DEVICE, CtlType::Enum, 0, 2, GAIN_9DB, N_GAIN, CTL_NO_CC, CTL_PERSIST, GAINS, 3, ""},
  {"play.engine", "Engine", "Play", DEVICE, CtlType::Enum, 0, SLOTS - 1, SLOT_CELLS, N_ENGINE, CTL_NO_CC, CTL_PERSIST, ENGINES, SLOTS, ""},
  {"midi.management_channel", "Management channel", "MIDI", DEVICE, CtlType::Enum, 0, 16, 0, N_MGMT_CHANNEL, CTL_NO_CC, CTL_PERSIST, MGMT_CHANNELS, 17, ""},
  {"play.panic", "All sound off", "Play", DEVICE, CtlType::Trigger, 0, 1, 0, N_PANIC, CTL_NO_CC, 0, nullptr, 0, ""},
  {"clock.bpm", "Tempo", "Clock", DEVICE, CtlType::Int, 40, 240, 120, N_BPM, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "bpm"},
  {"clock.play", "Play", "Clock", DEVICE, CtlType::Bool, 0, 1, 0, N_PLAY, CTL_NO_CC, 0, nullptr, 0, ""},
  {"clock.source", "Clock from", "Clock", DEVICE, CtlType::Enum, 0, 1, CLOCK_OWN, N_CLOCK_SOURCE, CTL_NO_CC, CTL_PERSIST, CLOCK_SOURCES, 2, ""},
  {"clock.click", "Click", "Clock", DEVICE, CtlType::Bool, 0, 1, 0, N_CLICK, CTL_NO_CC, 0, nullptr, 0, ""},
  {"pins.to", "Pins play", "Pins", DEVICE, CtlType::Enum, 0, 2, TO_ENGINE, N_PINS_TO, CTL_NO_CC, CTL_PERSIST, PINS_TO, 3, ""},
  {"pins.channel", "Channel", "Pins", DEVICE, CtlType::Int, 1, 16, 1, N_PINS_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pins.pressure", "USB pressure", "Pins", DEVICE, CtlType::Enum, 0, 2, PRESSURE_KEY, N_PINS_PRESSURE, CTL_NO_CC, CTL_PERSIST, PINS_PRESSURE, 3, ""},
  {"pins.reach", "Near zone", "Pins", DEVICE, CtlType::Float, 0, 1, 0.8f, N_PINS_REACH, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pins.learn", "Learn", "Pins", DEVICE, CtlType::Enum, 0, 8, 0, N_PINS_LEARN, CTL_NO_CC, 0, PINS_LEARN, 9, ""},
  {"pin7.plays", "Plays", "Pin 7", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 0, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin7.number", "Note or CC", "Pin 7", DEVICE, CtlType::Int, 0, 127, 60, N_PIN + 1, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin7.drum", "Drum on a kit", "Pin 7", DEVICE, CtlType::Int, 1, DRUMS, 1, N_DRUM + 0, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin7.channel", "Channel (0: the pins' own)", "Pin 7", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 0, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin7.way", "Read by", "Pin 7", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 2, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"pin8.plays", "Plays", "Pin 8", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 3, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin8.number", "Note or CC", "Pin 8", DEVICE, CtlType::Int, 0, 127, 62, N_PIN + 4, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin8.drum", "Drum on a kit", "Pin 8", DEVICE, CtlType::Int, 1, DRUMS, 2, N_DRUM + 1, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin8.channel", "Channel (0: the pins' own)", "Pin 8", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 1, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin8.way", "Read by", "Pin 8", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 5, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"pin9.plays", "Plays", "Pin 9", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 6, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin9.number", "Note or CC", "Pin 9", DEVICE, CtlType::Int, 0, 127, 64, N_PIN + 7, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin9.drum", "Drum on a kit", "Pin 9", DEVICE, CtlType::Int, 1, DRUMS, 3, N_DRUM + 2, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin9.channel", "Channel (0: the pins' own)", "Pin 9", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 2, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin9.way", "Read by", "Pin 9", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 8, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"pin10.plays", "Plays", "Pin 10", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 9, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin10.number", "Note or CC", "Pin 10", DEVICE, CtlType::Int, 0, 127, 67, N_PIN + 10, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin10.drum", "Drum on a kit", "Pin 10", DEVICE, CtlType::Int, 1, DRUMS, 4, N_DRUM + 3, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin10.channel", "Channel (0: the pins' own)", "Pin 10", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 3, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin10.way", "Read by", "Pin 10", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 11, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"pin11.plays", "Plays", "Pin 11", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 12, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin11.number", "Note or CC", "Pin 11", DEVICE, CtlType::Int, 0, 127, 69, N_PIN + 13, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin11.drum", "Drum on a kit", "Pin 11", DEVICE, CtlType::Int, 1, DRUMS, 5, N_DRUM + 4, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin11.channel", "Channel (0: the pins' own)", "Pin 11", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 4, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin11.way", "Read by", "Pin 11", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 14, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"pin12.plays", "Plays", "Pin 12", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 15, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin12.number", "Note or CC", "Pin 12", DEVICE, CtlType::Int, 0, 127, 72, N_PIN + 16, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin12.drum", "Drum on a kit", "Pin 12", DEVICE, CtlType::Int, 1, DRUMS, 6, N_DRUM + 5, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin12.channel", "Channel (0: the pins' own)", "Pin 12", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 5, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin12.way", "Read by", "Pin 12", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 17, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"pin13.plays", "Plays", "Pin 13", DEVICE, CtlType::Enum, 0, 2, PLAYS_NOTE, N_PIN + 18, CTL_NO_CC, CTL_PERSIST, PIN_PLAYS, 3, ""},
  {"pin13.number", "Note or CC", "Pin 13", DEVICE, CtlType::Int, 0, 127, 74, N_PIN + 19, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin13.drum", "Drum on a kit", "Pin 13", DEVICE, CtlType::Int, 1, DRUMS, 7, N_DRUM + 6, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin13.channel", "Channel (0: the pins' own)", "Pin 13", DEVICE, CtlType::Int, 0, 16, 0, N_PIN_CHANNEL + 6, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"pin13.way", "Read by", "Pin 13", DEVICE, CtlType::Enum, 0, WAY_AUTO, WAY_AUTO, N_PIN + 20, CTL_NO_CC, CTL_PERSIST, PIN_WAYS, 4, ""},
  {"ch2.program", "Channel 2 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 1, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch3.program", "Channel 3 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 2, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch4.program", "Channel 4 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 3, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch5.program", "Channel 5 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 4, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch6.program", "Channel 6 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 5, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch7.program", "Channel 7 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 6, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch8.program", "Channel 8 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 7, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch9.program", "Channel 9 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 8, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch10.program", "Channel 10 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, DRUM_PROGRAM, N_PROGRAM + 9, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch11.program", "Channel 11 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 10, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch12.program", "Channel 12 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 11, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch13.program", "Channel 13 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 12, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch14.program", "Channel 14 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 13, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch15.program", "Channel 15 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 14, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch16.program", "Channel 16 (128: as channel 1)", "Channels", DEVICE, CtlType::Int, 0, AS_CHANNEL_1, AS_CHANNEL_1, N_PROGRAM + 15, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch1.level", "Channel 1", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 0, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch2.level", "Channel 2", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 1, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch3.level", "Channel 3", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 2, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch4.level", "Channel 4", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 3, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch5.level", "Channel 5", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 4, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch6.level", "Channel 6", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 5, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch7.level", "Channel 7", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 6, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch8.level", "Channel 8", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 7, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch9.level", "Channel 9", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 8, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch10.level", "Channel 10", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 9, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch11.level", "Channel 11", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 10, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch12.level", "Channel 12", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 11, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch13.level", "Channel 13", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 12, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch14.level", "Channel 14", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 13, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch15.level", "Channel 15", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 14, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch16.level", "Channel 16", "Levels", DEVICE, CtlType::Float, 0, 1, 1, N_LEVEL + 15, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"ch1.processor", "Channel 1", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 0, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch2.processor", "Channel 2", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 1, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch3.processor", "Channel 3", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 2, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch4.processor", "Channel 4", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 3, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch5.processor", "Channel 5", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 4, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch6.processor", "Channel 6", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 5, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch7.processor", "Channel 7", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 6, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch8.processor", "Channel 8", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 7, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch9.processor", "Channel 9", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 8, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch10.processor", "Channel 10", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 9, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch11.processor", "Channel 11", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 10, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch12.processor", "Channel 12", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 11, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch13.processor", "Channel 13", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 12, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch14.processor", "Channel 14", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 13, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch15.processor", "Channel 15", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 14, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch16.processor", "Channel 16", "Processors", DEVICE, CtlType::Enum, 0, PROCESSES - 1, PROCESS_OFF, N_PROCESSOR + 15, CTL_NO_CC, CTL_PERSIST, PROCESSORS, PROCESSES, ""},
  {"ch1.run", "Channel 1", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 0, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch2.run", "Channel 2", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 1, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch3.run", "Channel 3", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 2, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch4.run", "Channel 4", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 3, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch5.run", "Channel 5", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 4, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch6.run", "Channel 6", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 5, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch7.run", "Channel 7", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 6, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch8.run", "Channel 8", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 7, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch9.run", "Channel 9", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 8, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch10.run", "Channel 10", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 9, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch11.run", "Channel 11", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 10, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch12.run", "Channel 12", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 11, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch13.run", "Channel 13", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 12, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch14.run", "Channel 14", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 13, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch15.run", "Channel 15", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 14, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch16.run", "Channel 16", "Processor runs by", DEVICE, CtlType::Enum, 0, RUNS - 1, RUN_TRIGGER, N_RUN + 15, CTL_NO_CC, CTL_PERSIST, RUN_BY, RUNS, ""},
  {"ch1.transpose", "Channel 1", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 0, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch2.transpose", "Channel 2", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 1, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch3.transpose", "Channel 3", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 2, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch4.transpose", "Channel 4", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 3, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch5.transpose", "Channel 5", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 4, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch6.transpose", "Channel 6", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 5, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch7.transpose", "Channel 7", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 6, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch8.transpose", "Channel 8", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 7, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch9.transpose", "Channel 9", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 8, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch10.transpose", "Channel 10", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 9, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch11.transpose", "Channel 11", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 10, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch12.transpose", "Channel 12", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 11, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch13.transpose", "Channel 13", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 12, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch14.transpose", "Channel 14", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 13, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch15.transpose", "Channel 15", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 14, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch16.transpose", "Channel 16", "Processor transposes at", DEVICE, CtlType::Enum, 0, TRANSPOSES - 1, TRANSPOSE_BEAT, N_TRANSPOSE + 15, CTL_NO_CC, CTL_PERSIST, TRANSPOSE, TRANSPOSES, ""},
  {"ch1.pattern", "Channel 1", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 0, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch2.pattern", "Channel 2", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 1, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch3.pattern", "Channel 3", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 2, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch4.pattern", "Channel 4", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 3, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch5.pattern", "Channel 5", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 4, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch6.pattern", "Channel 6", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 5, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch7.pattern", "Channel 7", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 6, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch8.pattern", "Channel 8", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 7, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch9.pattern", "Channel 9", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 8, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch10.pattern", "Channel 10", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 9, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch11.pattern", "Channel 11", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 10, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch12.pattern", "Channel 12", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 11, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch13.pattern", "Channel 13", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 12, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch14.pattern", "Channel 14", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 13, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch15.pattern", "Channel 15", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 14, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"ch16.pattern", "Channel 16", "Processor pattern", DEVICE, CtlType::Enum, 0, PATTERNS, 0, N_PATTERN + 15, CTL_NO_CC, CTL_PERSIST, PATTERN_NAMES, PATTERNS + 1, ""},
  {"steps.record", "Channel recorded (0: none)", "Record steps", DEVICE, CtlType::Int, 0, 16, 0, N_RECORD, CTL_NO_CC, 0, nullptr, 0, ""},
  {"steps.step", "Step chosen", "Record steps", DEVICE, CtlType::Int, 1, 32, 1, N_STEP, CTL_NO_CC, 0, nullptr, 0, ""},
  {"steps.toggle", "Keys toggle notes", "Record steps", DEVICE, CtlType::Bool, 0, 1, 0, N_TOGGLE, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"steps.clear_step", "Clear step", "Record steps", DEVICE, CtlType::Trigger, 0, 1, 0, N_CLEAR_STEP, CTL_NO_CC, 0, nullptr, 0, ""},
  {"steps.clear", "Clear all steps", "Record steps", DEVICE, CtlType::Trigger, 0, 1, 0, N_CLEAR, CTL_NO_CC, 0, nullptr, 0, ""},
  {"strikes.before", "Pins strike", "Strikes", DEVICE, CtlType::Enum, 0, STRIKING - 1, STRIKE_NAUTILUS, N_STRIKES + 0, CTL_NO_CC, CTL_PERSIST, STRIKES_BEFORE, STRIKING, ""},
  {"strikes.ghost", "Held tones struck again", "Strikes", DEVICE, CtlType::Float, 0, 1, 0.45f, N_STRIKES + 1, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"strikes.strum", "Between two of them", "Strikes", DEVICE, CtlType::Int, 0, 200, 28, N_STRIKES + 2, CTL_NO_CC, CTL_PERSIST, nullptr, 0, "ms"},
  {"strikes.breath", "Breath on a long hold", "Strikes", DEVICE, CtlType::Float, 0, 1, 1, N_STRIKES + 3, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"strikes.damp", "Lifted out of a chord, damped", "Strikes", DEVICE, CtlType::Float, 0, 1, 0.3f, N_STRIKES + 4, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"strikes.press", "Pressure lifts knob (0: none)", "Strikes", DEVICE, CtlType::Int, 0, KNOBS, 1, N_STRIKES + 5, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"strikes.near", "Nearness lifts knob (0: none)", "Strikes", DEVICE, CtlType::Int, 0, KNOBS, 4, N_STRIKES + 6, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"strikes.scale", "Scale", "Strikes", DEVICE, CtlType::Enum, 0, SCALES - 1, SCALE_MINOR_PENTATONIC, N_STRIKES + 7, CTL_NO_CC, CTL_PERSIST, STRIKE_SCALES, SCALES, ""},
  {"strikes.root", "Root", "Strikes", DEVICE, CtlType::Enum, 0, 11, ROOT_D, N_STRIKES + 8, CTL_NO_CC, CTL_PERSIST, ROOTS, 12, ""},
  {"strikes.vary", "Variation", "Strikes", DEVICE, CtlType::Float, 0, 1, 0.7f, N_STRIKES + 9, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"play.whole", "Whole play (0: none)", "Play", DEVICE, CtlType::Int, 0, WHOLES, 0, N_WHOLE, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"play.song", "Song (0: none)", "Play", DEVICE, CtlType::Int, 0, SONGS, 0, N_SONG, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"cells.instrument", "Instrument", "Instrument", CELLS, CtlType::Int, 0, PROGRAM_LAST, 0, N_INSTRUMENT, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"cells.keys", "Keys at once", "Instrument", CELLS, CtlType::Int, 1, 32, 8, N_KEYS, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""},
  {"cells.knob1", "Knob 1", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 0, CC_KNOB + 0, 0, nullptr, 0, ""},
  {"cells.knob2", "Knob 2", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 1, CC_KNOB + 1, 0, nullptr, 0, ""},
  {"cells.knob3", "Knob 3", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 2, CC_KNOB + 2, 0, nullptr, 0, ""},
  {"cells.knob4", "Knob 4", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 3, CC_KNOB + 3, 0, nullptr, 0, ""},
  {"cells.knob5", "Knob 5", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 4, CC_KNOB + 4, 0, nullptr, 0, ""},
  {"cells.knob6", "Knob 6", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 5, CC_KNOB + 5, 0, nullptr, 0, ""},
  {"cells.knob7", "Knob 7", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 6, CC_KNOB + 6, 0, nullptr, 0, ""},
  {"cells.knob8", "Knob 8", "Knobs", CELLS, CtlType::Float, 0, 1, 0, N_KNOB + 7, CC_KNOB + 7, 0, nullptr, 0, ""},
};

static constexpr uint16_t CONTROL_COUNT = sizeof(CONTROLS) / sizeof(CONTROLS[0]);

// Identity model 7 in the microcell family (ChromaField 1, ChipCell 2, SoundPal 3, 4 held by the touchscreen proposal,
// companion 5, fifth 6). The sine is a measure, not an instrument: it is no engine of the manifest's.
static const mc::EngineDecl ENGINE_DECLS[] = {
  {"cells", "Cells", BANK_INSTRUMENTS, instruments::COUNT, instruments::NAMES},
};

// What it takes from a host: instruments, of any profile an instrument of cells' own library needs
constexpr uint8_t INSTRUMENT_VOICES = 16;  // the cells library's (loader.h holds it to that; this file compiles without it, for the manifest)
static const mc::CellsDecl CELLS_DECL = {
  mc::cells::bytecode::VERSION, mc::cells::bytecode::DICTIONARY_HASH, 4, INSTRUMENT_VOICES, BANK_INSTRUMENTS, SLOT_FIRST, PROGRAM_LAST, PROCESSOR_OWN, PROCESSOR_OF, PATTERN_OF, PATTERNS,
  WHOLE_OF, WHOLES, PARTS, "play.whole",
};

// The free pins as inputs, whose pressure a host may route to more than their own note (32): a knob's CC on the pin's
// channel, say. What a pin plays is its controls' alone, so no route is there from the start.
static const mc::route::InputDecl INPUTS[] = {
  {"pin.7", "Pin 7", mc::route::KIND_PAD}, {"pin.8", "Pin 8", mc::route::KIND_PAD}, {"pin.9", "Pin 9", mc::route::KIND_PAD},
  {"pin.10", "Pin 10", mc::route::KIND_PAD}, {"pin.11", "Pin 11", mc::route::KIND_PAD}, {"pin.12", "Pin 12", mc::route::KIND_PAD},
  {"pin.13", "Pin 13", mc::route::KIND_PAD},
};
static constexpr uint8_t INPUT_COUNT = sizeof(INPUTS) / sizeof(INPUTS[0]);

// Its inside as a stage: every channel a part, up to PARTS of them on an instrument of their own at once (channels.h), each
// at its own level into one mix, then the volume and the limiter (output.h), to the one speaker
static const mc::StageSourceDecl SOURCES[] = {
  {"usb", "USB MIDI", "its music port", "usb.midi.in"},
  {"pins", "Pins 7 to 13", "each on its channel", nullptr},
};
static constexpr uint8_t FROM_ALL = 0b11;
static const char* const PROCESSING[16][3] = {
  {"ch1.pattern", "ch1.run", "ch1.transpose"},
  {"ch2.pattern", "ch2.run", "ch2.transpose"},
  {"ch3.pattern", "ch3.run", "ch3.transpose"},
  {"ch4.pattern", "ch4.run", "ch4.transpose"},
  {"ch5.pattern", "ch5.run", "ch5.transpose"},
  {"ch6.pattern", "ch6.run", "ch6.transpose"},
  {"ch7.pattern", "ch7.run", "ch7.transpose"},
  {"ch8.pattern", "ch8.run", "ch8.transpose"},
  {"ch9.pattern", "ch9.run", "ch9.transpose"},
  {"ch10.pattern", "ch10.run", "ch10.transpose"},
  {"ch11.pattern", "ch11.run", "ch11.transpose"},
  {"ch12.pattern", "ch12.run", "ch12.transpose"},
  {"ch13.pattern", "ch13.run", "ch13.transpose"},
  {"ch14.pattern", "ch14.run", "ch14.transpose"},
  {"ch15.pattern", "ch15.run", "ch15.transpose"},
  {"ch16.pattern", "ch16.run", "ch16.transpose"},
};
static const mc::StagePartDecl STAGE_PARTS[] = {
  {"ch1", "Channel 1", "and the rest", 1, FROM_ALL, CELLS, "cells.instrument", -1, "ch1.level", nullptr, "ch1.processor", PROCESSING[0], 3},
  {"ch2", "Channel 2", nullptr, 2, FROM_ALL, CELLS, "ch2.program", AS_CHANNEL_1, "ch2.level", nullptr, "ch2.processor", PROCESSING[1], 3},
  {"ch3", "Channel 3", nullptr, 3, FROM_ALL, CELLS, "ch3.program", AS_CHANNEL_1, "ch3.level", nullptr, "ch3.processor", PROCESSING[2], 3},
  {"ch4", "Channel 4", nullptr, 4, FROM_ALL, CELLS, "ch4.program", AS_CHANNEL_1, "ch4.level", nullptr, "ch4.processor", PROCESSING[3], 3},
  {"ch5", "Channel 5", nullptr, 5, FROM_ALL, CELLS, "ch5.program", AS_CHANNEL_1, "ch5.level", nullptr, "ch5.processor", PROCESSING[4], 3},
  {"ch6", "Channel 6", nullptr, 6, FROM_ALL, CELLS, "ch6.program", AS_CHANNEL_1, "ch6.level", nullptr, "ch6.processor", PROCESSING[5], 3},
  {"ch7", "Channel 7", nullptr, 7, FROM_ALL, CELLS, "ch7.program", AS_CHANNEL_1, "ch7.level", nullptr, "ch7.processor", PROCESSING[6], 3},
  {"ch8", "Channel 8", nullptr, 8, FROM_ALL, CELLS, "ch8.program", AS_CHANNEL_1, "ch8.level", nullptr, "ch8.processor", PROCESSING[7], 3},
  {"ch9", "Channel 9", nullptr, 9, FROM_ALL, CELLS, "ch9.program", AS_CHANNEL_1, "ch9.level", nullptr, "ch9.processor", PROCESSING[8], 3},
  {"ch10", "Channel 10", nullptr, 10, FROM_ALL, CELLS, "ch10.program", AS_CHANNEL_1, "ch10.level", nullptr, "ch10.processor", PROCESSING[9], 3},
  {"ch11", "Channel 11", nullptr, 11, FROM_ALL, CELLS, "ch11.program", AS_CHANNEL_1, "ch11.level", nullptr, "ch11.processor", PROCESSING[10], 3},
  {"ch12", "Channel 12", nullptr, 12, FROM_ALL, CELLS, "ch12.program", AS_CHANNEL_1, "ch12.level", nullptr, "ch12.processor", PROCESSING[11], 3},
  {"ch13", "Channel 13", nullptr, 13, FROM_ALL, CELLS, "ch13.program", AS_CHANNEL_1, "ch13.level", nullptr, "ch13.processor", PROCESSING[12], 3},
  {"ch14", "Channel 14", nullptr, 14, FROM_ALL, CELLS, "ch14.program", AS_CHANNEL_1, "ch14.level", nullptr, "ch14.processor", PROCESSING[13], 3},
  {"ch15", "Channel 15", nullptr, 15, FROM_ALL, CELLS, "ch15.program", AS_CHANNEL_1, "ch15.level", nullptr, "ch15.processor", PROCESSING[14], 3},
  {"ch16", "Channel 16", nullptr, 16, FROM_ALL, CELLS, "ch16.program", AS_CHANNEL_1, "ch16.level", nullptr, "ch16.processor", PROCESSING[15], 3},
};
static const char* const OUTPUT_CONTROLS[] = {"out.volume", "out.gain"};
static const mc::StageEffectDecl STAGE_MAIN[] = {{"output", "Output", "volume, limiter", OUTPUT_CONTROLS, 2}};
static const char* const STAGE_TO[] = {"speaker.audio.out"};
static const mc::StageDecl STAGE = {SOURCES, 2, STAGE_PARTS, 16, PARTS, STAGE_MAIN, 1, STAGE_TO, 1};

static const mc::DeviceDecl PROTOCELL = {
  "protocell", "protocell", PROTOCELL_VERSION, 0x07, CONTROLS, CONTROL_COUNT, ENGINE_DECLS, 1, {0, 0, false},
  INPUTS, INPUT_COUNT, nullptr, 0, nullptr, &CELLS_DECL, &STAGE, &FILES_DECL,
};

}  // namespace protocell
