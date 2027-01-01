#pragma once
// fifth as the brain: mc::brain::Brain (companion's engine, microcell/brain/) on the Tab5's ports.
//   Bus A: Port A, the Unit MIDI (SAM2695, DIN out), the way round the hardware test found it.
//   Bus B: M5-Bus G6, a TRS out (the L6max on companion). Bus C: M5-Bus G52, a TRS out.
//   Bus D: M5-Bus G17, a TRS out, fifth's own.
//   USB-A: the Launchkey, through TinyUSB's host (tiny_midi_link.h).
//   USB-C: cable 0 "fifth" gets the clock; cable 1 "fifth Config" is the configuration port.
// The brain runs in its own task on core 0, every millisecond; the screen runs in loop() on core 1
// and reads a snapshot the brain task writes, so drawing never holds up MIDI. The screen is the face
// in layouts/face.json (face_view.h); a touch becomes an action the brain task applies: a control set
// (the same path a set from the configuration port takes), a step toggled, a track chosen, a pad of a
// bank's page pressed or let go and a key of the keybed played, as the Launchkey's.
// Songs (songs.h): what plays is always a song (lib microcell/brain/song_player.h), be it of one scene. The song playing
// is kept on the card as it changes (/songs/.playing/) and played again at boot, with the name of the one it came from
// (prefs "song", "songset" where that is a set).
// The Library (library_view.h), from the header: songs, scenes, patterns, instruments' sounds and touch presets listed,
// loaded, put back, saved and made new, the same way each. A row of KINDS says what a kind does; what is saved is taken in
// the brain's task and written from loop(), what is loaded read in loop() and given in the brain's task.
// Settings: the screen follows the controller's encoder bank (prefs "follow"), the way to the hardware test.
// Only main.cpp includes it.
#include <Arduino.h>
#include <M5Unified.h>
#include <atomic>
#include <cstdio>
#include <microcell/brain/brain.h>
#include <microcell/brain/patch_io.h>
#include <microcell/brain/set_io.h>
#include <microcell/brain/song_chains.h>
#include <microcell/brain/song_deck.h>
#include <microcell/brain/song_player.h>
#include <microcell/brain/song_show.h>
#include <microcell/brain/touch_presets.h>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_device_midi.h>

#include "audio.h"
#include "board_tab5.h"
#include "card_files.h"
#include "cells/chains.h"
#include "cells/slots.h"
#include "cells/sound.h"
#include "chip_sound.h"
#include "common.h"
#include "controls.h"
#include "face_view.h"
#include "header_view.h"
#include "library_view.h"
#include "rtc_clock.h"
#include "sets.h"
#include "screens.h"
#include "songs.h"
#include "settings_view.h"
#include "tiny_midi_link.h"

namespace fifth {
namespace brainmode {

static constexpr uint8_t CONFIG_CABLE = 1;

// What the screen shows, written by the brain task, read by the screen.
struct Snapshot {
  FaceState face;
  bool controller = false;
  char controllerName[16] = "";
  char bank[24] = "";
  int8_t bankIndex = -1;  // the controller's encoder bank (mc::brain::ux::Bank)
  bool usbMounted = false;
  uint32_t configMessages = 0;
};

struct State {
  mc::Storage storage{"fifth.brain"};
  TinyMidiLink link{tinyHost};
  mc::UartMidiPort busA;
  mc::UartMidiPort busB{mc::UartMidiConfig{&uartB, board::BUS_B_TX, -1, 256, 31250, "BusB"}};
  mc::UartMidiPort busC{mc::UartMidiConfig{&uartC, board::BUS_C_TX, -1, 256, 31250, "BusC"}};
  mc::UartMidiPort busD{mc::UartMidiConfig{&uartD, board::BUS_D_TX, -1, 256, 31250, "BusD"}};
  mc::UsbDeviceCable usbMusic{usbMidi, 0};
  mc::UsbDeviceCable usbConfig{usbMidi, CONFIG_CABLE};
  mc::brain::Brain brain;
  mc::brain::SongPlayer songs{brain};
  mc::brain::SongDeck deck{songs};  // on the controller's pads

  // `cells`: the Cells route's port, fifth's own instruments (cells/parts.h); `chip`: the Chip route's (chip_sound.h)
  State(bool portASwapped, mc::MidiOut* cells, mc::MidiOut* chip)
      : busA(mc::UartMidiConfig{&uartA, portASwapped ? board::BUS_A_RX : board::BUS_A_TX,
                                portASwapped ? board::BUS_A_TX : board::BUS_A_RX, 512, 31250, "BusA"}),
        brain(storage, busA, busB, busC, link, FIFTH, &busD, cells, chip) {}

  Snapshot snaps[2];
  std::atomic<uint8_t> front{0};
  uint32_t configMessages = 0;

  // the screen's touches, for the brain task to apply
  static constexpr uint8_t ACTIONS = 32;
  FaceAction actions[ACTIONS];
  std::atomic<uint8_t> aHead{0}, aTail{0};

  // a song or a track's pattern or patch taken from or given to the brain, in its task, one at a time
  static constexpr uint8_t SONG_TAKE = 1, SONG_GIVE = 2, PATTERN_TAKE = 3, PATTERN_GIVE = 4, PATCH_TAKE = 5, PATCH_GIVE = 6, TOUCH_KEEP = 7, TOUCH_BACK = 8, SONG_FIT = 9, SCENE_NAME = 10, SCENE_PUT = 11, SCENE_NEW = 12, SCENE_GONE = 13;
  std::atomic<uint8_t> setAsk{0};
  std::atomic<bool> setDone{false};
  mc::brain::SongData song;
  // SCENE_NAME: a scene of the song playing, its name as typed, and whether it took it; after SONG_TAKE the scene playing.
  // SCENE_PUT (from `song`) and SCENE_NEW say the name of the one there is now, SCENE_GONE which goes.
  uint16_t scene = 0;
  std::string sceneName;
  bool sceneNamed = false;
  // the instruments and processors it brings: on SONG_TAKE, where `whole` asks, those of its tracks that are in a slot; on SONG_FIT those
  // no program plays yet, each with a free slot for it (0: none left); on SONG_GIVE those put there
  struct Brought {
    std::string name;
    uint16_t slot = 0;
    std::vector<uint8_t> code;
    bool processor = false;
    bool is(const std::string& n, bool p) const { return name == n && processor == p; }
  };
  std::vector<Brought> brought;
  std::vector<Brought> brings;  // before SONG_FIT and SONG_GIVE: what the song's own folder has, by name
  bool whole = false;
  mc::brain::Pattern pattern;
  uint8_t patternTrack = 0;
  mc::brain::Patch patch;
  uint8_t patchTrack = 0;
  // the Touch page's presets: one to be written over, by its name or (TOUCH_BACK) its default, and all of them after
  uint8_t touchSlot = 0;
  std::string touchName;
  mc::brain::TouchPreset touchPresets[mc::brain::TOUCH_PRESET_COUNT];
  bool patchFits = false;  // the last PATCH_GIVE's: the track plays what the patch is for
  std::string patchWhy;    // and where it doesn't, why ("": another track or route by now)

