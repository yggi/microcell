#pragma once
// fifth as the brain: mc::brain::Brain (companion's engine, microcell/brain/) on the Tab5's ports.
//   Bus A: Port A, the Unit MIDI (SAM2695, DIN out), the way round the hardware test found it.
//   Bus B: M5-Bus G6, a TRS out (the L6max on companion). Bus C: M5-Bus G52, a TRS out.
//   USB-A: the Launchkey, through TinyUSB's host (tiny_midi_link.h).
//   USB-C: cable 0 "fifth" gets the clock; cable 1 "fifth Config" is the configuration port.
// The brain runs in its own task on core 0, every millisecond; the screen runs in loop() on core 1
// and reads a snapshot the brain task writes, so drawing never holds up MIDI. The screen is the face
// in layouts/face.json (face_view.h); a touch becomes an action the brain task applies: a control set
// (the same path a set from the configuration port takes), a step toggled, a track chosen, a pad of a
// bank's page pressed or let go and a key of the keybed played, as the Launchkey's.
// Sets (sets.h): the header's Sets opens the Sets screen; saving takes the set in the brain's task and
// writes it to the card from loop(), loading reads it in loop() and gives it in the brain's task. The
// last set saved or loaded is loaded again at boot (prefs "set").
// Only main.cpp includes it.
#include <Arduino.h>
#include <M5Unified.h>
#include <atomic>
#include <cstdio>
#include <microcell/brain/brain.h>
#include <microcell/brain/set_io.h>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_device_midi.h>

#include "board_tab5.h"
#include "common.h"
#include "controls.h"
#include "face_view.h"
#include "rtc_clock.h"
#include "sets.h"
#include "sets_view.h"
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
  bool usbMounted = false;
  uint32_t configMessages = 0;
};

struct State {
  mc::Storage storage{"fifth.brain"};
  TinyMidiLink link{tinyHost};
  mc::UartMidiPort busA;
  mc::UartMidiPort busB{mc::UartMidiConfig{&uartB, board::BUS_B_TX, -1, 256, 31250, "BusB"}};
  mc::UartMidiPort busC{mc::UartMidiConfig{&uartC, board::BUS_C_TX, -1, 256, 31250, "BusC"}};
  mc::UsbDeviceCable usbMusic{usbMidi, 0};
  mc::UsbDeviceCable usbConfig{usbMidi, CONFIG_CABLE};
  mc::brain::Brain brain;

  explicit State(bool portASwapped)
      : busA(mc::UartMidiConfig{&uartA, portASwapped ? board::BUS_A_RX : board::BUS_A_TX,
                                portASwapped ? board::BUS_A_TX : board::BUS_A_RX, 512, 31250, "BusA"}),
        brain(storage, busA, busB, busC, link, FIFTH) {}

  Snapshot snaps[2];
  std::atomic<uint8_t> front{0};
  uint32_t configMessages = 0;

  // the screen's touches, for the brain task to apply
  static constexpr uint8_t ACTIONS = 32;
  FaceAction actions[ACTIONS];
  std::atomic<uint8_t> aHead{0}, aTail{0};

  // a set taken from or given to the brain, in its task (SET_TAKE, SET_GIVE), one at a time
  static constexpr uint8_t SET_TAKE = 1, SET_GIVE = 2;
  std::atomic<uint8_t> setAsk{0};
  std::atomic<bool> setDone{false};
  mc::brain::Set set;

  // the step the screen edits (0xFF none), the brain task's alone; let go when the track changes
  uint8_t step = 0xFF, stepTrack = 0;
};

static State* st = nullptr;

// From the screen (core 1): queue what a touch asks; dropped if the brain is 32 behind.
inline bool ask(const FaceAction& act) {
  const uint8_t h = st->aHead.load(), next = static_cast<uint8_t>((h + 1) % State::ACTIONS);
  if (next == st->aTail.load()) return false;
  st->actions[h] = act;
  st->aHead.store(next);
  return true;
}

static_assert(TOOL_COUNT == static_cast<uint16_t>(mc::brain::Surface::Tool::CellsCueReset) + 1, "face_names.h's tools are Surface::Tool's");

