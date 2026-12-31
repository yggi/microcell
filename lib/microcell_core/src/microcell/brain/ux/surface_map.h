#pragma once
#include <cstdint>

namespace mc {
namespace brain {

// =============================================================================================
//  KeyCompanion surface grammar — Novation Launchkey Mini MK4 (DAW mode)
// =============================================================================================
//
//   Shift + Pad 1..4   MODE      Tracks · Mixer · FX · Sequence    (hardware encoder-mode report)
//   Shift + Pad 9      MODE      Global (re-select DAW pad mode); again = back to previous mode
//   Shift + Enc ▲/▼    MODE      prev / next mode (software fallback, includes Global)
//   Enc ▲ / ▼          BANK      bank within the mode: switches the 8 encoders AND the pad layout
//   Pad ▲ / ▼          PAGE      pages the pads of the current bank (presets, steps, bars, lanes)
//   Hold '>'           CONTEXT   momentary layer: top row = tools, bottom row = picker
//   Tap '>'            VIEW      banks with a second view (Euclid: lane steps <-> all lanes)
//   Func + pad         ALT       alternate pad action (solo, copy/paste, clear lane)
//   Tap Func           MUTE      mute / unmute the active track     · Shift + Func = MIDI panic
//   Shift + Pad ▲/▼    TRACK     prev / next active track (from any mode)
//   Hold pad + encoder TARGET    encoders edit the held target (step p-locks, mixer strip, config)
//
//   Pad gesture rule: TAP = latch / toggle, HOLD = momentary (reverts on release).
//   Guarded banks (routing!) only change a value while its target pad is held; turning an
//   encoder without holding just shows the current value.
//
//   A device that plays songs has one bank more, Scenes, last in Sequence (BANKS_WITHOUT_SONGS).
//
//   Every bank row below is the complete definition of what the encoders and pads do.
// =============================================================================================
namespace ux {

enum class Mode : uint8_t { Tracks, Mixer, Fx, Sequence, Global };
constexpr uint8_t MODE_COUNT = 5;

enum class Bank : uint8_t {
  Sound, Tone,           // Tracks:   active track's voice
  MixTracks, MixL6,      // Mixer:    companion tracks, Zoom L6max
  FxMaster, TrackConfig, // FX:       master FX + performance pads, guarded routing
  Steps, Euclid, Cells,  // Sequence: step sequencer, Euclidean lanes, Cells loop player
  Global,                // Global:   scale / key / transposition, system pads
  Scenes,                // Sequence: the scenes of the song playing, on a device that plays songs (Surface::attachScenes)
};
constexpr uint8_t BANK_COUNT = 11;
constexpr uint8_t BANKS_WITHOUT_SONGS = 10;  // the rows below but the last

// Pad layout owned by a bank (Pad ▲/▼ pages within it, '>' overlays its context layer).
enum class Pads : uint8_t {
  TrackPlay,   // top: select track (group color, flashes on activity), Func = tap src → dst copies track · bottom: perform keys
  MixerStrip,  // top: hold = channel strip on encoders · bottom: mute (Func = solo), tap/hold
  FxPerform,   // top: FX target tracks · bottom: performance FX, tap/hold
  TrackPick,   // top: hold track = unlock guarded encoders for it
  Steps,       // 16 steps: tap toggle, hold = p-locks/chord rec, hold+tap = tie, Func = copy
  Euclid,      // lane view: steps of the lane, tap = flip · all-lanes view: tap lane = open it,
               // Func + lane = mute, hold lane + Func = clear (melodic: bottom row = lane mutes)
  CellsCue,    // top: mute / transpose-follow · bottom: bars, tap = jump, hold = loop bar
  GlobalTools, // top: system toggles
  Scenes,      // 16 scenes a page: tap = go there (after this one, or at the next bar), Func = the other way
};

// What Pad ▲/▼ pages.
enum class PadPage : uint8_t { None, Preset, StepPage, BarPage, ScenePage };

// What '>' does in a bank: a momentary context layer (hold), or a view toggle (tap).
enum class Context : uint8_t { None, MixerTools, StepTools, EuclidView, CellsTools, SceneTools };
constexpr bool isViewToggle(Context c) { return c == Context::EuclidView; }

// Encoder safety: Guarded banks need a held target pad to commit changes.
enum class Guard : uint8_t { Free, HoldTrackPad };

struct BankDef {
  Bank        bank;
  Mode        mode;
  const char* tag;      // 4-char OLED / TFT pill
  const char* title;    // bank grid popup title
  const char* knobs[8]; // encoder labels (Sound bank is refined per track type at runtime)
  Pads        pads;
  PadPage     padPage;
  Context     context;
  Guard       guard;
};

// clang-format off
constexpr BankDef BANKS[BANK_COUNT] = {
  // bank               mode            tag     title            encoders 1..8                                                  pads                    Pad ▲/▼             '>' context            guard
  {Bank::Sound,       Mode::Tracks,   "SND1", "Tracks: Sound",  {"Pgm",  "Fam",  "Vol",  "Pan",  "Rev",  "Cho",  "Cut",  "Res"},  Pads::TrackPlay,   PadPage::Preset,   Context::None,        Guard::Free},
  {Bank::Tone,        Mode::Tracks,   "TON2", "Tracks: Tone",   {"Atk",  "Dec",  "Rel",  "Gld",  "VRat", "VDep", "VDly", "Expr"}, Pads::TrackPlay,   PadPage::Preset,   Context::None,        Guard::Free},
  {Bank::MixTracks,   Mode::Mixer,    "MIX1", "Mixer: Tracks",  {"T1",   "T2",   "T3",   "T4",   "T5",   "T6",   "T7",   "T8"},   Pads::MixerStrip,  PadPage::None,     Context::MixerTools,  Guard::Free},
  {Bank::MixL6,       Mode::Mixer,    "L6M2", "Mixer: L6max",   {"CH1",  "CH2",  "CH3",  "CH4",  "CH5",  "CH6",  "CH7",  "CH8"},  Pads::MixerStrip,  PadPage::None,     Context::MixerTools,  Guard::Free},
  {Bank::FxMaster,    Mode::Fx,       "FX 1", "FX: Master+Perf",{"RevT", "RevL", "RevD", "ChoT", "ChoL", "ChoD", "MVol", "CMF"},  Pads::FxPerform,   PadPage::None,     Context::None,        Guard::Free},
  {Bank::TrackConfig, Mode::Fx,       "CFG2", "FX: Track Cfg",  {"Bus",  "Ch",   "Pgm",  "Bank", "TrFl", "ScLk", "Note", "-"},    Pads::TrackPick,   PadPage::None,     Context::None,        Guard::HoldTrackPad},
  {Bank::Steps,       Mode::Sequence, "STP1", "Seq: Steps",     {"BPM",  "GSwg", "Len",  "Div",  "TSwg", "Rot",  "Gate", "Prob"}, Pads::Steps,       PadPage::StepPage, Context::StepTools,   Guard::Free},
  {Bank::Euclid,      Mode::Sequence, "EUC2", "Seq: Euclid",    {"Lane", "Stp",  "Pls",  "Rot",  "Gate", "Prob", "Mut",  "Arp"},  Pads::Euclid,      PadPage::StepPage, Context::EuclidView,  Guard::Free},
  {Bank::Cells,       Mode::Sequence, "CEL3", "Seq: Cells",     {"Bar",  "Loop", "-",    "-",    "-",    "-",    "-",    "-"},    Pads::CellsCue,    PadPage::BarPage,  Context::CellsTools,  Guard::Free},
  {Bank::Global,      Mode::Global,   "GLOB", "Global",         {"Scale","Root", "TrQn", "-",    "-",    "-",    "-",    "-"},    Pads::GlobalTools, PadPage::None,     Context::None,        Guard::Free},
  {Bank::Scenes,      Mode::Sequence, "SCN4", "Seq: Scenes",    {"Bars", "Rep",  "Order","Clip", "-",    "-",    "-",    "-"},    Pads::Scenes,      PadPage::ScenePage,Context::SceneTools,  Guard::Free},
};
// clang-format on

constexpr const char* MODE_NAMES[MODE_COUNT] = {"Tracks", "Mixer", "FX", "Sequence", "Global"};

constexpr const BankDef& bankDef(Bank b) { return BANKS[static_cast<uint8_t>(b)]; }

constexpr uint8_t bankCount(Mode m) {
  uint8_t n = 0;
  for (const auto& d : BANKS) n += (d.mode == m) ? 1 : 0;
  return n;
}

// The `idx`-th bank of mode `m` (clamped to the last one).
constexpr Bank bankAt(Mode m, uint8_t idx) {
  Bank found = Bank::Sound;
  uint8_t n = 0;
  for (const auto& d : BANKS) {
    if (d.mode != m) continue;
    found = d.bank;
    if (n++ == idx) return d.bank;
  }
  return found;
}

constexpr uint8_t bankIndexInMode(Bank b) {
  uint8_t n = 0;
  for (const auto& d : BANKS) {
    if (d.bank == b) return n;
    if (d.mode == bankDef(b).mode) ++n;
  }
  return 0;
}

static_assert(bankCount(Mode::Sequence) == 4, "Sequence mode has Steps / Euclid / Cells / Scenes banks");
static_assert(BANKS[BANKS_WITHOUT_SONGS].bank == Bank::Scenes && BANKS_WITHOUT_SONGS + 1 == BANK_COUNT, "Scenes stands last, to be left out");
static_assert(bankAt(Mode::Fx, 1) == Bank::TrackConfig, "FX bank 2 is the guarded track config");
static_assert(bankIndexInMode(Bank::Cells) == 2, "Cells is the third Sequence bank");

// Euclid all-lanes view ('>'): encoders edit the global Euclid settings and lane defaults.
constexpr const char* EUCLID_GLOBAL_KNOBS[8] = {"Lane", "GPrb", "Acc", "DStp", "DVel", "DGat", "DPrb", "DRat"};

// --- Fixed pad slots inside layouts (readable names instead of magic pad numbers) ---
namespace pad {
// TrackPlay bottom row
constexpr uint8_t SUSTAIN   = 8;  // Pad 9:  hold = sustain pedal for the active track
constexpr uint8_t TRANSPOSE = 15; // Pad 16: hold = keybed transposes (sequencer, cells, bass)

// FxPerform bottom row: tap = latch, hold = momentary. Applied to the FX target tracks (top row).
enum Fx : uint8_t {
  FX_REVERB = 0, // Pad 9:  reverb send throw
  FX_CHORUS,     // Pad 10: chorus send throw
  FX_DARK,       // Pad 11: filter closes
  FX_VIBRATO,    // Pad 12: vibrato depth throw
  FX_ROLL4,      // Pad 13: beat-repeat 4 steps
  FX_ROLL2,      // Pad 14: beat-repeat 2 steps
  FX_ROLL1,      // Pad 15: beat-repeat 1 step
  FX_KILL,       // Pad 16: silence targets (gap)
  FX_COUNT
};
constexpr const char* FX_NAMES[FX_COUNT] = {"Rev Throw", "Cho Throw", "Dark", "Vibrato",
                                            "Roll 1/4", "Roll 1/8", "Roll 1/16", "Kill"};
constexpr uint8_t ROLL_STEPS[3] = {4, 2, 1};

// CellsCue top row
constexpr uint8_t CELLS_MUTE   = 0;
constexpr uint8_t CELLS_FOLLOW = 1;

// GlobalTools top row
constexpr uint8_t GLOBAL_WIFI       = 0;
constexpr uint8_t GLOBAL_PANIC      = 1;
constexpr uint8_t GLOBAL_BASS_SPLIT = 2;

// '>' context: top-row tools
constexpr uint8_t TOOL_CLEAR       = 0; // clear active pattern (Steps / Euclid)
constexpr uint8_t TOOL_DUPLICATE   = 1; // Steps: duplicate 1-16 -> 17-32 · Euclid: reset flips
constexpr uint8_t TOOL_ROT_LEFT    = 2;
constexpr uint8_t TOOL_ROT_RIGHT   = 3;
constexpr uint8_t TOOL_UNMUTE_ALL  = 0; // Mixer
constexpr uint8_t TOOL_UNSOLO_ALL  = 1; // Mixer
constexpr uint8_t TOOL_CUE_RESET   = 0; // Cells: back to the unshifted piece position
// Scenes (SceneDeck::Tool, in its order): new · empty · to the order · cut in two · stays here · at the next bar ·
// keep the order as played · leave it as it was. Bottom row: each track's next clip (Func = the one before).
} // namespace pad

} // namespace ux

}  // namespace brain
}  // namespace mc