  // the step the screen edits (0xFF none), the brain task's alone; let go when the track changes.
  // Held: a finger holds it (the keys toggle its notes); else its details show until stepUntil.
  uint8_t step = 0xFF, stepTrack = 0;
  bool stepHeld = false;
  bool stepBack = false;  // held while details showed: they come back when it is let go
  uint32_t stepUntil = 0;
  uint8_t stepToggles = 0;  // the keys' toggles on it last seen
};

// How long a step's details stay without a touch, a key or a turn on them.
static constexpr uint32_t DETAILS_MS = 5000;

static State* st = nullptr;
// What the Cells route plays on: null where its loader couldn't start (then the route plays nothing)
static cells::Router* cellsPort = nullptr;
// What the Chip route plays on
static mc::engine::Port* chipPort = nullptr;

// From the screen (core 1): queue what a touch asks; dropped if the brain is 32 behind.
inline bool ask(const FaceAction& act) {
  const uint8_t h = st->aHead.load(), next = static_cast<uint8_t>((h + 1) % State::ACTIONS);
  if (next == st->aTail.load()) return false;
  st->actions[h] = act;
  st->aHead.store(next);
  return true;
}

static_assert(ROUTE_CELLS == mc::brain::routes::Cells && ROUTE_CHIP == mc::brain::routes::Chip, "the face's routes");
static_assert(ROUTE_WORDS_COUNT == mc::brain::routes::ALL, "a route without its word");
static_assert(cells::FAMILIES[cells::FAMILY_COUNT - 1].first + cells::FAMILIES[cells::FAMILY_COUNT - 1].count == cells::instruments::COUNT,
              "cells/families.h's families hold every built-in instrument");
static_assert(cells::CARD_FIRST == cells::SLOT_FIRST && cells::CARD_FIRST + cells::CARD_SLOTS - 1 == cells::PROGRAM_LAST,
              "cells/families.h's card is slots.h's");
static_assert(TOOL_COUNT == static_cast<uint16_t>(mc::brain::Surface::Tool::CellsCueReset) + 1, "face_names.h's tools are Surface::Tool's");

// The step the screen edits let go: the keys play again.
inline void letStepGo() {
  st->step = 0xFF;
  st->stepHeld = false;
  st->brain.surface.setEditStep(-1);
}
// The step's details stay a while longer.
inline void stepStays() { st->stepUntil = millis() + DETAILS_MS; }

// A step chosen (FaceAction::SelectStep): held, let go (the details show, unless the keys toggled
// its notes while it was held: that was a note-edit, and the view is as it was: details that showed
// come back), opened (its details show at once), kept a while longer, or none.
inline void selectStep(const FaceAction& a) {
  auto& sf = st->brain.surface;
  if (a.index >= 32) return letStepGo();
  switch (static_cast<uint8_t>(a.value)) {
    case FaceAction::STEP_HOLD:
      st->stepBack = st->step != 0xFF && !st->stepHeld;
      st->step = static_cast<uint8_t>(a.index);
      st->stepTrack = sf.activeTrackIdx();
      st->stepHeld = true;
      sf.setEditStep(static_cast<int8_t>(a.index));
      st->stepToggles = 0;
      break;
    case FaceAction::STEP_LET_GO:
      if (st->step != a.index) break;
      if (sf.editToggleCount() && !st->stepBack) return letStepGo();
      [[fallthrough]];
    case FaceAction::STEP_OPEN:
      st->step = static_cast<uint8_t>(a.index);
      st->stepTrack = sf.activeTrackIdx();
      st->stepHeld = false;
      sf.setEditStep(static_cast<int8_t>(a.index));  // the details' keys count from here
      st->stepToggles = 0;
      stepStays();
      break;
    default:
      if (st->step == a.index) stepStays();
      break;
  }
}

// The song made (FaceAction::SongOp). What can't be done does nothing.
inline void editSong(FaceAction::SongOp op, int v) {
  auto& p = st->songs;
  if (!p.song()) return;
  switch (op) {
    case FaceAction::SONG_NEW: p.newScene(); break;
    case FaceAction::SONG_ADD: p.addToOrder(); break;
    case FaceAction::SONG_BARS: p.setBars(p.at().scene().bars + v); break;
    case FaceAction::SONG_TIMES:
      if (!mc::brain::Conductor::isAside(p.at().entry())) p.setTimes(p.song()->song.order[p.at().entry()].times + v);
      break;
    case FaceAction::SONG_SOON: p.soon(v > 0); break;
    case FaceAction::SONG_VARY: p.vary(v > 0); break;
    case FaceAction::SONG_CUT: p.cutHere(); break;
    case FaceAction::SONG_CLIP: p.switchClip(static_cast<uint8_t>(v)); break;
    case FaceAction::SONG_MOVE: p.moveEntry(static_cast<uint16_t>(v >> 8), static_cast<uint16_t>(v & 0xFF)); break;
    case FaceAction::SONG_OUT: p.takeOut(static_cast<uint16_t>(v)); break;
    case FaceAction::SONG_REMOVE: p.removeScene(static_cast<uint16_t>(v)); break;
    case FaceAction::SONG_KEEP: p.keepPlayed(v > 0); break;
    default: break;
  }
}


// In the brain task: what the screen asked.
inline void apply(const FaceAction& a) {
  auto& b = st->brain;
  // what is done to the step whose details show keeps them a while longer
  if (st->step != 0xFF && (a.kind == FaceAction::Kind::StepLock || a.kind == FaceAction::Kind::StepNote ||
                           a.kind == FaceAction::Kind::StepOn || a.kind == FaceAction::Kind::ClearStep || a.kind == FaceAction::Kind::Key ||
                           (a.kind == FaceAction::Kind::Turn && (a.index >> 8) == ENC_STEP)))
    stepStays();
  switch (a.kind) {
    case FaceAction::Kind::Set: mc::brain::setByHand(b, a.index, a.value); break;
    case FaceAction::Kind::ToggleStep:
      b.surface.touchStep(static_cast<uint8_t>(a.index & 0x1F));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::StepOn:
      b.surface.touchStepOn(static_cast<uint8_t>(a.index & 0x1F), a.value > 0);
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::SelectTrack: b.surface.selectTrack(static_cast<uint8_t>(a.index)); break;
    case FaceAction::Kind::Pad:
      b.surface.touchPad(static_cast<mc::brain::ux::Bank>(a.index >> 8), static_cast<uint8_t>(a.index & 0xFF), a.value > 0);
      break;
    case FaceAction::Kind::Key: {
      // as the Launchkey's keys: channel 1, the keybed's; a drum pad on channel 10, as its drum pads
      const uint8_t ch = (a.index & FaceAction::KEY_DRUM) ? 10 : 1;
      const uint8_t note = static_cast<uint8_t>(a.index & 0x7F), vel = static_cast<uint8_t>(a.value);
      b.surface.onLk4KeybedMsg(vel ? mc::MidiMsg::noteOn(ch, note, vel) : mc::MidiMsg::noteOff(ch, note));
      break;
    }
    case FaceAction::Kind::StepLock:
      b.surface.touchStepLock(static_cast<uint8_t>(a.index & 0x1F), static_cast<uint8_t>((a.index >> 8) & 7), static_cast<int>(a.value));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::StepNote:
      b.surface.touchStepNote(static_cast<uint8_t>(a.index & 0x1F), static_cast<int>(a.value));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::Turn: {
      using mc::brain::ux::Bank;
      const uint8_t enc = static_cast<uint8_t>(a.index & 7);
      const int d = static_cast<int>(a.value);
      switch (a.index >> 8) {
        case ENC_STEPS: b.surface.touchTurn(Bank::Steps, enc, d); break;
        case ENC_EUCLID: b.surface.touchTurn(Bank::Euclid, enc, d, false); break;
        case ENC_LANES: b.surface.touchTurn(Bank::Euclid, enc, d, true); break;
        case ENC_RATE: b.surface.touchTurn(Bank::Euclid, 1, d, false, true); break;
        case ENC_CELLS: b.surface.touchTurn(Bank::Cells, enc, d); break;
        case ENC_STEP:
          if (st->step != 0xFF) b.surface.touchStepLock(st->step, enc, d);
          break;
        default: break;
      }
      b.surface.notifyExternalConfigChanged();
      break;
    }
    case FaceAction::Kind::SelectStep: selectStep(a); break;
    case FaceAction::Kind::ClearStep:
      if (st->step != 0xFF) b.surface.touchClearStep(st->step, a.value > 0);
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::DrumLane: b.surface.touchDrumLane(static_cast<uint8_t>(a.index)); break;
    case FaceAction::Kind::Tool:
      b.surface.touchTool(static_cast<mc::brain::Surface::Tool>(a.index));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::EuclidLane: b.surface.touchEuclidLane(static_cast<uint8_t>(a.index)); break;
    case FaceAction::Kind::EuclidFlip:
      b.surface.touchEuclidFlip(static_cast<uint8_t>(a.index));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::EuclidMute:
      b.surface.touchEuclidMute(static_cast<uint8_t>(a.index));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::CellsBar: b.surface.touchCellsBar(a.index, a.value > 0); break;
    case FaceAction::Kind::Touch:
      b.touch.finger(static_cast<uint8_t>(a.value), static_cast<uint8_t>(a.index >> 7 & 0x7F), static_cast<uint8_t>(a.index & 0x7F));
      break;
    case FaceAction::Kind::SongGo: st->songs.go(a.index); break;
    case FaceAction::Kind::SongHold: st->songs.hold(a.value > 0); break;
    case FaceAction::Kind::SongEdit: editSong(static_cast<FaceAction::SongOp>(a.index), static_cast<int>(a.value)); break;
    case FaceAction::Kind::TouchEnd: b.touch.lift(static_cast<uint8_t>(a.index)); break;
    default: break;
  }
}

// The step chosen for editing: its notes and its locks, as the controller's held-step popup says them.
inline void publishStep(FaceState& f) {
  auto& b = st->brain;
  const uint32_t now = millis();
  if (st->step != 0xFF) {
    // the controller's keys toggling its notes keep the details too; they go with the track, or in time
    const uint8_t toggles = b.surface.editToggleCount();
    if (toggles != st->stepToggles) st->stepToggles = toggles, stepStays();
    if (st->stepTrack != f.track || (!st->stepHeld && static_cast<int32_t>(now - st->stepUntil) >= 0)) letStepGo();
  }
  f.step = st->step;
  f.stepHeld = st->stepHeld;
  f.stepLeft = 0;
  if (f.step != 0xFF && !f.stepHeld) {
    const int32_t left = static_cast<int32_t>(st->stepUntil - now);
    f.stepLeft = static_cast<uint8_t>(left <= 0 ? 0 : (left * 10 + DETAILS_MS - 1) / DETAILS_MS);
  }
  if (f.step == 0xFF) {
    f.stepNote[0] = 0;
    for (auto& v : f.enc[ENC_STEP]) std::snprintf(v, sizeof(v), "-");
    return;
  }
  const auto& sp = b.sequencer.track(f.track).steps[f.step];
  if (f.drums) {
    std::snprintf(f.stepNote, sizeof(f.stepNote), "Step %u  %s%s", f.step + 1u, b.surface.selectedDrumName(),
                  b.sequencer.stepHasNote(f.track, f.step, b.surface.selectedDrumNote()) ? " on" : "");
  } else if (!sp.active) {
    std::snprintf(f.stepNote, sizeof(f.stepNote), "Step %u  %s", f.step + 1u, b.sequencer.stepNoteCount(f.track, f.step) ? "off" : "rest");
  } else {
    const uint8_t nc = b.sequencer.stepNoteCount(f.track, f.step);
    char nb[8] = "---";
    const int16_t fn = b.sequencer.stepFirstNote(f.track, f.step);
    if (fn >= 0) mc::music::formatNote(static_cast<uint8_t>(fn), nb, sizeof(nb));
    if (nc > 1) std::snprintf(f.stepNote, sizeof(f.stepNote), "Step %u  %s +%u", f.step + 1u, nb, nc - 1u);
    else std::snprintf(f.stepNote, sizeof(f.stepNote), "Step %u  %s", f.step + 1u, nb);
  }
  auto& e = f.enc[ENC_STEP];
  auto lock = [](char* out, uint8_t v) {
    if (v == 0xFF) std::snprintf(out, 6, "Off");
    else std::snprintf(out, 6, "%u", v);
  };
  std::snprintf(e[0], 6, "%+d", static_cast<int>(sp.pitchOff));
  std::snprintf(e[1], 6, "%u", sp.vel);
  if (sp.tieSteps > 1) std::snprintf(e[2], 6, "%ust", sp.tieSteps);
  else if (sp.gatePct >= 100) std::snprintf(e[2], 6, "Leg");
  else std::snprintf(e[2], 6, "%u%%", sp.gatePct);
  std::snprintf(e[3], 6, "%u%%", sp.prob);
  lock(e[4], sp.cutLock);
  lock(e[5], sp.resLock);
  lock(e[6], sp.fxLock);
  std::snprintf(e[7], 6, "%ux", sp.ratchet);
}

// The pattern in detail, the drum lanes, the Euclidean lanes and the Cells piece.
inline void publishPattern(FaceState& f) {
  using mc::brain::ux::Bank;
  auto& b = st->brain;
  auto& sf = b.surface;
  const auto& tr = b.sequencer.track(f.track);
  f.drums = sf.isDrumSeqTrack();
  f.drumLane = sf.selectedDrumPadIdx();
  const uint8_t laneNote = sf.selectedDrumNote();
  for (uint8_t i = 0; i < 32; ++i) {
    const auto& sp = tr.steps[i];
    auto& v = f.stepViews[i];
    v.flags = 0;
    v.vel = sp.vel;
    v.gate = sp.gatePct;
    v.tie = sp.tieSteps;
    // its lowest note, its pitch offset added, and how many it plays
    mc::seq::StepClipboard c;
    b.sequencer.copyStep(f.track, i, c);
    int low = 128;
    for (uint8_t n = 0; n < c.noteCount; ++n) low = std::min<int>(low, c.notes[n]);
    v.notes = c.noteCount;
    v.note = low < 128 ? static_cast<uint8_t>(std::max(0, std::min(127, low + sp.pitchOff))) : 0xFF;
    // the notes it sounds, low to high (as many as the view keeps)
    v.chord = 0;
    for (uint8_t n = 0; n < c.noteCount; ++n) {
      const int sounding = std::max(0, std::min(127, c.notes[n] + (f.drums ? 0 : sp.pitchOff)));
      uint8_t at = v.chord;
      while (at > 0 && v.chordNotes[at - 1] > sounding) --at;
      if (at >= StepView::CHORD_MAX) continue;
      if (at < v.chord && v.chordNotes[at] == sounding) continue;
      for (uint8_t k = std::min<uint8_t>(v.chord, StepView::CHORD_MAX - 1); k > at; --k) v.chordNotes[k] = v.chordNotes[k - 1];
      v.chordNotes[at] = static_cast<uint8_t>(sounding);
      v.chord = std::min<uint8_t>(v.chord + 1, StepView::CHORD_MAX);
    }
    if (sp.active) v.flags |= StepView::ACTIVE;
    if (sp.active && sp.hasLocks()) v.flags |= StepView::LOCKS;
    if (b.sequencer.isStepInTieTail(f.track, i)) v.flags |= StepView::TIE;
    if (f.drums && sp.active) v.flags |= b.sequencer.stepHasNote(f.track, i, laneNote) ? StepView::LANE : StepView::GHOST;
  }
  sf.bankValues(Bank::Steps, f.enc[ENC_STEPS]);
  sf.bankValues(Bank::Euclid, f.enc[ENC_EUCLID], false);
  sf.bankValues(Bank::Euclid, f.enc[ENC_LANES], true);
  sf.bankValues(Bank::Cells, f.enc[ENC_CELLS]);
  publishStep(f);

  const auto& g = b.sequencer.euclidGlobals();
  f.laneCount = sf.euclidLaneCount();
  f.lane = sf.euclidLaneIdx();
  for (uint8_t l = 0; l < f.laneCount && l < 16; ++l) {
    mc::seq::EuclidLane lv = b.sequencer.euclidLane(f.track, l);
    lv.touch(g);
    auto& v = f.lanes[l];
    sf.euclidLaneName(l, v.name, sizeof(v.name));
    v.pulses = lv.pulses;
    v.len = lv.len();
    v.live = lv.isActive();
    v.muted = lv.muted;
    if (l == f.lane) {
      f.laneLen = lv.curLen();
      f.lanePos = lv.pos;
      f.laneHits = lv.hits();
      f.laneFlips = lv.flips;
      for (auto& e : f.enc[ENC_RATE]) e[0] = 0;
      std::snprintf(f.enc[ENC_RATE][0], 6, "%s", mc::seq::RATE_NAMES[lv.rate % mc::seq::RATE_COUNT]);
    }
  }

  const auto cs = sf.cellsStatus();
  f.cellsBars = cs.loaded ? cs.totalBars : 0;
  f.cellsBar = cs.currentBar;
  const bool window = sf.cellsPlayer && sf.cellsPlayer->isLoopWindowActive();
  f.cellsWindow = window ? (sf.cellsLoopBars ? sf.cellsLoopBars : 1) : 0;
  f.cellsWindowStart = window ? sf.cellsPlayer->loopWindowStartBar() : 0;
}

inline void publish() {
  auto& b = st->brain;
  const uint32_t now = millis();
  const uint8_t back = static_cast<uint8_t>(1 - st->front.load());
  Snapshot& s = st->snaps[back];
  FaceState& f = s.face;
  const uint16_t n = std::min<uint16_t>(b.controlTable.size(), FaceState::MAX_CONTROLS);
  for (uint16_t i = 0; i < n; ++i) f.values[i] = b.host.get(i);
  f.track = b.surface.activeTrackIdx();
  {  // the active track's instrument's knobs, by name (a part being built has none yet)
    for (auto& k : f.knobNames) k[0] = 0;
    const auto& at = b.sequencer.track(f.track);
    const int part = cellsPort && at.bus == mc::brain::routes::Cells ? cellsPort->partOf(at.midiCh) : cells::NONE;
    if (part != cells::NONE && cells::building.load(std::memory_order_acquire) != part) {
      const auto& names = cells::loaded[part].knobs;
      for (size_t k = 0; k < names.size() && k < 8; ++k) std::snprintf(f.knobNames[k], sizeof(f.knobNames[k]), "%s", names[k].c_str());
    }
  }
  // what the Sound page's picker offers a Cells track: the built-in instruments, and the card's slots by name
  f.cellsNames = cells::instruments::NAMES, f.cellsCount = cells::instruments::COUNT;
  if (b.sequencer.track(f.track).bus == mc::brain::routes::Cells) {
    uint32_t stamp = 2166136261u;
    for (int k = 0; k < cells::CARD_SLOTS; ++k) {
      std::snprintf(f.cardNames[k], sizeof(f.cardNames[k]), "%s", cells::slots::nameOf(cells::CARD_FIRST + k).c_str());
      for (const char* c = f.cardNames[k]; *c; ++c) stamp = (stamp ^ static_cast<uint8_t>(*c)) * 16777619u;
      stamp = (stamp ^ 0xFF) * 16777619u;
    }
    f.cardStamp = stamp;
  }
  for (uint8_t t = 0; t < 8; ++t) {
    const auto& tr = b.sequencer.track(t);
    auto& v = f.tracks[t];
    std::snprintf(v.label, sizeof(v.label), "%s", tr.label);
    if (tr.bus == mc::brain::routes::Cells) std::snprintf(v.patch, sizeof(v.patch), "%s", cells::slots::nameOf(tr.program).c_str());
    else if (tr.bus == mc::brain::routes::Chip) std::snprintf(v.patch, sizeof(v.patch), "%s", chipsound::presetName(tr.midiCh, tr.program));
    else std::snprintf(v.patch, sizeof(v.patch), "%s", b.surface.trackPatchName(t));
    v.route = tr.bus;
    v.channel = tr.midiCh;
    v.program = tr.program;
    v.bank = tr.bank;
    v.muted = b.sequencer.isTrackEffectivelyMuted(t);
    v.solo = tr.solo;
    v.activity = b.surface.trackActivity(t, now);
    v.hasSteps = false;
    for (uint8_t i = 0; i < tr.length && i < 32 && !v.hasSteps; ++i) v.hasSteps = tr.steps[i].active;
    v.hasLanes = false;
    const auto& g = b.sequencer.euclidGlobals();
    for (uint8_t l = 0; l < mc::seq::EuclidRig::LANES && !v.hasLanes; ++l) {
      mc::seq::EuclidLane lv = tr.euclid.lanes[l];
      if (!lv.used) continue;
      lv.touch(g);
      v.hasLanes = lv.isActive();
    }
  }
  for (auto& k : f.keysHeld) k = 0;
  for (uint8_t n = 0; n < 128; ++n)
    if (b.surface.keyHeld(n)) f.keysHeld[n >> 5] |= 1u << (n & 31);
  for (uint8_t i = 0; i < 6; ++i) {
    if (!b.touch.held(i, f.pad.held[i][0], f.pad.held[i][1])) f.pad.held[i][0] = 0xFF;
  }
  for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) {
    const auto& p = b.touch.preset(i);
    std::memcpy(f.pad.presets[i], p.name, sizeof(p.name));
    f.pad.ways[i][0] = p.values[0], f.pad.ways[i][1] = p.values[1];
  }
  f.pad.changed = b.touch.changed();
  f.pad.on = b.shape.active();
  f.pad.channel = b.shape.channel();
  for (uint8_t i = 0; i < 2; ++i) {
    f.pad.at[i] = b.shape.value(i);
    f.pad.home[i] = b.shape.home(i);
    f.pad.reaches[i] = b.shape.reaches(i);
  }
  f.pad.pathN = b.touch.looping() ? FaceState::Pad::PATH : 0;
  for (uint8_t i = 0; i < f.pad.pathN; ++i) {
    const auto& p = b.touch.point(static_cast<uint16_t>(i * b.touch.ticks() / FaceState::Pad::PATH));
    f.pad.path[i][0] = p.x, f.pad.path[i][1] = p.y;
  }
  const auto& tr = b.sequencer.track(f.track);
  f.length = tr.length;
  f.curStep = tr.curStep;
  f.steps = 0;
  for (uint8_t i = 0; i < tr.length && i < 32; ++i)
    if (tr.steps[i].active) f.steps |= 1u << i;
  f.playing = b.sequencer.isPlaying();
  f.recording = b.sequencer.isRecording();
  f.bpm = b.sequencer.bpm();
  f.beat = f.playing && (b.sequencer.tickCount() % 24u) < 6u;
  f.ports = (b.surface.surfaceActive(now) ? 1u : 0u) | (b.voices.portActive(mc::brain::ports::A, now) ? 2u : 0u) |
            (b.voices.portActive(mc::brain::ports::B, now) ? 4u : 0u) | (b.voices.portActive(mc::brain::ports::C, now) ? 8u : 0u) |
            (b.voices.portActive(mc::brain::ports::D, now) ? 16u : 0u);
  f.fxOn = b.surface.fxOnMask();
  f.fxTargets = b.surface.fxTargetMask();
  f.cellsLoaded = b.surface.cellsLoaded();
  f.cellsMuted = b.surface.cellsMuted();
  std::snprintf(f.cellsName, sizeof(f.cellsName), "%s", b.surface.cellsPieceName());
  b.sequencer.transposer().formatShort(f.transpose, sizeof(f.transpose));
  f.transposeArmed = b.sequencer.transposer().armed;
  std::snprintf(f.lastLabel, sizeof(f.lastLabel), "%s", b.surface.lastParamLabel());
  std::snprintf(f.lastValue, sizeof(f.lastValue), "%s", b.surface.lastParamValue());
  publishPattern(f);
  mc::brain::viewSong(st->songs, b.sequencer, f.song);
  f.controller = st->link.isConnected();
  s.controller = f.controller;
  st->link.name(s.controllerName, sizeof(s.controllerName));
  std::snprintf(s.bank, sizeof(s.bank), "%s", b.surface.bankTitle());
  s.bankIndex = static_cast<int8_t>(b.surface.currentBank());
  s.usbMounted = tud_mounted();
  s.configMessages = st->configMessages;
  st->front.store(back);
}

// A part's instrument built: its knobs, where it set them (and where a track turned them since), written back to the
// tracks that play it, so the screen, a set and a patch say what is heard. On the brain's task.
inline void cellsKnobsHeard() {
  static uint32_t seen[cells::PARTS] = {};
  if (!cellsPort || cells::busy()) return;
  auto& b = st->brain;
  for (int p = 0; p < cells::PARTS; ++p) {
    if (cells::loaded[p].built == seen[p]) continue;
    seen[p] = cells::loaded[p].built;
    const int ch = cellsPort->channelOf(p);
    for (uint8_t t = 0; t < 8; ++t) {
      const auto& tr = b.sequencer.track(t);
      if (tr.bus != mc::brain::routes::Cells || tr.midiCh != ch) continue;
      for (int k = 0; k < cells::KNOBS; ++k)
        b.host.knobHeard(t, static_cast<uint8_t>(k), static_cast<uint8_t>(cells::engines[p].knob(k) * 127.0f + 0.5f));
    }
  }
}

// The song playing taken, with the instrument of each of its tracks on the Cells route. On the brain's task.
inline void takeSong() {
  auto& b = st->brain;
  st->song = st->songs.taken();
  st->scene = st->songs.at().sceneNow();
  auto& s = st->song.song;
  s.device = FIFTH.id;
  s.firmware = FIFTH_VERSION;
  s.instruments.clear();
  st->brought.clear();
  for (uint8_t t = 0; t < 8; ++t) {
    const auto& tr = b.sequencer.track(t);
    const std::string name = tr.bus == mc::brain::routes::Cells ? cells::slots::nameOf(tr.program) : "";
    if (name.empty()) continue;
    s.instruments.emplace_back("t" + std::to_string(t + 1), name);
    bool known = !st->whole || tr.program < cells::instruments::COUNT;
    for (const auto& one : st->brought) known = known || one.is(name, false);
    std::vector<uint8_t> code;
    std::string found;
    if (!known && cells::slots::find(tr.program, code, found)) st->brought.push_back({name, tr.program, std::move(code)});
  }
  mc::brain::songchains::name(s, [](int slot) {
    if (slot < cells::SLOT_FIRST) return std::string();
    const std::string name = cells::slots::nameOf(slot);
    bool known = !st->whole || name.empty();
    for (const auto& one : st->brought) known = known || one.is(name, true);
    std::vector<uint8_t> code;
    std::string found;
    if (!known && cells::slots::find(slot, code, found)) st->brought.push_back({name, static_cast<uint16_t>(slot), std::move(code), true});
    return name;
  });
}
// Its tracks' programs as they are here, where another program plays the instrument now; what none plays is `brought`. An
// instrument the song brings is that one alone: a program of the same name that sounds otherwise is not it.
inline void fitSong() {
  auto& s = st->song.song;
  st->brought.clear();
  uint16_t slot = cells::SLOT_FIRST;
  // the piece of that name the song brings, and one to be put in a free slot
  const auto broughtHere = [](const std::string& name, bool processor) {
    State::Brought* own = nullptr;
    for (auto& one : st->brings)
      if (one.is(name, processor)) own = &one;
    return own;
  };
  const auto wanted = [&](const std::string& name, bool processor, const State::Brought* own) {
    for (const auto& one : st->brought)
      if (one.is(name, processor)) return;
    while (slot <= cells::PROGRAM_LAST && cells::slots::shelves.find(slot)) ++slot;
    st->brought.push_back({name, static_cast<uint16_t>(slot <= cells::PROGRAM_LAST ? slot++ : 0), own ? own->code : std::vector<uint8_t>{}, processor});
  };
  for (const auto& [track, name] : s.instruments) {
    if (mc::brain::trackOfName(track) < 0) continue;
    std::pair<std::string, float>* program = nullptr;
    for (auto& c : s.controls)
      if (c.first == track + ".program") program = &c;
    const State::Brought* own = broughtHere(name, false);
    const uint32_t hash = own ? mc::cells::library::hashOf(own->code.data(), own->code.size()) : 0;
    const int n = cells::slots::programOf(name, program ? static_cast<int>(program->second) : -1, own ? &hash : nullptr);
    if (n >= 0) {
      if (program) program->second = static_cast<float>(n);
      else s.controls.emplace_back(track + ".program", static_cast<float>(n));
      continue;
    }
    wanted(name, false, own);
  }
  mc::brain::songchains::fit(s, [&](const std::string& name, int was) {
    const State::Brought* own = broughtHere(name, true);
    const uint32_t hash = own ? mc::cells::library::hashOf(own->code.data(), own->code.size()) : 0;
    const int n = cells::slots::slotOf(name, was, own ? &hash : nullptr);
    if (n < 0) wanted(name, true, own);
    return n;
  });
}

// The brain's task: the controller, the configuration cable, the screen's writes, every millisecond.
inline void brainTask(void*) {
  auto& b = st->brain;
  uint32_t lastPublish = 0;
  for (;;) {
    const uint32_t now = millis();
    b.task(now);
    cells::slots::library.tick(now);
    cardfiles::files.tick(now);
    if (cellsPort && audio::isRunning()) cells::service(*cellsPort, cells::slots::find);  // (here, where the slots are noted)
    cellsKnobsHeard();
    cells::chains::service();
    st->songs.service();
    mc::MidiMsg m;
    while (usbMidi.poll(m)) {
      if (m.port == CONFIG_CABLE) {
        ++st->configMessages;
        b.config(m);
      }
    }
    if (const uint8_t ask = st->setAsk.load()) {
      switch (ask) {
        case State::SONG_TAKE: takeSong(); break;
        case State::SONG_FIT: fitSong(); break;
        case State::SCENE_PUT:
          st->sceneName = st->songs.addScene(std::move(st->song));
          st->song = mc::brain::SongData{};
          break;
        case State::SCENE_NEW: st->sceneName = st->songs.newScene(true) ? st->songs.at().scene().id : ""; break;
        case State::SCENE_GONE: st->sceneNamed = st->songs.removeScene(st->sceneName); break;
        case State::SCENE_NAME: st->sceneNamed = st->songs.renameScene(st->scene, st->sceneName); break;
        case State::SONG_GIVE:
          for (const auto& one : st->brought) {
            cells::slots::shelves.note(one.slot, one.name, one.code);
            cells::slots::player.changed(one.slot);
          }
          fitSong();  // (by what the song brings: a slot's name may be another piece's too)
          st->brings.clear();
          st->songs.play(std::move(st->song));
          st->song = mc::brain::SongData{};
          break;
        case State::PATTERN_TAKE: mc::brain::takePattern(b, st->patternTrack, st->pattern.name, st->pattern); break;
        case State::PATTERN_GIVE: mc::brain::givePattern(b, st->patternTrack, st->pattern); break;
        case State::PATCH_TAKE:
          mc::brain::takePatch(b, st->patchTrack, st->patch.name, st->patch);
          if (st->patch.what == mc::brain::PatchFor::Cells) st->patch.instrument = cells::slots::nameOf(st->patch.program());
          break;
        case State::PATCH_GIVE: {
          // a cells patch plays its instrument wherever that is now, or nothing
          st->patchWhy.clear();
          mc::brain::Patch& p = st->patch;
          if (p.what == mc::brain::PatchFor::Cells) {
            const int n = cells::slots::programOf(p.instrument, p.program());
            if (n < 0) {
              st->patchFits = false, st->patchWhy = "No program plays " + p.instrument + "; send it from cell-universe";
              break;
            }
            p.values[mc::brain::PATCH_PROGRAM] = static_cast<int16_t>(n);
          }
          st->patchFits = mc::brain::givePatch(b, st->patchTrack, p);
          break;
        }
        case State::TOUCH_KEEP:
        case State::TOUCH_BACK:
          if (ask == State::TOUCH_KEEP) b.touch.keep(st->touchSlot, st->touchName.c_str());
          else b.touch.give(st->touchSlot, mc::brain::TOUCH_DEFAULTS[st->touchSlot]);
          for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) st->touchPresets[i] = b.touch.preset(i);
          break;
        default: break;
      }
      st->setAsk.store(0);
      st->setDone.store(true);
    }
    while (st->aTail.load() != st->aHead.load()) {
      const uint8_t t = st->aTail.load(), next = static_cast<uint8_t>((t + 1) % State::ACTIONS);
      const FaceAction& a = st->actions[t];
      // a set followed by another of the same control: only the later one is sent
      const bool overtaken = a.kind == FaceAction::Kind::Set && next != st->aHead.load() &&
                             st->actions[next].kind == FaceAction::Kind::Set && st->actions[next].index == a.index;
      if (!overtaken) apply(a);
      st->aTail.store(next);
    }
    if (now - lastPublish >= 20) {
      lastPublish = now;
      publish();
    }
    vTaskDelay(1);
  }
}