// In the brain task: what the screen asked.
inline void apply(const FaceAction& a) {
  auto& b = st->brain;
  switch (a.kind) {
    case FaceAction::Kind::Set: b.host.set(a.index, a.value); break;
    case FaceAction::Kind::ToggleStep:
      b.surface.touchStep(static_cast<uint8_t>(a.index & 0x1F));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::SelectTrack: b.surface.selectTrack(static_cast<uint8_t>(a.index)); break;
    case FaceAction::Kind::Pad:
      b.surface.touchPad(static_cast<mc::brain::ux::Bank>(a.index >> 8), static_cast<uint8_t>(a.index & 0xFF), a.value > 0);
      break;
    case FaceAction::Kind::Key: {
      // as the Launchkey's keys: channel 1, the keybed's
      const uint8_t note = static_cast<uint8_t>(a.index & 0x7F), vel = static_cast<uint8_t>(a.value);
      b.surface.onLk4KeybedMsg(vel ? mc::MidiMsg::noteOn(1, note, vel) : mc::MidiMsg::noteOff(1, note));
      break;
    }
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
    case FaceAction::Kind::SelectStep:
      st->step = a.index < 32 ? static_cast<uint8_t>(a.index) : 0xFF;
      st->stepTrack = b.surface.activeTrackIdx();
      break;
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
    default: break;
  }
}

