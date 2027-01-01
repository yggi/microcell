#pragma once
// The brain's controls, declared once (microcell control protocol v1): the manifest, the NRPN each
// control answers to on the configuration port, and what cell-universe's driver reads all come from
// these rows. A device lists them in its own table (MC_BRAIN_CONTROL_ROWS) beside its own controls,
// in blocks no brain control uses. Lifted from devices/companion/src/controls.h @ 7eb0874. NRPN numbers are pinned: never renumber or reuse one; add new ones at the end of their
// block. Blocks: 0x000 clock and play, 0x010 keys, 0x020 the SAM2695's master effects, 0x030 the
// Circuit Tracks, 0x040 the Cells loop, 0x050 a touch surface (touch_notes.h), 0x100 + 0x20 x (track - 1) the eight tracks, 0x300 the L6max.
// Pure: the native tests include it.
#include <microcell/controls.h>

namespace mc {
namespace brain {

using mc::CtlType;
using mc::CTL_NO_CC;
using mc::CTL_PERSIST;

inline constexpr const char* ROUTE_NAMES[] = {"SAM", "L6M", "EXT", "A+C", "D", "CEL", "CHP"};
// How many of them a device offers: without a port D, with one, or with one and engines of its own.
static constexpr uint8_t ROUTES_ABC = 4, ROUTES_ABCD = 5, ROUTES_ABCDE = 6, ROUTES_ABCDEF = 7;
inline constexpr const char* SCALES[] = {"Chromatic", "Major", "Minor", "Dorian", "Mixolydian", "Pentatonic"};
inline constexpr const char* QUANTIZE[] = {"Immediately", "On the beat", "On the bar"};
inline constexpr const char* RATES[] = {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
inline constexpr const char* REVERB_TYPES[] = {"Room 1", "Room 2", "Room 3", "Hall 1", "Hall 2", "Plate", "Delay", "Pan Delay"};
inline constexpr const char* CHORUS_TYPES[] = {"Chorus 1", "Chorus 2", "Chorus 3", "Chorus 4", "FB Chorus", "Flanger", "Short Delay", "FB Delay"};

// A track's controls, in this order at NRPN base + offset (TrackParam).
enum TrackParam : uint8_t {
  TP_ROUTE, TP_CHANNEL, TP_PROGRAM, TP_BANK, TP_VOLUME, TP_PAN, TP_REVERB, TP_CHORUS,
  TP_CUTOFF, TP_RESONANCE, TP_ATTACK, TP_DECAY, TP_RELEASE, TP_MUTE, TP_SOLO,
  TP_TRANSPOSE_FOLLOW, TP_SCALE_LOCK, TP_LENGTH, TP_RATE, TP_SWING,
  // the Tone bank's and the rest of a track's sound and pattern (added for fifth's instrument editor)
  TP_GLIDE, TP_VIB_RATE, TP_VIB_DEPTH, TP_VIB_DELAY, TP_EXPRESSION, TP_MACRO1, TP_MACRO2, TP_GATE, TP_PROB_BIAS,
  TP_COUNT
};
static constexpr uint16_t TRACK_NRPN_BASE = 0x100;
static constexpr uint16_t TRACK_NRPN_STRIDE = 0x20;

// A track's knobs: the eight of the instrument it plays on a device's own engines (fifth's Cells route), at 0x200 +
// 0x20 x (track - 1) + knob, listed after the brain's rows by a device that has such engines (MC_BRAIN_KNOB_ROWS).
// A turn goes out as CC 70 + knob on the track's channel; the device writes back what its instrument has once built.
static constexpr uint16_t TRACK_KNOB_NRPN_BASE = 0x200;
static constexpr uint16_t TRACK_KNOB_NRPN_STRIDE = 0x20;  // (as a track's own: a face follows the track by one stride)
static constexpr uint8_t TRACK_KNOBS = 8, CC_KNOB = 70;

// A track's chain: the cells processors its notes pass, in order, before its route's gear (lib cells/places.h), each the
// slot of one a host sent (0: none; TRACK_CHAIN_STEPS: the track's own steps in cells' Sequencer, brain/track_cells.h),
// at 0x200 + 0x20 x (track - 1) + 8 + link, listed by a device that runs them (MC_BRAIN_CHAIN_ROWS).
static constexpr uint8_t TRACK_CHAIN_AT = 8, TRACK_CHAIN = 3, TRACK_CHAIN_STEPS = 1;

// A track's also: a second route its notes, programs and sounds are doubled onto, after its chain (0 none, else the
// route + 1), at 0x200 + 0x20 x (track - 1) + 11, listed by a device that has it (MC_BRAIN_ALSO_ROWS). Kept in sets.
static constexpr uint8_t TRACK_ALSO_AT = TRACK_CHAIN_AT + TRACK_CHAIN;
inline constexpr const char* ALSO_NAMES[] = {"none", "SAM", "L6M", "EXT", "A+C", "D", "CEL", "CHP"};

// An L6max strip's controls, at 0x300 + 0x08 x (channel - 1) + offset.
// SP_COUNT of them on every brain, then its auxes where a table lists them (MC_BRAIN_AUX_ROWS).
enum StripParam : uint8_t { SP_LEVEL, SP_PAN, SP_MUTE, SP_SOLO, SP_COUNT, SP_AUX1 = SP_COUNT, SP_AUX2, SP_END };
static constexpr uint16_t STRIP_NRPN_BASE = 0x300;
static constexpr uint16_t STRIP_NRPN_STRIDE = 0x08;

#define MC_BRAIN_TRACK(N, GROUP, ROUTES)                                                                                      \
  {"t" #N ".route", "Route", GROUP, 0, CtlType::Enum, 0, (ROUTES) - 1, 0, 0x100 + 0x20 * (N - 1) + TP_ROUTE, CTL_NO_CC, CTL_PERSIST, ROUTE_NAMES, ROUTES, ""}, \
  {"t" #N ".channel", "Channel", GROUP, 0, CtlType::Int, 1, 16, 1, 0x100 + 0x20 * (N - 1) + TP_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"t" #N ".program", "Program", GROUP, 0, CtlType::Int, 0, 127, 0, 0x100 + 0x20 * (N - 1) + TP_PROGRAM, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"t" #N ".bank", "Bank", GROUP, 0, CtlType::Int, 0, 127, 0, 0x100 + 0x20 * (N - 1) + TP_BANK, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"t" #N ".volume", "Volume", GROUP, 0, CtlType::Int, 0, 127, 105, 0x100 + 0x20 * (N - 1) + TP_VOLUME, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".pan", "Pan", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_PAN, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".reverb", "Reverb", GROUP, 0, CtlType::Int, 0, 127, 40, 0x100 + 0x20 * (N - 1) + TP_REVERB, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".chorus", "Chorus", GROUP, 0, CtlType::Int, 0, 127, 0, 0x100 + 0x20 * (N - 1) + TP_CHORUS, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".cutoff", "Cutoff", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_CUTOFF, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".resonance", "Resonance", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_RESONANCE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".attack", "Attack", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_ATTACK, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".decay", "Decay", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_DECAY, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".release", "Release", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_RELEASE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".mute", "Mute", GROUP, 0, CtlType::Bool, 0, 1, 0, 0x100 + 0x20 * (N - 1) + TP_MUTE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".solo", "Solo", GROUP, 0, CtlType::Bool, 0, 1, 0, 0x100 + 0x20 * (N - 1) + TP_SOLO, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".transpose_follow", "Follows transpose", GROUP, 0, CtlType::Bool, 0, 1, 1, 0x100 + 0x20 * (N - 1) + TP_TRANSPOSE_FOLLOW, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"t" #N ".scale_lock", "Scale lock", GROUP, 0, CtlType::Bool, 0, 1, 1, 0x100 + 0x20 * (N - 1) + TP_SCALE_LOCK, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"t" #N ".length", "Length", GROUP, 0, CtlType::Int, 1, 32, 16, 0x100 + 0x20 * (N - 1) + TP_LENGTH, CTL_NO_CC, 0, nullptr, 0, "steps"}, \
  {"t" #N ".rate", "Rate", GROUP, 0, CtlType::Enum, 0, 5, 2, 0x100 + 0x20 * (N - 1) + TP_RATE, CTL_NO_CC, 0, RATES, 6, ""}, \
  {"t" #N ".swing", "Swing", GROUP, 0, CtlType::Int, 50, 75, 50, 0x100 + 0x20 * (N - 1) + TP_SWING, CTL_NO_CC, 0, nullptr, 0, "%"}, \
  {"t" #N ".glide", "Glide", GROUP, 0, CtlType::Int, 0, 127, 0, 0x100 + 0x20 * (N - 1) + TP_GLIDE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".vib_rate", "Vibrato rate", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_VIB_RATE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".vib_depth", "Vibrato depth", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_VIB_DEPTH, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".vib_delay", "Vibrato delay", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_VIB_DELAY, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".expression", "Expression", GROUP, 0, CtlType::Int, 0, 127, 127, 0x100 + 0x20 * (N - 1) + TP_EXPRESSION, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".macro1", "Macro 1", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_MACRO1, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".macro2", "Macro 2", GROUP, 0, CtlType::Int, 0, 127, 64, 0x100 + 0x20 * (N - 1) + TP_MACRO2, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"t" #N ".gate", "Gate", GROUP, 0, CtlType::Int, 5, 100, 75, 0x100 + 0x20 * (N - 1) + TP_GATE, CTL_NO_CC, 0, nullptr, 0, "%"}, \
  {"t" #N ".prob_bias", "Probability bias", GROUP, 0, CtlType::Int, -50, 50, 0, 0x100 + 0x20 * (N - 1) + TP_PROB_BIAS, CTL_NO_CC, 0, nullptr, 0, "%"}

#define MC_BRAIN_KNOB(N, K) \
  {"t" #N ".k" #K, "Knob " #K, "Track " #N, 0, CtlType::Int, 0, 127, 64, 0x200 + 0x20 * (N - 1) + (K - 1), CTL_NO_CC, 0, nullptr, 0, ""}
#define MC_BRAIN_KNOBS(N) \
  MC_BRAIN_KNOB(N, 1), MC_BRAIN_KNOB(N, 2), MC_BRAIN_KNOB(N, 3), MC_BRAIN_KNOB(N, 4), \
  MC_BRAIN_KNOB(N, 5), MC_BRAIN_KNOB(N, 6), MC_BRAIN_KNOB(N, 7), MC_BRAIN_KNOB(N, 8)
#define MC_BRAIN_KNOB_ROWS \
  MC_BRAIN_KNOBS(1), MC_BRAIN_KNOBS(2), MC_BRAIN_KNOBS(3), MC_BRAIN_KNOBS(4), \
  MC_BRAIN_KNOBS(5), MC_BRAIN_KNOBS(6), MC_BRAIN_KNOBS(7), MC_BRAIN_KNOBS(8)

#define MC_BRAIN_LINK(N, K) \
  {"t" #N ".p" #K, "Processor " #K, "Track " #N, 0, CtlType::Int, 0, 127, 0, 0x200 + 0x20 * (N - 1) + 8 + (K - 1), CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}
#define MC_BRAIN_CHAIN(N) MC_BRAIN_LINK(N, 1), MC_BRAIN_LINK(N, 2), MC_BRAIN_LINK(N, 3)
#define MC_BRAIN_CHAIN_ROWS \
  MC_BRAIN_CHAIN(1), MC_BRAIN_CHAIN(2), MC_BRAIN_CHAIN(3), MC_BRAIN_CHAIN(4), \
  MC_BRAIN_CHAIN(5), MC_BRAIN_CHAIN(6), MC_BRAIN_CHAIN(7), MC_BRAIN_CHAIN(8)

#define MC_BRAIN_ALSO(N, ROUTES) \
  {"t" #N ".also", "Also to", "Track " #N, 0, CtlType::Enum, 0, (ROUTES), 0, 0x200 + 0x20 * (N - 1) + TRACK_ALSO_AT, CTL_NO_CC, CTL_PERSIST, ALSO_NAMES, (ROUTES) + 1, ""}
#define MC_BRAIN_ALSO_ROWS(ROUTES) \
  MC_BRAIN_ALSO(1, ROUTES), MC_BRAIN_ALSO(2, ROUTES), MC_BRAIN_ALSO(3, ROUTES), MC_BRAIN_ALSO(4, ROUTES), \
  MC_BRAIN_ALSO(5, ROUTES), MC_BRAIN_ALSO(6, ROUTES), MC_BRAIN_ALSO(7, ROUTES), MC_BRAIN_ALSO(8, ROUTES)

#define MC_BRAIN_STRIP(N)                                                                                              \
  {"l6.ch" #N ".level", "Ch " #N " level", "L6max", 0, CtlType::Int, 0, 127, 100, 0x300 + 0x08 * (N - 1) + SP_LEVEL, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"l6.ch" #N ".pan", "Ch " #N " pan", "L6max", 0, CtlType::Int, 0, 127, 64, 0x300 + 0x08 * (N - 1) + SP_PAN, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"l6.ch" #N ".mute", "Ch " #N " mute", "L6max", 0, CtlType::Bool, 0, 1, 0, 0x300 + 0x08 * (N - 1) + SP_MUTE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"l6.ch" #N ".solo", "Ch " #N " solo", "L6max", 0, CtlType::Bool, 0, 1, 0, 0x300 + 0x08 * (N - 1) + SP_SOLO, CTL_NO_CC, 0, nullptr, 0, ""}

// The device's own controls, by NRPN.
enum DeviceNrpn : uint16_t {
  N_BPM = 0x000, N_PLAY = 0x001, N_SWING = 0x002, N_RECORD = 0x003, N_PANIC = 0x004,
  N_ROOT = 0x010, N_SCALE = 0x011, N_SCALE_LOCK = 0x012, N_QUANTIZE = 0x013, N_BASS_SPLIT = 0x014,
  N_SAM_VOLUME = 0x020, N_SAM_REV_TYPE = 0x021, N_SAM_REV_LEVEL = 0x022, N_SAM_REV_TIME = 0x023,
  N_SAM_CHO_TYPE = 0x024, N_SAM_CHO_LEVEL = 0x025, N_SAM_CHO_DEPTH = 0x026,
  N_CIRCUIT_FILTER = 0x030,
  N_CELLS_MUTE = 0x040, N_CELLS_TRANSPOSE = 0x041,
  N_L6_CHANNEL = 0x3F0,
};

// Every row of the brain's controls, for a device's table: `static const mc::Control CONTROLS[] = {MC_BRAIN_CONTROL_ROWS};`
// (a device with a port D: MC_BRAIN_CONTROL_ROWS_FOR(ROUTES_ABCD)).
#define MC_BRAIN_CONTROL_ROWS MC_BRAIN_CONTROL_ROWS_FOR(ROUTES_ABC)
// A strip's sends to the mixer's Aux 1 and 2, listed after the brain's rows by a device whose table has room.
#define MC_BRAIN_AUX(N) \
  {"l6.ch" #N ".aux1", "Ch " #N " aux 1", "L6max", 0, CtlType::Int, 0, 127, 0, 0x300 + 0x08 * (N - 1) + SP_AUX1, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"l6.ch" #N ".aux2", "Ch " #N " aux 2", "L6max", 0, CtlType::Int, 0, 127, 0, 0x300 + 0x08 * (N - 1) + SP_AUX2, CTL_NO_CC, 0, nullptr, 0, ""}
#define MC_BRAIN_AUX_ROWS \
  MC_BRAIN_AUX(1), MC_BRAIN_AUX(2), MC_BRAIN_AUX(3), MC_BRAIN_AUX(4), MC_BRAIN_AUX(5), MC_BRAIN_AUX(6), MC_BRAIN_AUX(7), MC_BRAIN_AUX(8)

#define MC_BRAIN_CONTROL_ROWS_FOR(ROUTES) \
  {"clock.bpm", "Tempo", "Clock", 0, CtlType::Int, 40, 240, 120, N_BPM, CTL_NO_CC, 0, nullptr, 0, "bpm"}, \
  {"clock.play", "Play", "Clock", 0, CtlType::Bool, 0, 1, 0, N_PLAY, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"clock.swing", "Swing", "Clock", 0, CtlType::Int, 50, 75, 50, N_SWING, CTL_NO_CC, 0, nullptr, 0, "%"}, \
  {"seq.record", "Record", "Clock", 0, CtlType::Bool, 0, 1, 0, N_RECORD, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"play.panic", "All notes off", "Clock", 0, CtlType::Trigger, 0, 1, 0, N_PANIC, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"keys.root", "Transpose root", "Keys", 0, CtlType::Int, 24, 72, 48, N_ROOT, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"keys.scale", "Scale", "Keys", 0, CtlType::Enum, 0, 5, 1, N_SCALE, CTL_NO_CC, CTL_PERSIST, SCALES, 6, ""}, \
  {"keys.scale_lock", "Scale lock", "Keys", 0, CtlType::Bool, 0, 1, 1, N_SCALE_LOCK, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"keys.quantize", "Transpose takes effect", "Keys", 0, CtlType::Enum, 0, 2, 1, N_QUANTIZE, CTL_NO_CC, CTL_PERSIST, QUANTIZE, 3, ""}, \
  {"keys.bass_split", "Bass follows split", "Keys", 0, CtlType::Bool, 0, 1, 0, N_BASS_SPLIT, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  {"sam.volume", "SAM master volume", "SAM2695", 0, CtlType::Int, 0, 127, 115, N_SAM_VOLUME, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"sam.reverb_type", "Reverb type", "SAM2695", 0, CtlType::Enum, 0, 7, 4, N_SAM_REV_TYPE, CTL_NO_CC, 0, REVERB_TYPES, 8, ""}, \
  {"sam.reverb_level", "Reverb level", "SAM2695", 0, CtlType::Int, 0, 127, 64, N_SAM_REV_LEVEL, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"sam.reverb_time", "Reverb time", "SAM2695", 0, CtlType::Int, 0, 127, 64, N_SAM_REV_TIME, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"sam.chorus_type", "Chorus type", "SAM2695", 0, CtlType::Enum, 0, 7, 2, N_SAM_CHO_TYPE, CTL_NO_CC, 0, CHORUS_TYPES, 8, ""}, \
  {"sam.chorus_level", "Chorus level", "SAM2695", 0, CtlType::Int, 0, 127, 48, N_SAM_CHO_LEVEL, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"sam.chorus_depth", "Chorus depth", "SAM2695", 0, CtlType::Int, 0, 127, 64, N_SAM_CHO_DEPTH, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"circuit.master_filter", "Circuit master filter", "Circuit Tracks", 0, CtlType::Int, 0, 127, 64, N_CIRCUIT_FILTER, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"cells.mute", "Cells loop mute", "Cells", 0, CtlType::Bool, 0, 1, 0, N_CELLS_MUTE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  {"cells.transpose", "Cells loop follows transpose", "Cells", 0, CtlType::Bool, 0, 1, 1, N_CELLS_TRANSPOSE, CTL_NO_CC, 0, nullptr, 0, ""}, \
  MC_BRAIN_TRACK(1, "Track 1", ROUTES), MC_BRAIN_TRACK(2, "Track 2", ROUTES), MC_BRAIN_TRACK(3, "Track 3", ROUTES), \
  MC_BRAIN_TRACK(4, "Track 4", ROUTES), MC_BRAIN_TRACK(5, "Track 5", ROUTES), MC_BRAIN_TRACK(6, "Track 6", ROUTES), \
  MC_BRAIN_TRACK(7, "Track 7", ROUTES), MC_BRAIN_TRACK(8, "Track 8", ROUTES), \
  {"l6.channel", "L6max MIDI channel", "L6max", 0, CtlType::Int, 1, 16, 1, N_L6_CHANNEL, CTL_NO_CC, CTL_PERSIST, nullptr, 0, ""}, \
  MC_BRAIN_STRIP(1), MC_BRAIN_STRIP(2), MC_BRAIN_STRIP(3), MC_BRAIN_STRIP(4), \
  MC_BRAIN_STRIP(5), MC_BRAIN_STRIP(6), MC_BRAIN_STRIP(7), MC_BRAIN_STRIP(8)

}  // namespace brain
}  // namespace mc