// ---------------------------------------------------------------------------------------------------
// The screen: a header (header_view.h: the ports, the song playing, Library and Settings) over the face (layouts/face.json)
// or one of fifth's own screens (the Library, Settings), with a question or the on-screen keyboard
// over them when one is asked.

static constexpr int HEAD_H = header::HEIGHT;
enum class Screen : uint8_t { Face, Library, Settings };
static Screen screen = Screen::Face;
static FaceView* view = nullptr;
static library::View* libraryView = nullptr;
static SettingsView* settingsView = nullptr;
static ui::Dialog dialog;
static ui::TextEntry entry;
static songs::Kept current;      // what the song playing came from, as the card names it; nameless for a new one
static uint32_t baseline = 0;   // that one's music (SongFiles::music) as the brain played it when saved or loaded
static bool changed = false;    // the song playing differs from it
static uint32_t lastKept = 0;   // the music last kept on the card
static uint32_t headerGen = 0;  // bumped when the header's own text changes
static bool follow = true;      // the screen follows the controller's encoder bank
inline mc::ui::Rect below() { return {0, HEAD_H + 8, W, H - HEAD_H - 8}; }

// What a question or the keyboard is asked for, and the name it is about.
enum class Pending : uint8_t {
  None, SaveFirst, FreshSong, FirstName, FirstOver, SaveOver, NewName, NewOver, TouchPreset, TouchName, SceneMenu, SceneName, EntryMenu, KeepOrder, HardwareTest
};
static Pending pending = Pending::None;
static std::string pendingName;