// The step chosen for editing: its notes and its locks, as the controller's held-step popup says them.
inline void publishStep(FaceState& f) {
  auto& b = st->brain;
  if (st->stepTrack != f.track) st->step = 0xFF;
  f.step = st->step;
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
    std::snprintf(f.stepNote, sizeof(f.stepNote), "Step %u  rest", f.step + 1u);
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
  for (uint8_t t = 0; t < 8; ++t) {
    const auto& tr = b.sequencer.track(t);
    auto& v = f.tracks[t];
    std::snprintf(v.label, sizeof(v.label), "%s", tr.label);
    std::snprintf(v.patch, sizeof(v.patch), "%s", b.surface.trackPatchName(t));
    v.route = tr.bus;
    v.channel = tr.midiCh;
    v.program = tr.program;
    v.bank = tr.bank;
    v.muted = b.sequencer.isTrackEffectivelyMuted(t);
    v.solo = tr.solo;
    v.activity = b.surface.trackActivity(t, now);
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
            (b.voices.portActive(mc::brain::ports::B, now) ? 4u : 0u) | (b.voices.portActive(mc::brain::ports::C, now) ? 8u : 0u);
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
  f.controller = st->link.isConnected();
  s.controller = f.controller;
  st->link.name(s.controllerName, sizeof(s.controllerName));
  std::snprintf(s.bank, sizeof(s.bank), "%s", b.surface.bankTitle());
  s.usbMounted = tud_mounted();
  s.configMessages = st->configMessages;
  st->front.store(back);
}

// The brain's task: the controller, the configuration cable, the screen's writes, every millisecond.
inline void brainTask(void*) {
  auto& b = st->brain;
  uint32_t lastPublish = 0;
  for (;;) {
    const uint32_t now = millis();
    b.task(now);
    mc::MidiMsg m;
    while (usbMidi.poll(m)) {
      if (m.port == CONFIG_CABLE) {
        ++st->configMessages;
        b.config(m);
      }
    }
    if (const uint8_t ask = st->setAsk.load()) {
      if (ask == State::SET_TAKE)
        mc::brain::takeSet(b, FIFTH.id, FIFTH_VERSION, st->set.name, st->set.saved, st->set);
      else
        mc::brain::giveSet(b, st->set);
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
// The screen: a header (the ports, the way to the test) over the face (layouts/face.json).

static constexpr int HEAD_H = 56, TEST_W = 180, SETS_W = 120;
static FaceView* view = nullptr;
static SetsView* setsView = nullptr;
static bool setsOpen = false;
static std::string currentSet;  // the set playing, as the card names it; empty when unsaved
static uint32_t headerGen = 0;  // bumped when the header's own text changes

// From loop(): has the brain's task take or give st->set, and waits (a set is a few ms of work).
inline bool onBrain(uint8_t ask) {
  st->setDone.store(false);
  st->setAsk.store(ask);
  for (uint32_t t0 = millis(); millis() - t0 < 2000;) {
    if (st->setDone.load()) return true;
    delay(1);
  }
  return false;
}

inline void showSets(const std::string& note) {
  setsView->show(sets::list(), currentSet, sets::ready(), sets::ready() ? note : card::notMountedWhy());
}

inline void saveSet(bool asNew) {
  const std::string name = (asNew || currentSet.empty()) ? sets::newName() : currentSet;
  st->set.name = name;
  st->set.saved = rtc::iso();
  if (!onBrain(State::SET_TAKE)) return setsView->say("The brain did not answer; nothing saved");
  std::string err;
  if (!sets::save(name, mc::brain::writeSet(st->set), err)) return setsView->say("Not saved: " + err);
  currentSet = name;
  prefs.putString("set", name.c_str());
  ++headerGen;
  mc::logPrintf("fifth sets: saved %s", name.c_str());
  showSets("Saved " + name);
}

inline void loadSet(const std::string& name) {
  std::string err;
  if (!sets::load(name, st->set, err)) return setsView->say(name + " not loaded: " + err);
  if (!onBrain(State::SET_GIVE)) return setsView->say("The brain did not answer; " + name + " not loaded");
  currentSet = name;
  prefs.putString("set", name.c_str());
  ++headerGen;
  mc::logPrintf("fifth sets: loaded %s", name.c_str());
  setsOpen = false;
  view->choose(view->page());  // the face again, all of it
}

inline void drawHeader(const Snapshot& s) {
  static uint32_t last = ~0u;
  const uint32_t key = (s.controller ? 1u : 0u) | (s.usbMounted ? 2u : 0u) | (static_cast<uint32_t>(s.controllerName[3]) << 8) |
                       (s.configMessages ? 4u : 0u) | (setsOpen ? 8u : 0u) | (headerGen << 16);
  if (key == last) return;
  last = key;
  auto& d = M5.Display;
  d.fillRect(0, 0, W, HEAD_H, pal::SURFACE);
  d.setFont(&fonts::DejaVu24);
  d.setTextColor(pal::TEXT, pal::SURFACE);
  d.setTextDatum(middle_left);
  d.drawString("fifth", 24, HEAD_H / 2);
  d.setFont(&fonts::DejaVu18);
  char line[96];
  d.setTextColor(s.controller ? pal::GREEN : pal::AMBER, pal::SURFACE);
  std::snprintf(line, sizeof(line), "USB-A %s", s.controller ? s.controllerName : "no controller");
  d.drawString(line, 120, HEAD_H / 2);
  d.setTextColor(s.usbMounted ? pal::GREEN : pal::MUTED, pal::SURFACE);
  std::snprintf(line, sizeof(line), "USB-C %s", s.usbMounted ? "connected" : "-");
  d.drawString(line, 420, HEAD_H / 2);
  d.setTextColor(pal::MUTED, pal::SURFACE);
  d.drawString(FIFTH_VERSION, 640, HEAD_H / 2);
  d.setTextColor(pal::TEXT, pal::SURFACE);
  d.drawString(currentSet.empty() ? "unsaved set" : currentSet.c_str(), 800, HEAD_H / 2);
  const int setsX = W - TEST_W - 8 - SETS_W - 12;
  d.fillRoundRect(setsX, 8, SETS_W, HEAD_H - 16, 8, setsOpen ? pal::CYAN : pal::DIM);
  d.setTextDatum(middle_center);
  d.setTextColor(setsOpen ? pal::BG : pal::TEXT, setsOpen ? pal::CYAN : pal::DIM);
  d.drawString("Sets", setsX + SETS_W / 2, HEAD_H / 2);
  d.fillRoundRect(W - TEST_W - 8, 8, TEST_W, HEAD_H - 16, 8, pal::DIM);
  d.setTextDatum(middle_center);
  d.setTextColor(pal::TEXT, pal::DIM);
  d.drawString("Hardware test", W - TEST_W / 2 - 8, HEAD_H / 2);
}

inline void handleTouch(const Snapshot& s) {
  const uint8_t n = M5.Touch.getCount();
  if (n == 0) return;
  const auto& t = M5.Touch.getDetail(0);
  if (t.wasPressed() && t.y < HEAD_H && t.x > W - TEST_W - 16) {
    prefs.putUChar("mode", MODE_TEST);
    delay(100);
    ESP.restart();
  }
  const int setsX = W - TEST_W - 8 - SETS_W - 12;
  if (t.wasPressed() && t.y < HEAD_H && t.x >= setsX && t.x < setsX + SETS_W) {
    setsOpen = !setsOpen;
    if (setsOpen) showSets("");
    else view->choose(view->page());
    return;
  }
  if (setsOpen) {
    if (!t.wasPressed()) return;
    std::string name;
    switch (setsView->tap(t.x, t.y, name)) {
      case SetsView::Ask::Save: saveSet(false); break;
      case SetsView::Ask::SaveNew: saveSet(true); break;
      case SetsView::Ask::Load: loadSet(name); break;
      case SetsView::Ask::Back:
        setsOpen = false;
        view->choose(view->page());
        break;
      default: break;
    }
    return;
  }
  const int asked = view->touch(t.x, t.y, t.wasPressed(), t.wasReleased(), s.face);
  for (int i = 0; i < asked; ++i) ask(view->action(i));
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

// After main.cpp's common start (the screen, prefs, the USB-C device).
inline void setup() {
  M5.Speaker.end();
  st = new State(prefs.getBool("porta_swap", false));
  auto& b = st->brain;

  b.wire();
  b.protocol.setConfigPort(CONFIG_CABLE);
  usbMidi.onSysEx(
      [](void*, const uint8_t* d, size_t n, uint8_t port) {
        if (port == CONFIG_CABLE) st->brain.configSysEx(d, n, st->usbConfig, port);
      },
      nullptr);

  st->busA.begin();
  st->busB.begin();
  st->busC.begin();
  M5.Power.setExtOutput(true, m5::ext_port_mask_t::ext_USB);  // 5 V on the USB-A socket
  b.start();
  b.midiClockOut.addOutput(st->usbMusic);
  st->link.begin();

  // the clock (a believable date for sets), the card, and the last set, before the brain's task runs
  rtc::ensure();
  std::string note;
  if (sets::begin()) {
    const String last = prefs.getString("set", "");
    if (last.length()) {
      std::string err;
      if (sets::load(last.c_str(), st->set, err)) {
        mc::brain::giveSet(b, st->set);
        currentSet = last.c_str();
        mc::logPrintf("fifth sets: %s loaded at boot", currentSet.c_str());
      } else {
        mc::logPrintf("fifth sets: %s not loaded at boot: %s", last.c_str(), err.c_str());
      }
    }
  }
  publish();

  // core 0, above loop() and Wi-Fi's tasks; the clock ticks in esp_timer's task
  xTaskCreatePinnedToCore(brainTask, "brain", 8192, nullptr, 10, nullptr, 0);

  view = new FaceView(b.controlTable, loadFace());
  view->setBounds(mc::ui::Rect{0, HEAD_H + 8, W, H - HEAD_H - 8});
  setsView = new SetsView();
  setsView->setBounds(mc::ui::Rect{0, HEAD_H + 8, W, H - HEAD_H - 8});

  M5.Display.fillScreen(pal::BG);
  mc::logPrintf("fifth %s: brain up", FIFTH_VERSION);
}

inline void loop() {
  M5.update();
  static Snapshot s;
  s = st->snaps[st->front.load()];  // a copy: the brain may write the other one meanwhile
  handleTouch(s);
  static uint32_t frameMs = 0;
  const uint32_t now = millis();
  if (now - frameMs >= 16) {
    frameMs = now;
    drawHeader(s);
    if (setsOpen) {
      if (setsView->draw(view->surface())) view->show(setsView->area());
    }
    else view->draw(s.face);
  }
  delay(2);
}

}  // namespace brainmode
}  // namespace fifth