// From loop(): has the brain's task take or give st->song, st->pattern or st->patch, and waits (a few ms of work).
inline bool onBrain(uint8_t ask) {
  st->setDone.store(false);
  st->setAsk.store(ask);
  for (uint32_t t0 = millis(); millis() - t0 < 2000;) {
    if (st->setDone.load()) return true;
    delay(1);
  }
  return false;
}

// The song playing now as its files, taken in the brain's task; `whole` with the instruments it needs from the slots.
inline bool takePlaying(mc::brain::SongFiles& out, const std::string& name, bool whole = false) {
  st->whole = whole;
  if (!onBrain(State::SONG_TAKE)) return false;
  st->song.song.name = name;
  st->song.song.saved = rtc::iso();
  out = mc::brain::filesOf(st->song);
  for (auto& one : st->brought)
    out.all.insert(out.all.begin(), {one.processor ? songs::SongShelf::processorPath(one.name) : songs::SongShelf::instrumentPath(one.name), std::move(one.code)});
  st->brought.clear();
  return true;
}

// The song playing kept on the card when it changed (every few seconds), and whether it differs from the one it came from.
static constexpr uint32_t KEEP_MS = 5000;
inline void keepPlaying(bool now = false) {
  static uint32_t last = 0;
  if (!now && millis() - last < KEEP_MS) return;
  last = millis();
  mc::brain::SongFiles f;
  if (!takePlaying(f, current.name)) return;
  const bool was = changed;
  changed = f.music != baseline;
  if (was != changed) ++headerGen;
  if (f.music == lastKept || !sets::ready()) return;
  std::string err;
  if (songs::shelf.write(songs::SongShelf::PLAYING, f, err)) lastKept = f.music;
  else mc::logPrintf("fifth songs: the song playing not kept: %s", err.c_str());
}

// The song playing is now `one`'s, as the brain plays it.
inline void nowPlaying(const songs::Kept& one) {
  current = one;
  prefs.putString("song", one.name.c_str());
  prefs.putBool("songset", one.set);
  changed = false;
  ++headerGen;
  mc::brain::SongFiles f;
  std::string err;
  if (!takePlaying(f, one.name)) return;
  baseline = f.music;
  if (sets::ready() && songs::shelf.write(songs::SongShelf::PLAYING, f, err)) lastKept = f.music;
}

// A song given to the brain: its instruments found among the programs, those none plays put in free slots first. False
// with why it isn't played; the one playing plays on.
inline bool giveSong(const std::string& from, mc::brain::SongData&& d, std::string& err) {
  st->song = std::move(d);
  st->brings.clear();
  for (const auto& [track, name] : st->song.song.instruments) {
    bool known = false;
    for (const auto& one : st->brings) known = known || one.is(name, false);
    State::Brought one{name, 0, {}};
    if (!known && songs::shelf.instrument(from, name, one.code)) st->brings.push_back(std::move(one));
  }
  for (const auto& [track, links] : st->song.song.processors)
    for (const std::string& name : links) {
      bool known = name.empty();
      for (const auto& one : st->brings) known = known || one.is(name, true);
      State::Brought one{name, 0, {}, true};
      if (!known && songs::shelf.processor(from, name, one.code)) st->brings.push_back(std::move(one));
    }
  if (!onBrain(State::SONG_FIT)) return err = "the brain did not answer", false;
  for (auto& one : st->brought) {
    std::string why;
    if (one.code.empty() || !(one.processor ? mc::cells::Processor::check(one.code.data(), one.code.size(), why) : cells::slots::player.plays(0, one.code, why)))
      return err = (one.processor ? "no slot holds the processor " : "no program plays ") + one.name + ", and the song doesn't bring it", false;
    if (!one.slot) return err = "no slot is free for " + one.name, false;
  }
  for (const auto& one : st->brought)
    if (!cells::slots::shelves.put(one.slot, one.name, one.code)) return err = "the card did not take " + one.name, false;
  return onBrain(State::SONG_GIVE) || (err = "the brain did not answer", false);
}

inline void openScreen(Screen to) {
  screen = to;
  dialog.close();
  entry.close();
  pending = Pending::None;
  ++headerGen;
  if (to != Screen::Face) ask({FaceAction::Kind::SelectStep, 0xFF, 0});  // a step edited is let go: the keys play
  if (to == Screen::Face) view->choose(view->page());  // the face again, all of it
}

// ---- the Touch page's presets: one held is written over, or put back

static uint8_t touchSlot = 0;

// The name of a way a preset sets, short enough for two of them.
inline std::string wayName(uint8_t axis) { return mc::brain::TOUCH_AXES[axis % static_cast<uint8_t>(mc::brain::TouchAxis::COUNT)]; }

inline float valueOf(const FaceState& f, uint16_t nrpn) {
  const int i = st->brain.controlTable.indexOfNrpn(nrpn);
  return i < 0 ? 0 : f.values[i];
}
inline void askTouchPreset(uint8_t slot, const FaceState& f) {
  touchSlot = slot % mc::brain::TOUCH_PRESET_COUNT;
  pending = Pending::TouchPreset;
  const uint8_t* was = f.pad.ways[touchSlot];
  dialog.ask("Preset " + std::to_string(touchSlot + 1) + ", " + f.pad.presets[touchSlot],
             {"It sets " + wayName(was[0]) + " across and " + wayName(was[1]) + " up.",
              "Now set: " + wayName(static_cast<uint8_t>(valueOf(f, mc::brain::N_TOUCH_X))) + " across, " + wayName(static_cast<uint8_t>(valueOf(f, mc::brain::N_TOUCH_Y))) + " up."},
             {"Save what is set", "Built-in back", "Cancel"});
}

// The name offered for it: its own while it sets the same, else the two ways'.
inline std::string touchNameFor(const FaceState& f) {
  const auto& t = st->brain.controlTable;
  const uint8_t x = static_cast<uint8_t>(f.values[t.indexOfNrpn(mc::brain::N_TOUCH_X)]), y = static_cast<uint8_t>(f.values[t.indexOfNrpn(mc::brain::N_TOUCH_Y)]);
  if (f.pad.ways[touchSlot][0] == x && f.pad.ways[touchSlot][1] == y) return f.pad.presets[touchSlot];
  return (wayName(x).substr(0, 5) + " " + wayName(y).substr(0, 6)).substr(0, mc::brain::TOUCH_PRESET_NAME);
}

// ---- the song made: a scene or an entry of the order held, the order as it was played

static uint16_t held = 0;            // the scene, or the entry
static std::string heldName;         // its scene's name

inline void askSongMenu(bool entry_, uint16_t which, const mc::brain::SongView& v) {
  if (which >= (entry_ ? v.entries : v.scenes)) return;
  held = which;
  char line[64];
  if (entry_) {
    const auto& e = v.order[which];
    heldName = v.sceneOf(which).name;
    pending = Pending::EntryMenu;
    std::snprintf(line, sizeof(line), "Place %u of %u in the order, played %u time%s.", which + 1u, v.entries, e.times, e.times == 1 ? "" : "s");
    if (v.entries > 1) dialog.ask(heldName, {line, "Taken out, the scene stays in the song."}, {"Take it out", "Cancel"});
    else dialog.ask(heldName, {line, "It is the only one."}, {"OK"});
    return;
  }
  heldName = v.scene[which].name;
  pending = Pending::SceneMenu;
  int places = 0;
  for (int i = 0; i < v.entries; ++i) places += v.order[i].scene == which;
  std::snprintf(line, sizeof(line), "%u bar%s, %d time%s in the order.", v.scene[which].bars, v.scene[which].bars == 1 ? "" : "s", places, places == 1 ? "" : "s");
  if (v.scenes > 1) dialog.ask(heldName, {line, "Removed, it goes from the order too" + std::string(which == v.sceneNow() ? ", once it has been played." : ".")}, {"Rename", "Remove", "Cancel"});
  else dialog.ask(heldName, {line}, {"Rename", "Cancel"});
}
inline void nameScene(const std::string& typed) {
  if (mc::brain::songedit::nameFrom(typed).empty()) return;
  entry.close();
  pending = Pending::None;
  view->choose(view->page());
  st->scene = held;
  st->sceneName = typed;
  if (!onBrain(State::SCENE_NAME) || !st->sceneNamed) dialog.ask("Still " + heldName, {"Another scene has that name."}, {"OK"});
}
// Once Record or the song stops: whether the scenes played by hand are the order now.
inline void offerOrder(const mc::brain::SongView& v) {
  static bool asked = false;
  if (!v.offered) asked = false;
  if (!v.offered || asked || screen != Screen::Face || dialog.open() || entry.open()) return;
  asked = true;
  pending = Pending::KeepOrder;
  dialog.ask("Keep the order you played?", {std::to_string(v.offered) + (v.offered == 1 ? " scene" : " scenes") + " in a row, with their repeats.", "It takes the place of the order there is."}, {"Keep it", "No"});
}

// In the brain's task (written over with what is set, or its default), then on the card.
inline void writeTouchPreset(uint8_t ask, const std::string& name) {
  st->touchSlot = touchSlot;
  st->touchName = name;
  if (!onBrain(ask)) return mc::logPrintf("fifth touch: the brain did not answer; the preset stays");
  std::string err;
  if (!sets::writeFile(sets::TOUCH, mc::brain::writeTouchPresets(st->touchPresets), err)) {
    mc::logPrintf("fifth touch: presets not kept: %s", err.c_str());
    dialog.ask("Kept until fifth is switched off", {"The card did not take the presets: " + err + "."}, {"OK"});
  }
}

// ---- the Library (library_view.h): a row a kind of thing fifth keeps, what it lists and what each key does

using library::Details;
using library::Item;
using library::Key;
static bool thenLoads = false;            // what a song saved first makes way for: the one chosen, or an empty one
static std::vector<songs::Kept> songsListed;
static std::string patchOn[8];            // the patch each track last loaded or was saved as: the name offered next
// What Put back gives: each as it was before the first load since the Library opened or the track changed; the scenes
// put in the song, the last one first.
static std::optional<mc::brain::Pattern> patternBefore;
static std::optional<mc::brain::Patch> patchBefore;
static std::optional<mc::brain::TouchPreset> touchBefore;
static std::vector<std::string> scenesPut;

inline std::string trackWords(const FaceState& f) {
  char b[24];
  std::snprintf(b, sizeof(b), "T%u %s", f.track + 1u, f.tracks[f.track].label);
  return b;
}
inline bool silent(std::string& err) { return err = "the brain did not answer", false; }

namespace kinds {

// ---- songs: all that plays

inline std::vector<Item> songItems(const FaceState&) {
  keepPlaying(true);  // (so what changed is known)
  songsListed = songs::list();
  std::vector<Item> out;
  for (const auto& k : songsListed) out.push_back({k.name, k == current ? "playing" : k.set ? "set" : "", !k.set});
  return out;
}
inline std::string songNow(const FaceState&) {
  return "Playing: " + (current.name.empty() ? std::string("a new song, not saved") : current.name + (changed ? ", changed since it was saved" : ""));
}
inline void songDescribe(const FaceState&, int i, Details& d) {
  std::string err;
  mc::brain::SongData s;
  if ((d.ok = songs::load(songsListed[i], s, err))) d.lines = library::describeSong(s.song);
  else d.lines = {"Not readable: " + err};
}
inline bool songLoad(const FaceState&, int i, std::string& err) {
  const songs::Kept one = songsListed[i];
  mc::brain::SongData d;
  if (!songs::load(one, d, err) || !giveSong(one.set ? "" : one.name, std::move(d), err)) return false;
  mc::logPrintf("fifth songs: loaded %s", one.name.c_str());
  nowPlaying(one);
  for (auto& n : patchOn) n.clear();
  scenesPut.clear();
  return true;
}
inline bool songSave(const FaceState&, int, const std::string& name, std::string& err) {
  mc::brain::SongFiles f;
  if (!takePlaying(f, name, true)) return silent(err);
  if (!songs::shelf.write(name, f, err)) return false;
  mc::logPrintf("fifth songs: saved %s", name.c_str());
  nowPlaying({name, false});
  return true;
}
// Empty, the tracks' sounds and the mix as they are, or as new (songedit::fresh says what stays then)
inline bool songFresh(bool asNew, std::string& err) {
  mc::brain::SongData d = mc::brain::songedit::empty();
  d.song.controls = mc::brain::songedit::fresh(st->brain.controlTable, asNew);
  if (!giveSong("", std::move(d), err)) return false;
  nowPlaying({});
  for (auto& n : patchOn) n.clear();
  scenesPut.clear();
  return true;
}
inline std::string songOffered(const FaceState&) { return current.set && !songs::shelf.has(current.name) ? current.name : songs::newName(); }

// ---- scenes: a song of one, put in the song playing beside its own

inline std::vector<Item> sceneItems(const FaceState&) {
  std::vector<Item> out;
  auto names = songs::scenes.list();
  std::sort(names.begin(), names.end());
  for (auto& n : names) out.push_back({std::move(n), "", true});
  return out;
}
inline std::string sceneNow(const FaceState& f) {
  if (!f.song.on) return "";
  const auto& one = f.song.scene[f.song.sceneNow()];
  return "Playing: " + std::string(one.name) + ", " + std::to_string(one.bars) + (one.bars == 1 ? " bar" : " bars");
}
inline void sceneDescribe(const FaceState&, int, Details& d) {
  std::string err;
  mc::brain::SongData s;
  if ((d.ok = songs::scenes.read(libraryView->item()->name, s, err))) d.lines = library::describeScene(s);
  else d.lines = {"Not readable: " + err};
}
inline bool sceneLoad(const FaceState&, int, std::string& err) {
  const std::string name = libraryView->item()->name;
  if (!songs::scenes.read(name, st->song, err)) return false;
  const std::string id = mc::brain::songedit::nameFrom(name);  // (by the name it has on the card now)
  if (!id.empty()) st->song.song.scenes[0].id = id;
  if (!onBrain(State::SCENE_PUT)) return silent(err);
  if (st->sceneName.empty()) return err = "the song has as many scenes as it can", false;
  scenesPut.push_back(st->sceneName);
  return true;
}
inline bool sceneSave(const FaceState&, int, const std::string& name, std::string& err) {
  st->whole = false;
  if (!onBrain(State::SONG_TAKE)) return silent(err);
  mc::brain::SongData one = mc::brain::songedit::alone(std::move(st->song), st->scene);
  one.song.name = name;
  one.song.saved = rtc::iso();
  return songs::scenes.write(name, mc::brain::filesOf(one), err);
}
inline bool sceneFresh(const FaceState&, int, std::string& err) {
  if (!onBrain(State::SCENE_NEW)) return silent(err);
  if (st->sceneName.empty()) return err = "the song has as many scenes as it can", false;
  scenesPut.push_back(st->sceneName);
  return true;
}
inline bool sceneBack(const FaceState&, std::string& err) {
  st->sceneName = scenesPut.back();
  if (!onBrain(State::SCENE_GONE)) return silent(err);
  if (!st->sceneNamed) return err = "another is still being played to its end, or it is gone", false;
  scenesPut.pop_back();
  return true;
}
inline std::string sceneOffered(const FaceState& f) { return f.song.on ? f.song.scene[f.song.sceneNow()].name : "scene"; }

// ---- patterns: the active track's steps, length and rate

inline bool patternAt(int i, mc::brain::Pattern& p, std::string& err) {
  const auto presets = mc::brain::presetPatterns();
  if (i < static_cast<int>(presets.size())) return p = presets[i], true;
  return sets::loadPattern(libraryView->item()->name, p, err);
}
inline std::vector<Item> patternItems(const FaceState&) {
  std::vector<Item> out;
  for (const auto& p : mc::brain::presetPatterns()) out.push_back({p.name, "preset", false});
  for (auto& n : sets::list(sets::PATTERNS)) out.push_back({std::move(n), "", true});
  return out;
}
inline std::string patternNow(const FaceState& f) {
  int n = 0;
  for (const auto& v : f.stepViews) n += (v.flags & StepView::ACTIVE) != 0;
  return trackWords(f) + ": " + (n ? std::to_string(n) + (n == 1 ? " step" : " steps") : std::string("no steps"));
}
inline void patternDescribe(const FaceState&, int i, Details& d) {
  mc::brain::Pattern p;
  std::string err;
  if (!(d.ok = patternAt(i, p, err))) return d.lines = {"Not readable: " + err}, void();
  d.lines = {library::describePattern(p)};
  d.steps = std::move(p);
}
inline bool givePattern(const FaceState& f, const mc::brain::Pattern& p, std::string& err) {
  st->patternTrack = f.track;
  if (!patternBefore) {
    st->pattern.name.clear();
    if (!onBrain(State::PATTERN_TAKE)) return silent(err);
    patternBefore = st->pattern;
  }
  st->pattern = p;
  return onBrain(State::PATTERN_GIVE) || silent(err);
}
inline bool patternLoad(const FaceState& f, int i, std::string& err) {
  mc::brain::Pattern p;
  return patternAt(i, p, err) && givePattern(f, p, err);
}
inline bool patternSave(const FaceState& f, int, const std::string& name, std::string& err) {
  st->pattern.name = name;
  st->patternTrack = f.track;
  if (!onBrain(State::PATTERN_TAKE)) return silent(err);
  return sets::save(name, mc::brain::writePattern(st->pattern), err, sets::PATTERNS);
}
inline bool patternFresh(const FaceState& f, int, std::string& err) { return givePattern(f, mc::brain::Pattern{}, err); }
inline bool patternBack(const FaceState& f, std::string& err) {
  if (!givePattern(f, *patternBefore, err)) return false;
  return patternBefore.reset(), true;
}
inline std::string patternOffered(const FaceState& f) { return std::string(f.tracks[f.track].label) + " pattern"; }

// ---- instruments: the active track's sound (a patch), for what plays it

inline mc::brain::PatchFor patchKind(const TrackView& t) {
  using mc::brain::PatchFor;
  if (t.route == mc::brain::routes::Cells) return PatchFor::Cells;
  if (t.route == mc::brain::routes::Chip) return PatchFor::Chip;
  const bool sam = t.route == mc::brain::routes::Sam || t.route == mc::brain::routes::SamAndExt;
  return !sam ? PatchFor::External : t.channel == 10 ? PatchFor::SamDrums : PatchFor::Sam;
}
// Whether what it plays has a default: the SAM2695's instruments alone
inline bool hasDefault(const TrackView& t) { return patchKind(t) == mc::brain::PatchFor::Sam || patchKind(t) == mc::brain::PatchFor::SamDrums; }
inline mc::brain::Patch defaultOf(const TrackView& t) { return mc::brain::defaultPatch(t.program, patchKind(t) == mc::brain::PatchFor::SamDrums); }
inline std::string patchDirOf(const FaceState& f) { return sets::patchDir(patchKind(f.tracks[f.track])); }

inline bool patchAt(const FaceState& f, int i, mc::brain::Patch& p, std::string& err) {
  const auto& t = f.tracks[f.track];
  if (i == 0 && hasDefault(t)) return p = defaultOf(t), true;
  return sets::loadPatch(libraryView->item()->name, patchKind(t), p, err);
}
inline std::vector<Item> patchItems(const FaceState& f) {
  const auto& t = f.tracks[f.track];
  std::vector<Item> out;
  if (hasDefault(t)) out.push_back({defaultOf(t).name, "default", false});
  auto names = sets::list(patchDirOf(f).c_str());
  std::reverse(names.begin(), names.end());  // by the alphabet
  for (auto& n : names) out.push_back({n, n == patchOn[f.track] ? "loaded" : "", true});
  return out;
}
inline std::string patchNow(const FaceState& f) { return trackWords(f) + ": " + f.tracks[f.track].patch; }
inline void patchDescribe(const FaceState& f, int i, Details& d) {
  mc::brain::Patch p;
  std::string err;
  if (!(d.ok = patchAt(f, i, p, err))) return d.lines = {"Not readable: " + err}, void();
  d.lines = {library::instrumentOf(p)};
  d.sound = p;
}
inline bool givePatch(const FaceState& f, const mc::brain::Patch& p, std::string& err) {
  st->patchTrack = f.track;
  if (!patchBefore) {
    st->patch.name.clear();
    if (!onBrain(State::PATCH_TAKE)) return silent(err);
    patchBefore = st->patch;
  }
  st->patch = p;
  if (!onBrain(State::PATCH_GIVE)) return silent(err);
  return st->patchFits || (err = st->patchWhy.empty() ? "another track or route by now" : st->patchWhy, false);
}
inline bool patchLoad(const FaceState& f, int i, std::string& err) {
  mc::brain::Patch p;
  if (!patchAt(f, i, p, err) || !givePatch(f, p, err)) return false;
  return patchOn[f.track] = libraryView->item()->own ? libraryView->item()->name : "", true;
}
inline bool patchSave(const FaceState& f, int, const std::string& name, std::string& err) {
  st->patch.name = name;
  st->patchTrack = f.track;
  if (!onBrain(State::PATCH_TAKE)) return silent(err);
  if (!sets::save(name, mc::brain::writePatch(st->patch), err, sets::patchDir(st->patch.what).c_str())) return false;
  mc::logPrintf("fifth patches: saved %s", name.c_str());
  return patchOn[f.track] = name, true;
}
inline bool patchFresh(const FaceState& f, int, std::string& err) {
  if (!givePatch(f, defaultOf(f.tracks[f.track]), err)) return false;
  return patchOn[f.track].clear(), true;
}
inline bool patchBack(const FaceState& f, std::string& err) {
  if (!givePatch(f, *patchBefore, err)) return false;
  return patchBefore.reset(), patchOn[f.track].clear(), true;
}
inline std::string patchOffered(const FaceState& f) { return patchOn[f.track].empty() ? f.tracks[f.track].patch : patchOn[f.track]; }

// ---- the Touch page's presets: twelve places

inline std::vector<Item> touchItems(const FaceState& f) {
  std::vector<Item> out;
  for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) out.push_back({f.pad.presets[i], std::to_string(i + 1), true});
  return out;
}
inline std::string touchNow(const FaceState& f) {
  return "Set now: " + wayName(static_cast<uint8_t>(valueOf(f, mc::brain::N_TOUCH_X))) + " across, " + wayName(static_cast<uint8_t>(valueOf(f, mc::brain::N_TOUCH_Y))) + " up";
}
inline void touchDescribe(const FaceState& f, int i, Details& d) {
  d.lines = {"Across|" + wayName(f.pad.ways[i][0]), "Up|" + wayName(f.pad.ways[i][1])};
}
inline void setTouch(uint16_t nrpn, float v) { ask({FaceAction::Kind::Set, static_cast<uint16_t>(st->brain.controlTable.indexOfNrpn(nrpn)), v}); }
inline bool touchLoad(const FaceState& f, int i, std::string&) {
  if (!touchBefore) {
    touchBefore.emplace();
    for (uint8_t k = 0; k < mc::brain::TOUCH_FIELD_COUNT; ++k) touchBefore->values[k] = static_cast<uint8_t>(valueOf(f, mc::brain::TOUCH_PRESET_FIELDS[k]));
  }
  return setTouch(mc::brain::N_TOUCH_PRESET, static_cast<float>(i + 1)), true;
}
inline bool touchSave(const FaceState&, int i, const std::string& name, std::string&) {
  touchSlot = static_cast<uint8_t>(i);
  return writeTouchPreset(State::TOUCH_KEEP, name), true;  // (it says itself where the card doesn't take it)
}
inline bool touchFresh(const FaceState&, int i, std::string&) {
  touchSlot = static_cast<uint8_t>(i);
  return writeTouchPreset(State::TOUCH_BACK, ""), true;
}
inline bool touchBack(const FaceState&, std::string&) {
  for (uint8_t k = 0; k < mc::brain::TOUCH_FIELD_COUNT; ++k) setTouch(mc::brain::TOUCH_PRESET_FIELDS[k], touchBefore->values[k]);
  return touchBefore.reset(), true;
}

inline bool always(const FaceState&) { return true; }
inline bool never() { return false; }

struct Kind {
  const char *tab, *one, *fresh;  // its tab, one of it in a sentence, the words on New
  const char* playing;            // what is saved, in a sentence
  bool ofTrack;                   // the active track's
  bool places;                    // a fixed number of them: saved over, never as new
  std::vector<Item> (*items)(const FaceState&);
  std::string (*now)(const FaceState&);
  void (*describe)(const FaceState&, int, Details&);
  bool (*load)(const FaceState&, int, std::string& err);
  bool (*save)(const FaceState&, int, const std::string& name, std::string& err);
  bool (*has)(const FaceState&, const std::string& name);
  std::string (*offered)(const FaceState&);
  bool (*canFresh)(const FaceState&);
  bool (*make)(const FaceState&, int, std::string& err);  // null: asks first (a song)
  bool (*canBack)();
  bool (*back)(const FaceState&, std::string& err);
};
static constexpr uint8_t SONGS = 0, PATTERNS = 2, INSTRUMENTS = 3;
static const Kind KINDS[] = {
    {"Songs", "song", "New song", "the song playing", false, false, songItems, songNow, songDescribe, songLoad, songSave,
     [](const FaceState&, const std::string& n) { return songs::shelf.has(n); }, songOffered, always, nullptr, never, nullptr},
    {"Scenes", "scene", "New scene", "the scene playing", false, false, sceneItems, sceneNow, sceneDescribe, sceneLoad, sceneSave,
     [](const FaceState&, const std::string& n) { return songs::scenes.has(n); }, sceneOffered, always, sceneFresh,
     [] { return !scenesPut.empty(); }, sceneBack},
    {"Patterns", "pattern", "New pattern", "this track's steps", true, false, patternItems, patternNow, patternDescribe, patternLoad, patternSave,
     [](const FaceState&, const std::string& n) { return sets::exists(n, sets::PATTERNS); }, patternOffered, always, patternFresh,
     [] { return patternBefore.has_value(); }, patternBack},
    {"Instruments", "instrument", "New", "this track's sound", true, false, patchItems, patchNow, patchDescribe, patchLoad, patchSave,
     [](const FaceState& f, const std::string& n) { return sets::exists(n, patchDirOf(f).c_str()); }, patchOffered,
     [](const FaceState& f) { return hasDefault(f.tracks[f.track]); }, patchFresh, [] { return patchBefore.has_value(); }, patchBack},
    {"Touch", "preset", "Built-in back", "what is set", false, true, touchItems, touchNow, touchDescribe, touchLoad, touchSave,
     [](const FaceState&, const std::string&) { return false; }, [](const FaceState& f) { return touchNameFor(f); }, always, touchFresh,
     [] { return touchBefore.has_value(); }, touchBack},
};
static constexpr uint8_t COUNT = sizeof(KINDS) / sizeof(KINDS[0]);

}  // namespace kinds

static uint8_t kindAt = 0;        // the tab, kept while the Library is closed
static uint32_t libraryKey = 0;   // what the tab was filled for: the track and what plays it, or the presets' names
static std::string libraryNow;

inline const kinds::Kind& kind() { return kinds::KINDS[kindAt]; }
inline uint32_t libraryKeyOf(const FaceState& f) {
  if (kind().places) return mc::files::hashOf(reinterpret_cast<const uint8_t*>(f.pad.presets), sizeof(f.pad.presets));
  if (!kind().ofTrack) return 0;
  const auto& t = f.tracks[f.track];
  return static_cast<uint32_t>(f.track) << 16 | static_cast<uint32_t>(kinds::patchKind(t)) << 8 | t.program;
}

// The chosen one's details, and which keys do something with it
inline void describeChosen(const FaceState& f) {
  const auto& k = kind();
  Details d;
  const Item* one = libraryView->item();
  if (one) k.describe(f, libraryView->chosen(), d);
  const bool card = sets::ready(), reads = one && d.ok;
  libraryView->details(std::move(d));
  libraryView->key(Key::New, k.fresh, k.canFresh(f));
  libraryView->key(Key::Load, k.ofTrack ? "Load into T" + std::to_string(f.track + 1) : "Load", reads);
  libraryView->key(Key::PutBack, "Put back", k.canBack());
  libraryView->key(Key::SaveOver, "Save over it", one && one->own && (card || k.places));
  libraryView->key(Key::SaveNew, k.places ? "" : "Save as new", card && !k.places);
}
inline void showLibrary(const FaceState& f, const std::string& note = "", bool wrong = false) {
  const auto& k = kind();
  libraryKey = libraryKeyOf(f);
  auto items = k.items(f);
  libraryView->show(kindAt, std::move(items), libraryNow = k.now(f));
  if (note.empty() && !sets::ready()) libraryView->say(card::notMountedWhy(), true);
  else libraryView->say(note, wrong);
  describeChosen(f);
}
inline void openLibrary(uint8_t which, const FaceState& f) {
  openScreen(Screen::Library);
  kindAt = which;
  patternBefore.reset(), patchBefore.reset(), touchBefore.reset(), scenesPut.clear();
  showLibrary(f);
}
// What a key did, said over the list
inline void did(const FaceState& f, bool ok, const std::string& what, const std::string& err) {
  showLibrary(f, ok ? what : "Nothing done: " + err, !ok);
}
inline void loadChosen(const FaceState& f) {
  const std::string name = libraryView->item()->name;
  std::string err;
  const bool ok = kind().load(f, libraryView->chosen(), err);
  did(f, ok, "Loaded " + name, err);
}
inline bool saveAs(const FaceState& f, const std::string& name) {
  std::string err;
  const bool ok = kind().save(f, libraryView->chosen(), name, err);
  did(f, ok, "Saved " + name, err);
  if (ok) libraryView->choose(name, true), describeChosen(f);
  return ok;
}
inline void askFresh() {
  pending = Pending::FreshSong;
  dialog.ask("Start an empty song?", {"One scene of 4 bars with nothing on its tracks.", "Keep the instruments, or have all sounds and settings as new;", "routes, channels and the L6max stay either way."},
             {"Keep instruments", "All as new", "Cancel"});
}
// The song playing makes way: saved first, if the person says so
inline void makeWay(bool loads, const FaceState& f) {
  thenLoads = loads;
  if (!loads) return askFresh();
  loadChosen(f);
}

inline void libraryKeyTap(Key key, const FaceState& f) {
  const auto& k = kind();
  std::string err;
  switch (key) {
    case Key::New:
    case Key::Load:
      if (kindAt == kinds::SONGS) {
        keepPlaying(true);
        if (!changed) return makeWay(key == Key::Load, f);
        thenLoads = key == Key::Load;
        pending = Pending::SaveFirst;
        return dialog.ask("Save the song playing first?",
                          {current.name.empty() ? "The song playing was never saved." : "The song playing has changes since " + current.name + ".",
                           thenLoads ? "Loading " + libraryView->item()->name + " replaces it." : "A new song replaces it."},
                          {"Save it first", "Don't save", "Cancel"});
      }
      if (key == Key::Load) return loadChosen(f);
      {
        const bool ok = k.make(f, libraryView->chosen(), err);
        return did(f, ok, k.places ? "As built in" : std::string("A new ") + k.one, err);
      }
    case Key::PutBack: {
      const bool ok = k.back(f, err);
      return did(f, ok, "As it was before", err);
    }
    case Key::SaveOver:
      pendingName = libraryView->item()->name;
      if (k.places) {  // (a place is named with what it is given)
        touchSlot = static_cast<uint8_t>(libraryView->chosen());
        pending = Pending::TouchName;
        return entry.begin("A name for preset " + std::to_string(touchSlot + 1) + " (12 letters)", k.offered(f));
      }
      pending = Pending::SaveOver;
      return dialog.ask("Save over " + pendingName + "?", {std::string("The ") + k.one + " kept as " + pendingName, std::string("is replaced by ") + k.playing + "."}, {"Save over it", "Cancel"}, true);
    case Key::SaveNew:
      pending = Pending::NewName;
      return entry.begin(std::string("A name for ") + k.playing, mc::brain::setFileName(k.offered(f)));
    default: break;
  }
}
inline void libraryTap(int x, int y, const FaceState& f) {
  switch (libraryView->tap(x, y)) {
    case library::View::Ask::Close: openScreen(Screen::Face); break;
    case library::View::Ask::Tab:
      kindAt = libraryView->tapped();
      showLibrary(f);
      break;
    case library::View::Ask::Choose:
      libraryView->say("");
      describeChosen(f);
      break;
    case library::View::Ask::Key: libraryKeyTap(libraryView->asked(), f); break;
    default: break;
  }
}
// Saved; what was to come after a song saved first comes then: the one that was chosen, or an empty one.
inline void savedFirst(const std::string& name, bool first, const FaceState& f) {
  const songs::Kept one = first && thenLoads ? songsListed[libraryView->chosen()] : songs::Kept{};
  if (!saveAs(f, name) || !first) return;
  if (thenLoads)
    for (size_t i = 0; i < songsListed.size(); ++i)
      if (songsListed[i] == one) libraryView->chooseAt(i);
  makeWay(thenLoads, f);
}
// A name typed for what is saved: kept, or asked about where the card has one by it. `first`: a song that makes way.
inline void named(const std::string& typed, bool first, const FaceState& f) {
  const std::string name = mc::brain::setFileName(typed.substr(std::min(typed.size(), typed.find_first_not_of(". "))));
  if (name.empty()) return;
  entry.close();
  libraryView->redraw();
  if (kind().has(f, name)) {
    pending = first ? Pending::FirstOver : Pending::NewOver;
    pendingName = name;
    return dialog.ask("Save over " + name + "?", {std::string("The card already has a ") + kind().one + " by that name.", std::string("It is replaced by ") + kind().playing + "."},
                      {"Save over it", "Cancel"}, true);
  }
  pending = Pending::None;
  savedFirst(name, first, f);
}

// The track, its route or its program changed on the controller while the Library is open, or what plays went on.
inline void libraryFollows(const FaceState& f) {
  const uint32_t key = libraryKeyOf(f);
  if (key != libraryKey) {
    if (kind().ofTrack && key >> 8 != libraryKey >> 8) patternBefore.reset(), patchBefore.reset();
    return showLibrary(f, libraryView->said(), libraryView->wrong());
  }
  std::string now = kind().now(f);
  if (now != libraryNow) libraryView->now(libraryNow = std::move(now));
}

// ---- the Settings screen

inline void showSettings(const Snapshot& s) {
  std::vector<std::string> about;
  about.push_back(std::string("fifth ") + FIFTH_VERSION);
  about.push_back(std::string("Controller (USB-A): ") + (s.controller ? s.controllerName : "none"));
  about.push_back(std::string("Computer (USB-C): ") + (s.usbMounted ? "connected" : "not connected"));
  about.push_back(std::string("Card: ") + (sets::ready() ? card::way() : card::notMountedWhy()));
  settingsView->show(follow, about);
}

inline void settingsTap(int x, int y, const Snapshot& s) {
  switch (settingsView->tap(x, y)) {
    case SettingsView::Ask::Follow:
      follow = !follow;
      prefs.putBool("follow", follow);
      showSettings(s);
      break;
    case SettingsView::Ask::HardwareTest:
      pending = Pending::HardwareTest;
      dialog.ask("Restart into the hardware test?", {"The brain stops until the test's header is tapped.", "The song playing is kept."},
                 {"Restart", "Cancel"});
      break;
    case SettingsView::Ask::Back: openScreen(Screen::Face); break;
    default: break;
  }
}

// ---- a question answered, a name typed

inline void answered(int a, const Snapshot& s) {
  dialog.close();
  const Pending p = pending;
  pending = Pending::None;
  libraryView->redraw();
  settingsView->redraw();
  if (screen == Screen::Face) view->choose(view->page());  // what the question lay over
  switch (p) {
    case Pending::SaveFirst:
      if (a == 0) {
        pending = Pending::FirstName;
        entry.begin("A name for the song playing", mc::brain::setFileName(kind().offered(s.face)));
      } else if (a == 1) {
        makeWay(thenLoads, s.face);
      }
      break;
    case Pending::FreshSong:
      if (a == 0 || a == 1) {
        std::string err;
        const bool ok = kinds::songFresh(a == 1, err);
        did(s.face, ok, "A new song", err);
      }
      break;
    case Pending::SaveOver:
    case Pending::NewOver:
      if (a == 0) saveAs(s.face, pendingName);
      break;
    case Pending::FirstOver:
      if (a == 0) savedFirst(pendingName, true, s.face);
      break;
    case Pending::TouchPreset:
      if (a == 0) {
        pending = Pending::TouchName;
        entry.begin("A name for preset " + std::to_string(touchSlot + 1) + " (12 letters)", touchNameFor(s.face));
      } else if (a == 1) {
        writeTouchPreset(State::TOUCH_BACK, "");
      }
      break;
    case Pending::EntryMenu:
      if (a == 0 && s.face.song.entries > 1) ask({FaceAction::Kind::SongEdit, FaceAction::SONG_OUT, static_cast<float>(held)});
      break;
    case Pending::SceneMenu:
      if (a == 0) {
        pending = Pending::SceneName;
        entry.begin("A name for this scene (letters, numbers, spaces)", heldName);
      } else if (a == 1 && s.face.song.scenes > 1) {
        ask({FaceAction::Kind::SongEdit, FaceAction::SONG_REMOVE, static_cast<float>(held)});
      }
      break;
    case Pending::KeepOrder: ask({FaceAction::Kind::SongEdit, FaceAction::SONG_KEEP, a == 0 ? 1.0f : 0.0f}); break;
    case Pending::HardwareTest:
      if (a == 0) {
        keepPlaying(true);
        prefs.putUChar("mode", MODE_TEST);
        delay(100);
        ESP.restart();
      }
      break;
    default: break;
  }
}

inline void typed(ui::TextEntry::Ask a, const Snapshot& s) {
  if (a == ui::TextEntry::Ask::None) return;
  const Pending p = pending;
  if (a == ui::TextEntry::Ask::Cancel) {
    entry.close();
    pending = Pending::None;
    libraryView->redraw();
    if (screen == Screen::Face) view->choose(view->page());
    return;
  }
  switch (p) {
    case Pending::NewName: named(entry.text(), false, s.face); break;
    case Pending::FirstName: named(entry.text(), true, s.face); break;
    case Pending::TouchName:
      if (entry.text().empty()) return;
      entry.close();
      pending = Pending::None;
      if (screen == Screen::Face) view->choose(view->page());
      writeTouchPreset(State::TOUCH_KEEP, entry.text());
      if (screen == Screen::Library) showLibrary(s.face, "Saved " + entry.text());
      break;
    case Pending::SceneName: nameScene(entry.text()); break;
    default: entry.close(); break;
  }
}

// ---- the header

inline void drawHeader(const Snapshot& s) {
  static uint32_t last = ~0u;
  const uint32_t key = (s.controller ? 1u : 0u) | (s.usbMounted ? 2u : 0u) | (static_cast<uint32_t>(s.controllerName[3]) << 8) |
                       (static_cast<uint32_t>(screen) << 4) | (headerGen << 16);
  if (key == last) return;
  last = key;
  header::draw(M5.Display, {s.controller ? s.controllerName : "", s.usbMounted, FIFTH_VERSION, current.name, changed && !current.name.empty(),
                            screen == Screen::Library, screen == Screen::Settings});
}

// ---- touch: the first finger plays the face as before; every other one plays only the keys and the
// pads, so chords can be held; on fifth's own screens and the header a finger is a tap

static int primaryId = -1;

inline void queue(int asked, const Snapshot& s) {
  for (int i = 0; i < asked; ++i) {
    const FaceAction& a = view->action(i);
    if (a.kind == FaceAction::Kind::Open) {
      // a screen of fifth's own (SCREEN_IDS)
      openLibrary(a.index == 0 ? kinds::PATTERNS : kinds::INSTRUMENTS, s.face);
      continue;
    }
    if (a.kind == FaceAction::Kind::TouchPreset) {
      askTouchPreset(static_cast<uint8_t>(a.index), s.face);
      continue;
    }
    if (a.kind == FaceAction::Kind::SongMenu) {
      askSongMenu(a.index, static_cast<uint16_t>(a.value), s.face.song);
      continue;
    }
    ask(a);
  }
}

inline void headerTap(int x, const Snapshot& s) {
  switch (header::tapped(x)) {
    case header::Tap::Settings:
      if (screen == Screen::Settings) return openScreen(Screen::Face);
      openScreen(Screen::Settings);
      return showSettings(s);
    case header::Tap::Library:
      if (screen == Screen::Library) return openScreen(Screen::Face);
      return openLibrary(kindAt, s.face);
    default: return;
  }
}

inline void handleTouch(const Snapshot& s) {
  const uint8_t n = M5.Touch.getCount();
  bool seen[6] = {};
  bool primarySeen = false;
  for (uint8_t i = 0; i < n; ++i) {
    const auto& t = M5.Touch.getDetail(i);
    const int id = t.id;
    if (id < 6) seen[id] = true;
    if (t.wasPressed() && t.y < HEAD_H + 4) {
      headerTap(t.x, s);
      continue;
    }
    if (screen != Screen::Face || dialog.open() || entry.open()) {
      if (!t.wasPressed()) continue;
      if (entry.open()) typed(entry.tap(t.x, t.y), s);
      else if (dialog.open()) {
        const int a = dialog.tap(t.x, t.y);
        if (a >= 0) answered(a, s);
      } else if (screen == Screen::Library) libraryTap(t.x, t.y, s.face);
      else if (screen == Screen::Settings) settingsTap(t.x, t.y, s);
      continue;
    }
    if (id == primaryId || (primaryId < 0 && t.wasPressed() && !view->playsKey(id) && !view->onPad(t.x, t.y))) {
      primaryId = id;
      primarySeen = true;
      queue(view->touch(t.x, t.y, t.wasPressed(), t.wasReleased(), s.face), s);
      if (t.wasReleased()) primaryId = -1;
    } else {
      queue(view->touchKey(id, t.x, t.y, t.wasPressed(), t.wasReleased(), s.face), s);
    }
  }
  // a finger gone without its release seen: let go of what it held
  if (primaryId >= 0 && !primarySeen) {
    queue(view->touch(0, 0, false, true, s.face), s);
    primaryId = -1;
  }
  for (int id = 0; id < 6; ++id)
    if (!seen[id] && view->playsKey(id)) queue(view->touchKey(id, 0, 0, false, true, s.face), s);
}

// The controller's encoder bank turned to another: the face's page for it (when it has one).
inline const char* pageForBank(int8_t bank) {
  using mc::brain::ux::Bank;
  switch (static_cast<Bank>(bank)) {
    case Bank::Sound: return "sound";
    case Bank::Tone: return "tone";
    case Bank::MixTracks: return "mixer";
    case Bank::MixL6: return "l6";
    case Bank::FxMaster: return "fx";
    case Bank::TrackConfig: return "routes";
    case Bank::Steps: return "steps";
    case Bank::Euclid: return "euclid";
    case Bank::Cells: return "cells";
    case Bank::Global: return "keys";
    case Bank::Scenes: return "song";
    default: return nullptr;
  }
}
inline void followController(const Snapshot& s) {
  static int8_t last = -1;
  if (s.bankIndex == last) return;
  const bool first = last < 0;
  last = s.bankIndex;
  if (first || !follow || !s.controller || screen != Screen::Face) return;
  const char* page = pageForBank(s.bankIndex);
  if (!page || view->page() == page) return;
  if (s.face.step != 0xFF) ask({FaceAction::Kind::SelectStep, 0xFF, 0});  // a step edited goes with its page
  view->choose(page);
}

// ---------------------------------------------------------------------------------------------------

// The face: layouts/face.json on the card if it reads and stands, else the built-in one. The manifest
// keeps the built-in one (it is fixed at build).
inline mc::ui::Face loadFace() {
  mc::ui::Face face;
  std::string text, err;
  if (sets::readFile(sets::LAYOUT, text)) {
    if (mc::ui::readFace(text, face, err) && mc::ui::faceProblems(face).empty()) {
      mc::logPrintf("fifth face: %s from the card", sets::LAYOUT);
      return face;
    }
    mc::logPrintf("fifth face: %s on the card not used: %s", sets::LAYOUT,
                  err.empty() ? mc::ui::faceProblems(face)[0].c_str() : err.c_str());
    face = mc::ui::Face{};
    err.clear();
  }
  if (!mc::ui::readFace(std::string(FACE_JSON), face, err)) mc::logPrintf("fifth face: %s", err.c_str());
  return face;
}

// What the brain has at boot, as a song of one scene: what plays where the card has none.
inline void playNew() {
  mc::brain::Set s;
  mc::brain::takeSet(st->brain, FIFTH.id, FIFTH_VERSION, "", "", s);
  st->songs.play(mc::brain::songOfSet(s));
}

// The song playing at the last stop, before the brain's task runs: first the one it came from, so what changed since is
// known. Prefs "set" names what a firmware from before songs had.
inline void startSong() {
  auto play = [](mc::brain::SongData&& d) {
    st->song = std::move(d);
    fitSong();  // (one that brings an instrument was given it when it was loaded)
    st->brought.clear();
    st->songs.play(std::move(st->song));
    takeSong();
    return mc::brain::filesOf(st->song).music;
  };
  mc::brain::SongData playing, from;
  bool was = false;
  std::string set, err;
  const bool have = songs::loadPlaying(playing, was, set);
  if (prefs.isKey("song")) current = {prefs.getString("song", "").c_str(), prefs.getBool("songset", false)};
  else current = {was ? set : std::string(prefs.getString("set", "").c_str()), true};
  if (current.name.empty()) current.set = false;
  bool plays = false;
  if (!current.name.empty()) {
    if (songs::load(current, from, err)) {
      baseline = lastKept = play(std::move(from)), plays = true;
      mc::logPrintf("fifth songs: %s loaded at boot", current.name.c_str());
    } else {
      mc::logPrintf("fifth songs: %s not loaded at boot: %s", current.name.c_str(), err.c_str());
      current = {};
    }
  }
  if (have && (!plays || mc::brain::filesOf(playing).music != baseline)) {
    lastKept = play(std::move(playing)), plays = true;
    mc::logPrintf("fifth songs: the song playing at the last stop played again");
  }
  if (!plays) playNew();
  changed = !current.name.empty() && lastKept != baseline;
}

// After main.cpp's common start (the screen, prefs, the USB-C device).
inline void setup() {
  M5.Speaker.end();  // (started again once a track plays on the Cells or the Chip route: loop())
  cellsPort = cells::begin();
  if (!cellsPort) mc::logPrintf("fifth: the cells instruments' loader did not start");
  chipPort = chipsound::begin();
  st = new State(prefs.getBool("porta_swap", false), cellsPort, chipPort);
  auto& b = st->brain;

  b.wire();
  if (!cells::chains::begin(b)) mc::logPrintf("fifth: no memory for the tracks' processors; every track plays its notes as they are");
  cells::slots::player.chained = [](uint16_t slot) { cells::chains::Run::renew(slot); };
  mc::brain::programsBringDefaults(b);
  b.protocol.setConfigPort(CONFIG_CABLE);
  cells::slots::player.router = cellsPort;
  cells::slots::player.trackOf = [](int ch) {
    for (uint8_t t = 0; t < 8; ++t)
      if (st->brain.sequencer.track(t).bus == mc::brain::routes::Cells && st->brain.sequencer.track(t).midiCh == ch) return static_cast<int>(t);
    return -1;
  };
  b.protocol.addExtension(&cells::slots::library);  // (SysEx 70 to 7D: instruments sent into slots)
  if (!cardfiles::begin()) mc::logPrintf("fifth: no memory for the card's task; what a host sends is kept by the brain's");
  cells::slots::library.setWorker(&cardfiles::worker);
  cardfiles::keeper.presets = [](const mc::brain::TouchPreset* all) {
    for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) st->brain.touch.give(i, all[i]);
  };
  b.protocol.addExtension(&cardfiles::files);  // (SysEx 52 to 5F: the card's files by path)
  usbMidi.onSysEx(
      [](void*, const uint8_t* d, size_t n, uint8_t port) {
        if (port == CONFIG_CABLE) st->brain.configSysEx(d, n, st->usbConfig, port);
      },
      nullptr);

  st->busA.begin();
  st->busB.begin();
  st->busC.begin();
  st->busD.begin();
  M5.Power.setExtOutput(true, m5::ext_port_mask_t::ext_USB);  // 5 V on the USB-A socket
  b.attachSong(&st->songs);
  b.surface.attachScenes(&st->deck);
  b.start();
  b.midiClockOut.addOutput(st->usbMusic);
  st->link.begin();

  // the clock (a believable date for songs), the card, and the song playing when fifth stopped (else
  // the last one saved or loaded), before the brain's task runs; the one it came from played first,
  // so what changed since is known
  rtc::ensure();
  follow = prefs.getBool("follow", true);
  if (sets::begin()) {
    if (!cells::slots::begin()) mc::logPrintf("fifth: the card's /cells could not be read; no instrument can be sent");
    std::string text, err;
    if (sets::readFile(sets::TOUCH, text)) {  // before the song, whose own settings go over the preset's
      mc::brain::TouchPreset presets[mc::brain::TOUCH_PRESET_COUNT];
      if (!mc::brain::readTouchPresets(text, presets, err)) mc::logPrintf("fifth touch: %s not used: %s", sets::TOUCH, err.c_str());
      for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) b.touch.give(i, presets[i]);
    }
    startSong();
  } else {
    playNew();
  }
  cardfiles::files.begin();
  publish();

  // core 0, above loop() and Wi-Fi's tasks; the clock ticks in esp_timer's task
  xTaskCreatePinnedToCore(brainTask, "brain", 8192, nullptr, 10, nullptr, 0);

  view = new FaceView(b.controlTable, loadFace());
  view->setBounds(mc::ui::Rect{0, HEAD_H + 8, W, H - HEAD_H - 8});
  const mc::ui::Rect below{0, HEAD_H + 8, W, H - HEAD_H - 8};
  libraryView = new library::View();
  libraryView->setBounds(below);
  std::vector<std::string> tabs;
  for (const auto& k : kinds::KINDS) tabs.push_back(k.tab);
  libraryView->tabs(std::move(tabs));
  settingsView = new SettingsView();
  settingsView->setBounds(below);
  dialog.setBounds(below);
  entry.setBounds(below);

  M5.Display.fillScreen(pal::BG);
  mc::logPrintf("fifth %s: brain up", FIFTH_VERSION);
}

// fifth's own sound, from the first message a track sends on the Cells or the Chip route (the brain's task then has the
// parts' instruments built as asked)
inline void cellsLoop() {
  if (!audio::isRunning()) {
    static bool failed = false;
    const bool asked = (cellsPort && cellsPort->isActive(0, 0)) || (chipPort && chipPort->isActive(0, 0));
    if (failed || !asked) return;
    if (!audio::start()) return failed = true, mc::logPrintf("fifth: the speaker did not start; the Cells and Chip routes stay silent");
  }
}

inline void loop() {
  M5.update();
  cellsLoop();
  audio::followJack();
  static Snapshot s;
  s = st->snaps[st->front.load()];  // a copy: the brain may write the other one meanwhile
  handleTouch(s);
  offerOrder(s.face.song);
  static uint32_t frameMs = 0;
  const uint32_t now = millis();
  if (now - frameMs >= 16) {
    frameMs = now;
    drawHeader(s);
    followController(s);
    if (screen == Screen::Library && !dialog.open() && !entry.open()) libraryFollows(s.face);
    auto& d = view->surface();
    if (entry.open()) {
      if (entry.draw(d)) view->show(entry.area());
    } else if (screen == Screen::Face) {
      if (!dialog.open()) view->draw(s.face);  // (it would draw over the question)
      if (dialog.open() && dialog.draw(d)) view->show(dialog.area());
    } else {
      bool drew = false;
      if (screen == Screen::Library) drew = libraryView->draw(d);
      else if (screen == Screen::Settings) drew = settingsView->draw(d);
      if (drew) {
        if (dialog.open()) dialog.redraw();
        view->show(below());
      }
      if (dialog.open() && dialog.draw(d)) view->show(dialog.area());
    }
  }
  // the song playing kept on the card as it changes
  if (!dialog.open() && !entry.open()) keepPlaying();
  delay(2);
}

}  // namespace brainmode
}  // namespace fifth
