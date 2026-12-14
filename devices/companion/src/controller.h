#pragma once
#include <Arduino.h>
#include <cstring>
#include <microcell/event_loop.h>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include "devices/launchkey_mk4_card.h"
#include <microcell/gear/gm.h>
#include "routes.h"
#include "sequencer.h"
#include <microcell/ui/widgets.h>
#include "ux/gestures.h"
#include "ux/surface_map.h"

// Launchkey Mini MK4 surface controller.
// The grammar (modes, banks, pad layouts, context layers, guards) is declared in ux/surface_map.h;
// this class routes every input through that table:  input -> current BankDef -> handler.
class SynthController : public Lk4Handler {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  SynthController(Outputs& o, Sequencer& s, LaunchkeyMk4Card& lkCard)
      : outputs(o), voices(o.voices), seq(s), synth(o.sam), l6(o.l6), transpose(s.transposer()), lk(lkCard) {}

  void attachCells(mc::EventLoopPlayer* playerPtr, mc::ParamRegistry* paramsPtr) {
    cellsPlayer = playerPtr;
    paramReg = paramsPtr;
  }

  bool cellsLoaded() const { return cellsPlayer && cellsPlayer->isLoaded(); }
  bool cellsMuted() const { return cellsPlayer && cellsPlayer->isMuted(); }
  const char* cellsPieceName() const { return cellsPlayer ? cellsPlayer->pieceName() : ""; }

  // ===========================================================================================
  // Lk4Handler: raw surface events
  // ===========================================================================================
  void onLk4Connected() override {
    resetGestures();
    lastPadMode = lk4::PAD_MODE_DAW;
    inCustomEncMode = false;
    syncLaunchkeyEncMode();
    showPopup("DAW Connected", seq.track(activeTrack).label);
    padsDirty = statDirty = popupDirty = lcdDirty = true;
  }

  void onLk4Disconnected() override {
    resetGestures();
    releaseAllLiveNotes();
    snprintf(lastLabel, sizeof(lastLabel), "Waiting USB...");
    snprintf(lastValue, sizeof(lastValue), "Plug Launchkey");
    lastHasBar = false;
    lcdDirty = true;
  }

  void onLk4Activity(uint32_t nowMs) override {
    lastSurfaceMs = nowMs;
    seenSurface = true;
  }
  void onLk4KeybedMsg(const mc::MidiMsg& ev) override { handleKeybedPort(ev, ev.type()); }

  void onLk4Shift(bool held) override {
    if (held != shiftHeld) {
      shiftHeld = held;
      padsDirty = true;
    }
  }

  // Shift + Pad 1..4 (hardware encoder modes) -> companion modes
  void onLk4EncModeReport(uint8_t hwMode) override {
    if (hwMode >= lk4::ENC_MODE_CUSTOM1) {
      inCustomEncMode = true;
      showPopup("Enc Mode", "Custom -> Bus C");
      return;
    }
    inCustomEncMode = false;
    // The Launchkey re-reports its current encoder mode (e.g. while encoders move). Only Shift + pad
    // or an actual change may (re-)enter a mode, otherwise the bank grid buries every value popup.
    if (!shiftHeld && hwMode == hwEncModeFor(mode == Mode::Global ? modeBeforeGlobal : mode)) return;
    switch (hwMode) {
      case lk4::ENC_MODE_PLUGIN:    enterMode(Mode::Tracks, false); break;
      case lk4::ENC_MODE_MIXER:     enterMode(Mode::Mixer, false); break;
      case lk4::ENC_MODE_SENDS:     enterMode(Mode::Fx, false); break;
      case lk4::ENC_MODE_TRANSPORT: enterMode(Mode::Sequence, false); break;
      default: break;
    }
  }

  // Shift + Pad 9 re-selects the DAW pad mode -> toggles Global. Returning to DAW pads from the
  // device's own Drum/Chord/Custom pad modes only repaints (it must not jump into Global).
  void onLk4PadModeReport(uint8_t padMode) override {
    lk.invalidateLeds();
    padsDirty = statDirty = true;
    if (padMode == lk4::PAD_MODE_DAW && lastPadMode == lk4::PAD_MODE_DAW && shiftHeld) {
      enterMode(mode == Mode::Global ? modeBeforeGlobal : Mode::Global, false);
    }
    lastPadMode = padMode;
  }

  void onLk4PadPress(uint8_t padIdx, uint8_t vel) override { handlePadPress(padIdx, vel); }
  void onLk4PadRelease(uint8_t padIdx) override { handlePadRelease(padIdx); }
  void onLk4Encoder(uint8_t encIdx, int val, bool isRel) override { dispatchEncoder(encIdx, val, isRel); }
  void onLk4DawButton(uint8_t cc, bool pressed) override { handleButton(cc, pressed); }

  // ===========================================================================================
  // App hooks (main.cpp)
  // ===========================================================================================
  // AtomS3R BtnA click: next bank of the current mode (wraps)
  void cyclePage() {
    uint8_t n = ux::bankCount(mode);
    selectBank(static_cast<uint8_t>((bankIdx[static_cast<uint8_t>(mode)] + 1) % n));
  }

  void triggerPanic() {
    releaseAllLiveNotes();
    if (cellsPlayer) cellsPlayer->flushActiveNotes();
    seq.panic();
    showPopup("MIDI Panic", "All Notes Off");
    padsDirty = true;
    mc::logPrintf("MIDI Panic triggered");
  }

  void notifyWifiState(bool enabled, const char* info) {
    showPopup(enabled ? "Wi-Fi ON" : "Wi-Fi OFF", info);
    statDirty = true;
  }

  void notifyCellsPushed(const char* name) {
    showPopup("Cells Loop", (name && name[0]) ? name : "Loaded");
    padsDirty = statDirty = lcdDirty = true;
  }

  void notifyExternalConfigChanged() { padsDirty = statDirty = lcdDirty = true; }

  bool consumeWifiToggleRequest() {
    bool req = wifiToggleReq;
    wifiToggleReq = false;
    return req;
  }

  void updateUi(uint32_t nowMs) {
    if (encMapOverlayUntilMs != 0 && static_cast<int32_t>(nowMs - encMapOverlayUntilMs) >= 0) {
      encMapOverlayUntilMs = 0;
      lcdDirty = true;
    }
    if (cellsPlayer && cellsPlayer->consumeDirty()) padsDirty = statDirty = lcdDirty = true;
    if (seq.consumePlayheadDirty()) {
      Pads p = def().pads;
      if (p == Pads::Steps || p == Pads::Euclid) padsDirty = true;
      lcdDirty = true;
    }
    pollLiveFeedback(nowMs);

    if (!lk.isDawActive()) return;
    if (!padsDirty && !statDirty && !popupDirty) return;
    if (nowMs - lastOledMs < 35) return;

    if (padsDirty) {
      sendSurfaceLeds(nowMs);
      padsDirty = false;
    }
    // A stationary rewrite would cut a fresh popup short: let the popup stand first.
    if (statDirty && (popupDirty || nowMs - lastPopupMs >= POPUP_HOLD_MS)) {
      sendStationaryOled();
      statDirty = false;
    }
    if (popupDirty) {
      sendPopupOled();
      popupDirty = false;
      lastPopupMs = nowMs;
    }
    lastOledMs = nowMs;
  }

  // ===========================================================================================
  // Read-only state for AtomDisplay
  // ===========================================================================================
  bool isDawActive() const { return lk.isDawActive(); }
  // The Launchkey sent something within the window (the screen's USB dot).
  bool surfaceActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return seenSurface && (nowMs - lastSurfaceMs < winMs);
  }
  Mode currentMode() const { return mode; }
  Bank currentBank() const { return ux::bankAt(mode, bankIdx[static_cast<uint8_t>(mode)]); }
  const ux::BankDef& def() const { return ux::bankDef(currentBank()); }
  uint8_t activeBankIndex() const { return bankIdx[static_cast<uint8_t>(mode)]; }
  const char* bankTag() const { return def().tag; }
  const char* bankTitle() const { return def().title; }
  const char* modeShortName() const {
    static const char* const S[ux::MODE_COUNT] = {"TRK", "MIX", "FX", "SEQ", "GLB"};
    return S[static_cast<uint8_t>(mode)];
  }
  uint8_t activeTrackIdx() const { return activeTrack; }
  uint8_t activeStepBank() const { return stepPage; }
  uint8_t activeL6StripIdx() const { return lastL6Idx; }
  bool showsL6() const { return currentBank() == Bank::MixL6; }
  bool showsEuclid() const { return currentBank() == Bank::Euclid; }
  bool isDrumSeqTrack() const { return isDrumTrack(activeTrack); }
  uint8_t selectedDrumPadIdx() const { return selectedDrumPad; }
  uint8_t selectedDrumNote() const { return mc::gm::DRUM_PAD_NOTES[selectedDrumPad]; }
  const char* selectedDrumName() const { return mc::gm::DRUM_PAD_NAMES[selectedDrumPad]; }
  // Note lane the step grid highlights: the selected drum voice on drum tracks.
  bool showsNoteLane() const { return isDrumSeqTrack(); }
  uint8_t laneNote() const { return selectedDrumNote(); }
  // Euclid bank: lane steps view (encoders = lane) or all-lanes view (encoders = global), toggled by '>'
  bool euclidLanesView() const { return euLanesView; }
  uint8_t euclidLaneCount() const { return Sequencer::euclidLaneCount(seq.track(activeTrack)); }
  uint8_t euclidLaneIdx() const { return static_cast<uint8_t>(euLane[activeTrack] % euclidLaneCount()); }
  void euclidLaneName(uint8_t lane, char* buf, size_t len) const {
    if (isDrumSeqTrack()) { snprintf(buf, len, "%s", mc::gm::DRUM_PAD_NAMES[lane & 0x0F]); return; }
    const mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, lane);
    if (l.noteCount == 0) { snprintf(buf, len, "Lane %d", lane + 1); return; }
    char nb[6];
    mc::music::formatNote(l.notes[0], nb, sizeof(nb));
    if (l.noteCount > 1) snprintf(buf, len, "L%d %s+%d", lane + 1, nb, l.noteCount - 1);
    else snprintf(buf, len, "L%d %s", lane + 1, nb);
  }
  int8_t copySourceStep() const { return funcHeld ? funcCopySourceStep : -1; }
  bool isTransposeHeld() const { return transpose.armed; }
  const char* lastParamLabel() const { return lastLabel; }
  const char* lastParamValue() const { return lastValue; }
  bool lastParamHasBar() const { return lastHasBar; }
  bool lastParamBarBipolar() const { return lastBarBipolar; }
  int lastParamBarVal() const { return lastBarVal; }
  int lastParamBarMin() const { return lastBarMin; }
  int lastParamBarMax() const { return lastBarMax; }
  bool isEncMapOverlayActive(uint32_t nowMs) const {
    return encMapOverlayUntilMs != 0 && static_cast<int32_t>(encMapOverlayUntilMs - nowMs) > 0;
  }
  mc::EventLoopPlayer::StatusSnapshot cellsStatus() const {
    return cellsPlayer ? cellsPlayer->snapshot() : mc::EventLoopPlayer::StatusSnapshot{};
  }
  uint8_t cellsBarPage() const { return barPage; }

  void fillActiveEncLabels(const char* out[8]) const {
    const ux::BankDef& d = def();
    for (int i = 0; i < 8; ++i) out[i] = d.knobs[i];
    const Track& tr = seq.track(activeTrack);
    bool ext = (tr.bus == routes::Ext);
    if (d.bank == Bank::Sound) {
      out[1] = ext ? "Bank" : (tr.midiCh == 10 ? "Kit" : "Fam");
      if (ext) { out[4] = "Mac1"; out[5] = "Mac2"; }
    } else if (d.bank == Bank::Euclid) {
      if (euLanesView) for (int i = 0; i < 8; ++i) out[i] = ux::EUCLID_GLOBAL_KNOBS[i];
      else if (isDrumSeqTrack()) out[7] = "Vel"; // melodic lanes take velocity from the keys
    }
  }

  void fillActiveEncValues(char out[8][6]) const {
    const Track& tr = seq.track(activeTrack);
    bool ext = (tr.bus == routes::Ext);
    for (int i = 0; i < 8; ++i) snprintf(out[i], 6, "-");
    auto panShort = [](char* dst, uint8_t p) {
      int c = static_cast<int>(p) - 64;
      if (c == 0) snprintf(dst, 6, "C");
      else if (c < 0) snprintf(dst, 6, "L%d", -c);
      else snprintf(dst, 6, "R%d", c);
    };
    switch (currentBank()) {
      case Bank::Sound:
        snprintf(out[0], 6, "%d", tr.program);
        if (ext) snprintf(out[1], 6, "%d", tr.bank);
        else if (tr.midiCh == 10) snprintf(out[1], 6, "K%d", mc::gm::drumKitIndex(tr.program));
        else snprintf(out[1], 6, "%.4s", mc::gm::FAMILY_NAMES[tr.program / 8]);
        snprintf(out[2], 6, "%d", tr.volume);
        panShort(out[3], tr.pan);
        snprintf(out[4], 6, "%d", ext ? tr.macro1 : tr.reverb);
        snprintf(out[5], 6, "%d", ext ? tr.macro2 : tr.chorus);
        snprintf(out[6], 6, "%d", tr.cutoff);
        snprintf(out[7], 6, "%d", tr.resonance);
        break;
      case Bank::Tone: {
        const uint8_t v[8] = {tr.attack, tr.decay, tr.release, tr.glideTime,
                              tr.vibRate, tr.vibDepth, tr.vibDelay, tr.expr};
        for (int i = 0; i < 8; ++i) snprintf(out[i], 6, "%d", v[i]);
        if (tr.glideTime == 0) snprintf(out[3], 6, "OFF");
        break;
      }
      case Bank::MixTracks:
      case Bank::MixL6:
        for (int i = 0; i < 8; ++i) {
          bool isL6 = showsL6();
          bool m = isL6 ? l6.effectiveMuted(i) : seq.isTrackEffectivelyMuted(i);
          if (m) snprintf(out[i], 6, "MUTE");
          else snprintf(out[i], 6, "%d", isL6 ? l6.strip(i).level : seq.track(i).volume);
        }
        break;
      case Bank::FxMaster: {
        const auto& gl = synth.globals();
        snprintf(out[0], 6, "%.4s", mc::gm::REVERB_TYPES[gl.reverbType]);
        snprintf(out[1], 6, "%d", gl.reverbLevel);
        snprintf(out[2], 6, "%d", gl.reverbTime);
        snprintf(out[3], 6, "%.4s", mc::gm::CHORUS_TYPES[gl.chorusType]);
        snprintf(out[4], 6, "%d", gl.chorusLevel);
        snprintf(out[5], 6, "%d", gl.chorusDepth);
        snprintf(out[6], 6, "%d", gl.masterVol);
        snprintf(out[7], 6, "%+d", static_cast<int>(outputs.circuit.masterFilter()) - 64);
        break;
      }
      case Bank::TrackConfig: {
        const Track& ct = seq.track(configTarget());
        snprintf(out[0], 6, "%.4s", routeShortName(ct.bus));
        snprintf(out[1], 6, "C%d", ct.midiCh);
        snprintf(out[2], 6, "%d", ct.program);
        snprintf(out[3], 6, "%d", ct.bank);
        snprintf(out[4], 6, "%s", ct.transposeFollow ? "ON" : "OFF");
        snprintf(out[5], 6, "%s", ct.scaleLock ? "ON" : "OFF");
        mc::music::formatNote(ct.defaultNote, out[6], 6);
        break;
      }
      case Bank::Steps:
        snprintf(out[0], 6, "%u", seq.bpm());
        snprintf(out[1], 6, "%d%%", seq.globalSwing());
        snprintf(out[2], 6, "%d", tr.length);
        snprintf(out[3], 6, "%.4s", Sequencer::DIV_NAMES[tr.clockDivIdx % 6]);
        snprintf(out[4], 6, "%d%%", tr.swing);
        snprintf(out[5], 6, "<->");
        snprintf(out[6], 6, "%d%%", tr.defaultGate);
        snprintf(out[7], 6, "%+d", static_cast<int>(tr.probBias));
        break;
      case Bank::Euclid: {
        uint8_t li = euclidLaneIdx();
        snprintf(out[0], 6, "%d", li + 1);
        const mc::seq::EuclidGlobals& g = seq.euclidGlobals();
        if (euLanesView) {
          snprintf(out[1], 6, "%d%%", g.prob);
          snprintf(out[2], 6, "+%d", g.accent);
          snprintf(out[3], 6, "%d", g.defSteps);
          snprintf(out[4], 6, "%d", g.defVel);
          snprintf(out[5], 6, "%d%%", g.defGate);
          snprintf(out[6], 6, "%d%%", g.defProb);
          snprintf(out[7], 6, "%s", mc::seq::RATE_NAMES[g.defRate]);
          break;
        }
        mc::seq::EuclidLane l = seq.euclidLane(activeTrack, li);
        l.touch(g); // an untouched lane shows the defaults it will start from
        snprintf(out[1], 6, "%d", l.steps);
        snprintf(out[2], 6, "%d", l.pulses);
        snprintf(out[3], 6, "%d", l.rotation % l.len());
        formatEuclidGate(l, out[4], 6);
        snprintf(out[5], 6, "%d%%", l.prob);
        snprintf(out[6], 6, "%d", l.mutate);
        if (isDrumSeqTrack()) snprintf(out[7], 6, "%d", l.vel);
        else snprintf(out[7], 6, "%.5s", mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]);
        break;
      }
      case Bank::Cells: {
        auto s = cellsStatus();
        if (s.loaded) snprintf(out[0], 6, "%lu/%lu", static_cast<unsigned long>(s.currentBar + 1),
                               static_cast<unsigned long>(s.totalBars));
        if (cellsLoopBars) snprintf(out[1], 6, "%u", cellsLoopBars);
        else snprintf(out[1], 6, "OFF");
        break;
      }
      case Bank::Global:
        snprintf(out[0], 6, "%.5s", mc::music::SCALE_NAMES[static_cast<uint8_t>(transpose.scale)]);
        mc::music::formatNote(transpose.rootNote, out[1], 6);
        snprintf(out[2], 6, "%.5s", mc::music::QUANT_NAMES[static_cast<uint8_t>(transpose.quantize)]);
        break;
    }
  }

  const char* trackPatchName(uint8_t tIdx) const {
    const Track& t = seq.track(tIdx);
    if (isSamBus(t.bus)) return (t.midiCh == 10) ? mc::gm::drumKitName(t.program) : mc::gm::PATCH_NAMES[t.program];
    return t.label;
  }

  bool consumeLcdDirty() {
    bool d = lcdDirty;
    lcdDirty = false;
    return d;
  }

private:
  Outputs& outputs;
  mc::voice::Voices& voices;
  Sequencer& seq;
  mc::gear::Sam2695& synth;
  mc::gear::LiveTrakL6max& l6;
  volatile uint32_t lastSurfaceMs = 0;
  volatile bool seenSurface = false;
  mc::TransposeEngine& transpose;
  LaunchkeyMk4Card& lk;
  mc::EventLoopPlayer* cellsPlayer = nullptr;
  mc::ParamRegistry*   paramReg    = nullptr;

  // --- Navigation state ---
  Mode    mode             = Mode::Tracks;
  Mode    modeBeforeGlobal = Mode::Tracks;
  uint8_t bankIdx[ux::MODE_COUNT] = {};  // remembered bank per mode
  uint8_t activeTrack      = 0;          // 0..7
  uint8_t stepPage         = 0;          // Pad ▲/▼ in Steps/Euclid: 0 = 1-16, 1 = 17-32
  uint8_t barPage          = 0;          // Pad ▲/▼ in Cells: bars 1-8, 9-16, ...
  uint8_t lanePage         = 0;          // Pad ▲/▼ in a drum lane picker: 0 = core kit, 1 = aux perc
  uint8_t lastL6Idx        = 0;
  uint8_t selectedDrumPad  = 8;          // 0..15 (8 = Kick 1)
  bool    euLanesView      = false;      // Euclid: false = lane steps, true = all lanes ('>' toggles)
  uint8_t euLane[8]        = {8, 8, 8, 8, 8, 8, 8, 8}; // Euclid lane per track (8 = Kick on drums, lane 1 melodic)
  uint32_t euEntryKeys[4]  = {};         // keys held while entering melodic lane notes (chord = one entry)
  uint32_t mutateRng        = 1;
  uint8_t lastPadMode      = lk4::PAD_MODE_DAW;

  // --- Modifiers & gestures ---
  bool   shiftHeld          = false;
  bool   funcHeld           = false;
  bool   funcComboUsed      = false;
  int8_t funcCopySourceStep = -1;
  int8_t funcCopySourceTrack = -1;
  bool   contextHeld        = false;
  bool   inCustomEncMode    = false;
  bool   wifiToggleReq      = false;
  int8_t heldPad            = -1;   // target pad held for encoder edits (steps, strips, config)
  bool   heldPadUsedAsMod   = false;
  bool   stepRecCleared     = false;
  ux::TapHold latch;                // tap = latch / hold = momentary pads
  StepClipboard stepClip;

  // --- Performance FX (FX bank pads) ---
  uint8_t fxOn      = 0;     // bit per ux::pad::Fx
  uint8_t fxTargets = 0xFF;  // tracks receiving the performance FX
  uint8_t appliedRoll = 0, appliedRollMask = 0;
  uint8_t cellsLoopBars = 0; // Cells encoder 2 loop window (0 = off)

  // Pad-tag for TapHold actions
  enum Tag : uint8_t { TAG_MUTE = 1, TAG_SOLO, TAG_FX, TAG_CELLS_MUTE };

  // Stuck-note & sustain tracking for live keybed playing
  struct LiveVoice {
    uint8_t bus  = routes::Sam;
    uint8_t  ch   = 0; // 0 = inactive
    uint8_t  note = 0;
  };
  LiveVoice heldKeys[128];
  LiveVoice sustainVoice;
  LiveVoice padSustainVoice;

  // --- Feedback state ---
  bool     padsDirty  = false;
  bool     statDirty  = false;
  bool     popupDirty = false;
  bool     lcdDirty   = true;
  uint32_t lastOledMs = 0;
  uint32_t lastPopupMs = 0;
  static constexpr uint32_t POPUP_HOLD_MS = 1500;
  uint32_t encMapOverlayUntilMs = 0;
  uint32_t activitySig = 0;
  uint32_t cellsBarSig = 0xFFFFFFFF;

  enum class PopupKind : uint8_t { Line3 = 0, Grid2x4 = 1 };
  PopupKind popupKind = PopupKind::Line3;

  char        lastLabel[24]  = "Waiting USB...";
  char        lastValue[24]  = "Plug Launchkey";
  char        popupSub[24]   = "";
  const char* popupGrid[8]   = {};
  bool        lastHasBar     = false;
  bool        lastBarBipolar = false;
  int         lastBarVal     = 0;
  int         lastBarMin     = 0;
  int         lastBarMax     = 127;

  // ===========================================================================================
  // Small helpers
  // ===========================================================================================
  static uint8_t clamp7(int v) { return static_cast<uint8_t>(constrain(v, 0, 127)); }
  static bool isSamBus(uint8_t b) { return b == routes::Sam || b == routes::SamAndExt; }
  bool isDrumTrack(uint8_t t) const { return seq.track(t).midiCh == 10; }
  uint8_t stepIndex(uint8_t pad) const { return static_cast<uint8_t>(stepPage * 16 + pad); }
  uint8_t lanePadToDrum(uint8_t col) const { return static_cast<uint8_t>((lanePage == 0 ? 8 : 0) + col); }
  uint8_t configTarget() const { return (heldPad >= 0 && heldPad < 8) ? static_cast<uint8_t>(heldPad) : activeTrack; }

  // Relative (+delta) or absolute (0..127) encoder value applied to a 7-bit parameter
  static uint8_t turn7(uint8_t cur, int val, bool isRel) {
    return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
  }
  // One detent = one item for enumerations
  static int turnIdx(int cur, int val, bool isRel, int lo, int hi) {
    return isRel ? constrain(cur + (val > 0 ? 1 : -1), lo, hi)
                 : constrain(lo + (val * (hi - lo + 1)) / 128, lo, hi);
  }

  int8_t firstDrumTrack() const {
    for (uint8_t i = 0; i < 8; ++i) {
      if (isDrumTrack(i) && isSamBus(seq.track(i).bus)) return static_cast<int8_t>(i);
    }
    return -1;
  }

  ux::Rgb trackColor(uint8_t t) const {
    const Track& tr = seq.track(t);
    return ux::instrumentColor(tr.midiCh == 10, tr.bus == routes::Ext, tr.program);
  }

  uint8_t trackActivity(uint8_t t, uint32_t nowMs) const {
    const Track& tr = seq.track(t);
    return voices.noteActivity(tr.bus, tr.midiCh, nowMs,
                               [](uint8_t vel, uint32_t age) { return ux::activityLevel(vel, age); });
  }

  static int8_t drumPadIndexForNote(uint8_t note) {
    for (uint8_t i = 0; i < 16; ++i) {
      if (mc::gm::DRUM_PAD_NOTES[i] == note) return static_cast<int8_t>(i);
    }
    return -1;
  }

  static void formatPan(char* buf, size_t len, uint8_t pan) {
    int c = static_cast<int>(pan) - 64;
    if (c == 0) snprintf(buf, len, "Center");
    else if (c < 0) snprintf(buf, len, "L %d", -c);
    else snprintf(buf, len, "R %d", c);
  }

  void showPopup(const char* label, const char* val) {
    popupKind = PopupKind::Line3;
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", val);
    snprintf(popupSub, sizeof(popupSub), "%s", val);
    lastHasBar = false;
    lastBarBipolar = false;
    encMapOverlayUntilMs = 0;
    popupDirty = true;
    lcdDirty = true;
  }

  void showParamBar(const char* label, const char* valTxt, int val, int minV, int maxV, bool bipolar = false) {
    popupKind = PopupKind::Line3;
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", valTxt);
    char bar[12];
    mc::ui::formatAsciiBar(bar, sizeof(bar), val, minV, maxV, 8, bipolar);
    snprintf(popupSub, sizeof(popupSub), "%s %s", valTxt, bar);
    lastHasBar = true;
    lastBarBipolar = bipolar;
    lastBarVal = val;
    lastBarMin = minV;
    lastBarMax = maxV;
    encMapOverlayUntilMs = 0;
    popupDirty = true;
    lcdDirty = true;
  }

  // Byte-sized shorthand for the many 0..127 parameter popups
  void showParam7(const char* label, uint8_t v) {
    char b[8];
    snprintf(b, sizeof(b), "%d", v);
    showParamBar(label, b, v, 0, 127);
  }

  void showGridPopup(const char* title, const char* const cells[8], bool atomEncOverlay = false) {
    popupKind = PopupKind::Grid2x4;
    snprintf(lastLabel, sizeof(lastLabel), "%s", title);
    snprintf(lastValue, sizeof(lastValue), "%s", def().tag);
    for (int i = 0; i < 8; ++i) popupGrid[i] = cells[i];
    lastHasBar = false;
    if (atomEncOverlay) encMapOverlayUntilMs = millis() + 1800;
    popupDirty = true;
    lcdDirty = true;
  }

  void showEncBankGrid() {
    const char* cells[8];
    fillActiveEncLabels(cells);
    const char* title = def().title;
    if (currentBank() == Bank::Euclid) title = euLanesView ? "Euclid: All Lanes" : "Euclid: Lane";
    showGridPopup(title, cells, true);
  }

  void selectTrack(uint8_t idx) {
    activeTrack = idx & 0x07;
    char title[24];
    const Track& tr = seq.track(activeTrack);
    snprintf(title, sizeof(title), "T%d:%s [%s]", activeTrack + 1, tr.label, routeShortName(tr.bus));
    showPopup(title, trackPatchName(activeTrack));
    padsDirty = statDirty = true;
  }

  void releaseAllLiveNotes() {
    for (int i = 0; i < 128; ++i) {
      if (heldKeys[i].ch != 0) {
        voices.noteOff(heldKeys[i].bus, heldKeys[i].ch, heldKeys[i].note, 0);
        heldKeys[i].ch = 0;
      }
    }
    if (sustainVoice.ch != 0) {
      voices.cc(sustainVoice.bus, sustainVoice.ch, 64, 0);
      sustainVoice.ch = 0;
    }
    setPadSustain(false);
  }

  // ===========================================================================================
  // Navigation: mode -> bank -> (pad page, context)
  // ===========================================================================================
  // Momentary pads/layers belong to the layout they were pressed in: settle them on any switch.
  void resetGestures() {
    shiftHeld = funcHeld = funcComboUsed = contextHeld = false;
    funcCopySourceStep = -1;
    heldPad = -1;
    heldPadUsedAsMod = false;
    latch.reset();
    transpose.armed = false;
    setPadSustain(false);
    encMapOverlayUntilMs = 0;
  }

  void settleLayout() {
    heldPad = -1;
    heldPadUsedAsMod = false;
    latch.reset(); // held pads keep their state as if they were tapped
    transpose.armed = false;
    setPadSustain(false);
    contextHeld = false;
  }

  // syncHardware = false when the Launchkey itself reported the switch: writing the mode back
  // would be echoed as another report, and two echoes in flight ping-pong between modes forever.
  void enterMode(Mode m, bool syncHardware = true) {
    if (m == Mode::Global && mode != Mode::Global) modeBeforeGlobal = mode;
    mode = m;
    settleLayout();
    if (syncHardware) syncLaunchkeyEncMode();
    showEncBankGrid();
    padsDirty = statDirty = true;
  }

  void selectBank(uint8_t idx) {
    uint8_t n = ux::bankCount(mode);
    bankIdx[static_cast<uint8_t>(mode)] = static_cast<uint8_t>(idx < n ? idx : n - 1);
    settleLayout();
    showEncBankGrid();
    padsDirty = statDirty = true;
  }

  static uint8_t hwEncModeFor(Mode m) {
    switch (m) {
      case Mode::Tracks:   return lk4::ENC_MODE_PLUGIN;
      case Mode::Mixer:    return lk4::ENC_MODE_MIXER;
      case Mode::Fx:       return lk4::ENC_MODE_SENDS;
      case Mode::Sequence: return lk4::ENC_MODE_TRANSPORT;
      default:             return 0; // Global has no hardware encoder mode
    }
  }

  void syncLaunchkeyEncMode() {
    uint8_t hw = hwEncModeFor(mode);
    if (!hw) return; // Global: encoders route by our bank anyway
    lk.setEncoderMode(hw);
    inCustomEncMode = false;
  }

  // ===========================================================================================
  // Buttons
  // ===========================================================================================
  void handleButton(uint8_t cc, bool pressed) {
    switch (cc) {
      case lk4::BTN_SCENE_GT: onContextButton(pressed); return;
      case lk4::BTN_FUNC:     onFuncButton(pressed); return;
      default: break;
    }
    if (!pressed) return;
    switch (cc) {
      case lk4::BTN_ENC_UP:
      case lk4::BTN_ENC_DOWN:  onEncNav(cc == lk4::BTN_ENC_UP ? -1 : 1); break;
      case lk4::BTN_PAD_UP:
      case lk4::BTN_PAD_DOWN:  onPadNav(cc == lk4::BTN_PAD_UP ? -1 : 1); break;
      case lk4::BTN_PLAY:
        seq.togglePlay();
        showPopup("Transport", seq.isPlaying() ? "PLAY" : "STOP");
        padsDirty = statDirty = true;
        break;
      case lk4::BTN_RECORD:
        seq.toggleRecord();
        showPopup("Record", seq.isRecording() ? "ARMED" : "OFF");
        padsDirty = statDirty = true;
        break;
    }
  }

  // '>' : hold = context layer of the current bank; release = back. No tap action, no cycling.
  void onContextButton(bool pressed) {
    if (ux::isViewToggle(def().context)) { // tap '>' = switch the bank's second view
      contextHeld = false;
      if (!pressed) return;
      euLanesView = !euLanesView;
      heldPad = -1;
      showEncBankGrid();
      padsDirty = statDirty = lcdDirty = true;
      return;
    }
    if (def().context == ux::Context::None) {
      if (pressed) showPopup(def().title, "No context layer");
      contextHeld = false;
      return;
    }
    contextHeld = pressed;
    heldPad = -1;
    if (pressed) showContextGrid();
    padsDirty = statDirty = true;
  }

  // Func: Shift+Func = panic · hold step + Func = clear locks/step · hold = ALT modifier · tap = mute
  void onFuncButton(bool pressed) {
    if (pressed) {
      if (shiftHeld) {
        triggerPanic();
        funcHeld = false;
        funcComboUsed = true;
        return;
      }
      if (def().pads == Pads::Steps && heldPad >= 0 && !contextHeld) {
        clearHeldStep();
        return;
      }
      if (def().pads == Pads::Euclid && euLanesView && heldPad >= 0) {
        clearHeldEuclidLane();
        return;
      }
      funcHeld = true;
      funcComboUsed = false;
      funcCopySourceStep = -1;
      funcCopySourceTrack = -1;
      if (def().pads == Pads::Steps && !contextHeld) showPopup("COPY: Tap Src", "PadDn=Dup 16->32");
      else if (def().pads == Pads::TrackPlay) showPopup("COPY: Tap Src", "then tap dst track");
      else if (def().pads == Pads::Euclid && !euLanesView) showPopup("Func + Stp knob", "= Lane Rate");
      padsDirty = true;
    } else {
      if (funcHeld && !funcComboUsed) toggleActiveTrackMute();
      funcHeld = false;
      funcComboUsed = false;
      funcCopySourceStep = -1;
      funcCopySourceTrack = -1;
      padsDirty = true;
    }
  }

  void toggleActiveTrackMute() {
    Track& tr = seq.track(activeTrack);
    tr.muted = !tr.muted;
    seq.syncTrackMutes();
    showPopup(tr.muted ? "Track Muted" : "Track Active", tr.label);
    padsDirty = statDirty = true;
  }

  // Enc ▲/▼: bank within mode · Shift = prev/next mode (incl. Global)
  void onEncNav(int dir) {
    if (shiftHeld) {
      int m = constrain(static_cast<int>(mode) + dir, 0, ux::MODE_COUNT - 1);
      enterMode(static_cast<Mode>(m));
      return;
    }
    int b = static_cast<int>(activeBankIndex()) + dir;
    if (b < 0 || b >= ux::bankCount(mode)) {
      showEncBankGrid(); // edge: peek the current bank
      return;
    }
    selectBank(static_cast<uint8_t>(b));
  }

  // Pad ▲/▼: pages the pads of the current bank · Shift = prev/next track
  void onPadNav(int dir) {
    if (shiftHeld) {
      selectTrack(static_cast<uint8_t>(constrain(static_cast<int>(activeTrack) + dir, 0, 7)));
      return;
    }
    if (contextHeld && contextShowsLanes()) {
      lanePage = (dir < 0) ? 1 : 0;
      showPopup("Drum Lanes", lanePage ? "Aux Percussion" : "Core Kit");
      padsDirty = true;
      return;
    }
    if (funcHeld && def().pads == Pads::Steps) {
      funcComboUsed = true;
      if (funcCopySourceStep >= 0 && stepClip.valid) {
        stepPage = (dir < 0) ? 0 : 1;
        showPopup("Copy Bank", stepPage == 0 ? "Paste in 1-16" : "Paste in 17-32");
      } else if (dir > 0) {
        seq.duplicatePage1To2(activeTrack);
        stepPage = 1;
        showPopup("Page Duplicate", "1-16 -> 17-32");
      }
      padsDirty = statDirty = true;
      return;
    }
    if (def().pads == Pads::Euclid && euLanesView) return; // all lanes fit on the pads
    switch (def().padPage) {
      case ux::PadPage::Preset:   stepPreset(activeTrack, dir); break;
      case ux::PadPage::StepPage:
        stepPage = (dir < 0) ? 0 : 1;
        showPopup("Steps", stepPage == 0 ? "1-16" : "17-32");
        break;
      case ux::PadPage::BarPage: {
        int maxPage = max<int>(0, (static_cast<int>(cellsStatus().totalBars) - 1) / 8);
        barPage = static_cast<uint8_t>(constrain(static_cast<int>(barPage) + dir, 0, maxPage));
        char b[16];
        snprintf(b, sizeof(b), "Bars %d-%d", barPage * 8 + 1, barPage * 8 + 8);
        showPopup("Cells", b);
        break;
      }
      case ux::PadPage::None: break;
    }
    padsDirty = statDirty = true;
  }

  // Program ±1 (drum tracks: valid SAM2695 kits)
  void stepPreset(uint8_t t, int dir) {
    Track& tr = seq.track(t);
    if (isSamBus(tr.bus) && tr.midiCh == 10) {
      int k = constrain(static_cast<int>(mc::gm::drumKitIndex(tr.program)) + dir, 0, static_cast<int>(mc::gm::DRUM_KIT_COUNT) - 1);
      tr.program = mc::gm::DRUM_KITS[k];
      voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
      showPopup("Drum Kit", mc::gm::drumKitName(tr.program));
    } else {
      tr.program = clamp7(static_cast<int>(tr.program) + dir);
      voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
      char v[24];
      snprintf(v, sizeof(v), "%03d %s", tr.program, trackPatchName(t));
      showPopup("Program", v);
    }
  }

  // ===========================================================================================
  // Pads: context layer first, then the bank's layout
  // ===========================================================================================
  void handlePadPress(uint8_t idx, uint8_t vel) {
    if (idx >= 16) return;
    if (contextHeld) {
      onContextPad(idx);
      return;
    }
    switch (def().pads) {
      case Pads::TrackPlay:   onTrackPlayPad(idx, true); break;
      case Pads::MixerStrip:  onMixerPad(idx, true); break;
      case Pads::FxPerform:   onFxPad(idx, true); break;
      case Pads::TrackPick:   onTrackPickPad(idx, true); break;
      case Pads::Steps:       onStepPadPress(idx, vel); break;
      case Pads::Euclid:      onEuclidPad(idx, true); break;
      case Pads::CellsCue:    onCellsPad(idx, true); break;
      case Pads::GlobalTools: onGlobalPad(idx); break;
    }
  }

  void handlePadRelease(uint8_t idx) {
    if (idx >= 16) return;
    if (contextHeld) {
      if (contextShowsLanes() && idx >= 8) {
        const Track& tr = seq.track(activeTrack);
        voices.noteOff(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[lanePadToDrum(idx - 8)], 0);
      }
      return;
    }
    switch (def().pads) {
      case Pads::TrackPlay:   onTrackPlayPad(idx, false); break;
      case Pads::MixerStrip:  onMixerPad(idx, false); break;
      case Pads::FxPerform:   onFxPad(idx, false); break;
      case Pads::TrackPick:   onTrackPickPad(idx, false); break;
      case Pads::Steps:       onStepPadRelease(idx); break;
      case Pads::Euclid:      onEuclidPad(idx, false); break;
      case Pads::CellsCue:    onCellsPad(idx, false); break;
      default: break;
    }
  }

  // --- TrackPlay: top = select track (Func: tap src, tap dst = copy track) · bottom = hold keys ---
  void onTrackPlayPad(uint8_t idx, bool down) {
    if (idx < 8) {
      if (!down) return;
      if (funcHeld) copyTrackGesture(idx);
      else selectTrack(idx);
      return;
    }
    if (idx == ux::pad::SUSTAIN) {
      setPadSustain(down);
      showPopup("Sustain", down ? "HOLD" : "OFF");
    } else if (idx == ux::pad::TRANSPOSE) {
      transpose.armed = down; // keys transpose only while the pad is held
      if (down) showPopup("Transpose", "Play a key");
      statDirty = true;
    }
    padsDirty = true;
  }

  // Func held: first track pad = source, every further tap pastes the source onto that track.
  void copyTrackGesture(uint8_t t) {
    funcComboUsed = true;
    char title[24];
    if (funcCopySourceTrack < 0) {
      funcCopySourceTrack = static_cast<int8_t>(t);
      snprintf(title, sizeof(title), "COPY T%d:%s", t + 1, seq.track(t).label);
      showPopup(title, "Tap dst track");
    } else if (funcCopySourceTrack != t) {
      seq.copyTrack(static_cast<uint8_t>(funcCopySourceTrack), t);
      snprintf(title, sizeof(title), "T%d -> T%d:%s", funcCopySourceTrack + 1, t + 1, seq.track(t).label);
      showPopup(title, "Pattern Copied");
    }
    padsDirty = statDirty = true;
  }

  void setPadSustain(bool on) {
    if (on) {
      const Track& tr = seq.track(activeTrack);
      padSustainVoice = {tr.bus, tr.midiCh, 0};
      voices.cc(tr.bus, tr.midiCh, 64, 127);
    } else if (padSustainVoice.ch != 0) {
      voices.cc(padSustainVoice.bus, padSustainVoice.ch, 64, 0);
      padSustainVoice.ch = 0;
    }
  }

  // --- MixerStrip: top = hold for channel strip · bottom = mute (Func: solo), tap/hold ---
  void onMixerPad(uint8_t idx, bool down) {
    bool isL6 = showsL6();
    if (idx < 8) {
      if (down) {
        heldPad = static_cast<int8_t>(idx);
        heldPadUsedAsMod = true;
        char title[20];
        if (isL6) {
          lastL6Idx = idx;
          snprintf(title, sizeof(title), "L6M CH%d STRIP", idx + 1);
          static const char* const L6_STRIP[8] = {"HiEQ", "MdEQ", "LoEQ", "Pan", "Aux1", "Aux2", "EFX", "Lvl"};
          showGridPopup(title, L6_STRIP);
        } else {
          activeTrack = idx;
          snprintf(title, sizeof(title), "T%d:%s STRIP", idx + 1, seq.track(idx).label);
          static const char* const TRK_STRIP[8] = {"Cut", "Res", "Rel", "Pan", "Rev", "Cho", "Expr", "Vol"};
          showGridPopup(title, TRK_STRIP);
        }
      } else if (heldPad == idx) {
        heldPad = -1;
      }
      padsDirty = statDirty = true;
      return;
    }
    uint8_t ch = static_cast<uint8_t>(idx - 8);
    if (down) {
      uint8_t tag = funcHeld ? TAG_SOLO : TAG_MUTE;
      if (funcHeld) funcComboUsed = true;
      latch.press(idx, millis(), tag);
      toggleChannel(ch, tag == TAG_SOLO, isL6);
    } else {
      uint8_t tag = 0;
      if (latch.release(idx, millis(), tag)) toggleChannel(ch, tag == TAG_SOLO, isL6); // hold = temporary
    }
    padsDirty = true;
  }

  void toggleChannel(uint8_t ch, bool solo, bool isL6) {
    char t[20];
    if (isL6) {
      lastL6Idx = ch;
      snprintf(t, sizeof(t), "L6M CH%d", ch + 1);
      if (solo) l6.toggleSolo(ch); else l6.toggleMute(ch);
      showPopup(t, solo ? (l6.strip(ch).solo ? "SOLO" : "SOLO OFF") : (l6.strip(ch).muted ? "MUTED" : "ACTIVE"));
    } else {
      Track& tr = seq.track(ch);
      if (solo) tr.solo = !tr.solo; else tr.muted = !tr.muted;
      seq.syncTrackMutes();
      showPopup(tr.label, solo ? (tr.solo ? "SOLO" : "SOLO OFF") : (tr.muted ? "MUTED" : "ACTIVE"));
    }
    statDirty = true;
  }

  // --- FxPerform: top = toggle FX target tracks · bottom = performance FX, tap = latch / hold ---
  void onFxPad(uint8_t idx, bool down) {
    if (idx < 8) {
      if (!down) return;
      fxTargets ^= static_cast<uint8_t>(1U << idx);
      bool on = (fxTargets >> idx) & 1U;
      for (uint8_t fx = 0; fx < ux::pad::FX_COUNT; ++fx) {
        if ((fxOn >> fx) & 1U) applyFxToTrack(fx, idx, on);
      }
      refreshFxMasks();
      char t[20];
      snprintf(t, sizeof(t), "FX Target T%d", idx + 1);
      showPopup(t, on ? "ON" : "OFF");
      padsDirty = true;
      return;
    }
    uint8_t fx = static_cast<uint8_t>(idx - 8);
    uint8_t tag = 0;
    if (down) {
      latch.press(idx, millis(), TAG_FX);
      setFx(fx, !((fxOn >> fx) & 1U));
    } else if (latch.release(idx, millis(), tag)) {
      setFx(fx, !((fxOn >> fx) & 1U)); // hold = momentary
    }
    padsDirty = true;
  }

  bool isRollFx(uint8_t fx) const { return fx >= ux::pad::FX_ROLL4 && fx <= ux::pad::FX_ROLL1; }

  void setFx(uint8_t fx, bool on) {
    if (((fxOn >> fx) & 1U) == (on ? 1U : 0U)) return;
    if (on && isRollFx(fx)) {
      fxOn &= static_cast<uint8_t>(~((1U << ux::pad::FX_ROLL4) | (1U << ux::pad::FX_ROLL2) | (1U << ux::pad::FX_ROLL1)));
    }
    if (on) fxOn |= static_cast<uint8_t>(1U << fx);
    else fxOn &= static_cast<uint8_t>(~(1U << fx));
    if (!isRollFx(fx) && fx != ux::pad::FX_KILL) {
      for (uint8_t t = 0; t < 8; ++t) {
        if ((fxTargets >> t) & 1U) applyFxToTrack(fx, t, on);
      }
    }
    refreshFxMasks();
    showPopup(ux::pad::FX_NAMES[fx], on ? "ON" : "OFF");
  }

  // Roll and Kill are sequencer-side masks; recompute them from fxOn + targets.
  void refreshFxMasks() {
    uint8_t roll = 0;
    for (uint8_t i = 0; i < 3; ++i) {
      if ((fxOn >> (ux::pad::FX_ROLL4 + i)) & 1U) roll = ux::pad::ROLL_STEPS[i];
    }
    uint8_t rollMask = roll ? fxTargets : 0;
    if (roll != appliedRoll || rollMask != appliedRollMask) { // re-anchoring restarts the repeat
      seq.setRoll(roll, rollMask);
      appliedRoll = roll;
      appliedRollMask = rollMask;
    }
    uint8_t kill = ((fxOn >> ux::pad::FX_KILL) & 1U) ? fxTargets : 0;
    if (kill != seq.currentKillMask()) seq.setKillMask(kill);
  }

  // Throw FX override a track's stored value while on and restore it when off.
  void applyFxToTrack(uint8_t fx, uint8_t t, bool on) {
    const Track& tr = seq.track(t);
    switch (fx) {
      case ux::pad::FX_REVERB:  voices.cc(tr.bus, tr.midiCh, 91, on ? 127 : tr.reverb); break;
      case ux::pad::FX_CHORUS:  voices.cc(tr.bus, tr.midiCh, 93, on ? 127 : tr.chorus); break;
      case ux::pad::FX_DARK:    voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, on ? 12 : tr.cutoff); break;
      case ux::pad::FX_VIBRATO: voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibDepth, on ? 127 : tr.vibDepth); break;
      default: break;
    }
  }

  // --- TrackPick: hold a track pad to unlock the guarded encoders for that track ---
  void onTrackPickPad(uint8_t idx, bool down) {
    if (idx >= 8) return;
    if (down) {
      heldPad = static_cast<int8_t>(idx);
      char t[24];
      snprintf(t, sizeof(t), "T%d:%s CONFIG", idx + 1, seq.track(idx).label);
      const char* cells[8];
      fillActiveEncLabels(cells);
      showGridPopup(t, cells);
    } else if (heldPad == idx) {
      heldPad = -1;
    }
    padsDirty = statDirty = true;
  }

  // --- Steps: tap toggle · hold = p-locks / chord rec · hold A + tap B = tie · Func = copy ---
  void onStepPadPress(uint8_t idx, uint8_t vel) {
    (void)vel;
    uint8_t stepIdx = stepIndex(idx);
    if (funcHeld) {
      funcComboUsed = true;
      char title[22];
      if (funcCopySourceStep < 0) {
        seq.copyStep(activeTrack, stepIdx, stepClip);
        funcCopySourceStep = static_cast<int8_t>(stepIdx);
        snprintf(title, sizeof(title), "COPY STP %02d", stepIdx + 1);
        showPopup(title, "Tap dst (+Pad^v)");
      } else {
        seq.pasteStep(activeTrack, stepIdx, stepClip);
        snprintf(title, sizeof(title), "PASTE -> %02d", stepIdx + 1);
        showPopup(title, stepClip.active ? "Step Copied" : "Rest Copied");
      }
      padsDirty = statDirty = true;
      return;
    }
    if (heldPad >= 0 && heldPad != idx) {
      uint8_t startStep = stepIndex(static_cast<uint8_t>(heldPad));
      heldPadUsedAsMod = true;
      char title[22], val[22];
      if (stepIdx > startStep) {
        uint8_t span = seq.setStepTie(activeTrack, startStep, stepIdx);
        snprintf(title, sizeof(title), "STP %02d -> %02d", startStep + 1, stepIdx + 1);
        snprintf(val, sizeof(val), "TIE (%d steps)", span);
      } else {
        seq.setStepTie(activeTrack, startStep, startStep);
        snprintf(title, sizeof(title), "STP %02d", startStep + 1);
        snprintf(val, sizeof(val), "TIE OFF (1 st)");
      }
      showPopup(title, val);
      padsDirty = statDirty = true;
      return;
    }
    heldPad = static_cast<int8_t>(idx);
    heldPadUsedAsMod = false;
    stepRecCleared = false;
    showStepHoldInfo(stepIdx);
    padsDirty = true;
  }

  void onStepPadRelease(uint8_t idx) {
    if (heldPad != idx) return;
    if (!heldPadUsedAsMod) {
      uint8_t stepIdx = stepIndex(idx);
      char title[22];
      if (isDrumSeqTrack()) {
        bool on = seq.toggleStepNote(activeTrack, stepIdx, selectedDrumNote(), 105);
        snprintf(title, sizeof(title), "S%02d %s", stepIdx + 1, selectedDrumName());
        showPopup(title, on ? "ON" : "OFF");
      } else {
        bool on = seq.toggleStep(activeTrack, stepIdx);
        snprintf(title, sizeof(title), "Step %d", stepIdx + 1);
        showPopup(title, on ? "Active" : "Off");
      }
    }
    heldPad = -1;
    heldPadUsedAsMod = false;
    stepRecCleared = false;
    padsDirty = statDirty = true;
  }

  void clearHeldStep() {
    uint8_t stepIdx = stepIndex(static_cast<uint8_t>(heldPad));
    heldPadUsedAsMod = true;
    char title[20];
    snprintf(title, sizeof(title), "STP %02d", stepIdx + 1);
    if (seq.track(activeTrack).steps[stepIdx].hasLocks()) {
      seq.clearStepLocks(activeTrack, stepIdx);
      showPopup(title, "Locks Cleared");
    } else {
      seq.clearStepNotes(activeTrack, stepIdx);
      seq.withLock([&]() {
        seq.track(activeTrack).steps[stepIdx].active = false;
        seq.track(activeTrack).steps[stepIdx].tieSteps = 1;
      });
      showPopup(title, "Step Cleared");
    }
    padsDirty = true;
  }

  void showStepHoldInfo(uint8_t stepIdx) {
    const Step& st = seq.track(activeTrack).steps[stepIdx & 0x1F];
    char title[24];
    if (isDrumSeqTrack()) {
      bool hasSel = seq.stepHasNote(activeTrack, stepIdx, selectedDrumNote());
      snprintf(title, sizeof(title), "S%02d %.9s%s", stepIdx + 1, selectedDrumName(), hasSel ? "*" : "");
    } else if (st.active) {
      uint8_t nc = seq.stepNoteCount(activeTrack, stepIdx);
      if (nc > 1) {
        snprintf(title, sizeof(title), "S%02d [%dN %dst]", stepIdx + 1, nc, st.tieSteps);
      } else {
        char nBuf[8];
        int16_t fn = seq.stepFirstNote(activeTrack, stepIdx);
        if (fn >= 0) mc::music::formatNote(static_cast<uint8_t>(fn), nBuf, sizeof(nBuf));
        else snprintf(nBuf, sizeof(nBuf), "---");
        snprintf(title, sizeof(title), "S%02d [%s %dst]", stepIdx + 1, nBuf, st.tieSteps);
      }
    } else {
      snprintf(title, sizeof(title), "S%02d [REST]", stepIdx + 1);
    }
    static const char* const STEP_CELLS[8] = {"Pit", "Vel", "Gate", "Prob", "Cut", "Res", "FX", "Rat"};
    showGridPopup(title, STEP_CELLS);
  }

  // --- Euclid lane steps view: tap = flip one step of the lane ---
  // --- Euclid all-lanes view: tap lane = open its steps · hold lane = target for encoders/keys ·
  //     Func + lane = mute · hold lane + Func = clear · melodic bottom row = lane mutes ---
  void onEuclidPad(uint8_t idx, bool down) {
    if (!euLanesView) {
      if (down) flipEuclidStep(stepIndex(idx));
      return;
    }
    bool drums = isDrumSeqTrack();
    if (!drums && idx >= 8) {
      if (down) toggleEuclidLaneMute(static_cast<uint8_t>(idx - 8));
      return;
    }
    const Track& tr = seq.track(activeTrack);
    if (down) {
      if (funcHeld) {
        funcComboUsed = true;
        toggleEuclidLaneMute(idx);
        return;
      }
      heldPad = static_cast<int8_t>(idx);
      heldPadUsedAsMod = false;
      selectEuclidLane(idx);
      if (drums) voices.noteOn(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[idx], 100);
      return;
    }
    if (heldPad != static_cast<int8_t>(idx)) return;
    heldPad = -1;
    if (drums) voices.noteOff(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[idx], 0);
    if (!heldPadUsedAsMod) { // a plain tap opens the lane
      euLanesView = false;
      showEncBankGrid();
    }
    padsDirty = statDirty = lcdDirty = true;
  }

  void flipEuclidStep(uint8_t stepIdx) {
    uint8_t li = euclidLaneIdx();
    mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, li);
    l.touch(seq.euclidGlobals());
    if (stepIdx >= l.len()) return;
    seq.flipEuclidStep(activeTrack, li, stepIdx);
    char title[20];
    snprintf(title, sizeof(title), "L%d Step %d", li + 1, stepIdx + 1);
    showPopup(title, l.hitAt(stepIdx) ? "Hit" : "Rest");
    padsDirty = lcdDirty = true;
  }

  void selectEuclidLane(uint8_t lane) {
    euLane[activeTrack] = static_cast<uint8_t>(lane % euclidLaneCount());
    char name[20];
    euclidLaneName(euclidLaneIdx(), name, sizeof(name));
    const mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, euclidLaneIdx());
    char val[24];
    if (l.used) snprintf(val, sizeof(val), "E%d/%d R%d%s", l.pulses, l.len(), l.rotation % l.len(), l.muted ? " MUTE" : "");
    else snprintf(val, sizeof(val), "empty");
    showPopup(name, val);
    padsDirty = statDirty = lcdDirty = true;
  }

  void toggleEuclidLaneMute(uint8_t lane) {
    mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, lane);
    l.muted = !l.muted;
    char name[20];
    euclidLaneName(lane, name, sizeof(name));
    showPopup(name, l.muted ? "Lane Muted" : "Lane Active");
    padsDirty = lcdDirty = true;
  }

  // Hold lane + Func (all-lanes view): reset the lane to an untouched, silent lane.
  void clearHeldEuclidLane() {
    uint8_t lane = static_cast<uint8_t>(heldPad);
    heldPadUsedAsMod = true;
    seq.clearEuclidLane(activeTrack, lane);
    char name[20];
    euclidLaneName(lane, name, sizeof(name));
    showPopup(name, "Lane Cleared");
    padsDirty = lcdDirty = true;
  }

  // Melodic lane notes from the keybed: keys pressed together form one chord; a new press after
  // all keys were released replaces the lane's notes.
  bool euclidTakesKeys() const {
    if (currentBank() != Bank::Euclid || isDrumSeqTrack() || contextHeld) return false;
    return !euLanesView || (heldPad >= 0 && heldPad < 8);
  }

  void enterEuclidKey(uint8_t key, uint8_t vel) {
    uint8_t lane = euLanesView ? static_cast<uint8_t>(heldPad) : euclidLaneIdx();
    mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, lane);
    bool fresh = !(euEntryKeys[0] | euEntryKeys[1] | euEntryKeys[2] | euEntryKeys[3]);
    l.touch(seq.euclidGlobals());
    if (fresh) l.noteCount = 0;
    l.vel = fresh ? vel : max(l.vel, vel); // melodic lane velocity = how hard its notes were played
    l.addNote(key);
    euEntryKeys[key >> 5] |= (1UL << (key & 31));
    if (euLanesView) heldPadUsedAsMod = true;
    char name[20], val[24];
    euclidLaneName(lane, name, sizeof(name));
    snprintf(val, sizeof(val), "%d note%s %s", l.noteCount, l.noteCount > 1 ? "s" : "",
             l.noteCount > 1 ? mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)] : "");
    showPopup(name, val);
    padsDirty = statDirty = lcdDirty = true;
  }

  // --- CellsCue: top 1 = mute (tap/hold), 2 = transpose follow · bottom = bars ---
  // Bar pads: press jumps to the bar and loops it while held; release plays on from there.
  void onCellsPad(uint8_t idx, bool down) {
    if (!cellsLoaded()) {
      if (down) showPopup("Cells", "No piece loaded");
      return;
    }
    if (idx == ux::pad::CELLS_MUTE) {
      uint8_t tag = 0;
      if (down) latch.press(idx, millis(), TAG_CELLS_MUTE);
      if (down || latch.release(idx, millis(), tag)) {
        bool m = cellsPlayer->toggleMuted();
        showPopup("Cells Loop", m ? "MUTED" : cellsPlayer->pieceName());
      }
    } else if (idx == ux::pad::CELLS_FOLLOW && down) {
      bool tf = cellsPlayer->toggleTransposeFollow();
      showPopup("Cells Transp", tf ? "Follow ON" : "Follow OFF");
    } else if (idx >= 8) {
      uint32_t bar = static_cast<uint32_t>(barPage) * 8U + (idx - 8);
      if (bar >= cellsStatus().totalBars) return;
      if (down) {
        cellsPlayer->cueToBar(bar);
        cellsPlayer->setLoopWindow(bar, 1);
        char b[16];
        snprintf(b, sizeof(b), "Bar %lu", static_cast<unsigned long>(bar + 1));
        showPopup("Cells Cue", b);
      } else {
        cellsPlayer->setLoopWindow(0, 0);
        cellsLoopBars = 0;
      }
    }
    padsDirty = statDirty = lcdDirty = true;
  }

  // --- GlobalTools ---
  void onGlobalPad(uint8_t idx) {
    switch (idx) {
      case ux::pad::GLOBAL_WIFI:  wifiToggleReq = true; break;
      case ux::pad::GLOBAL_PANIC: triggerPanic(); break;
      case ux::pad::GLOBAL_BASS_SPLIT:
        transpose.bassFollowSplit = !transpose.bassFollowSplit;
        transpose.save();
        showPopup("Bass Split", transpose.bassFollowSplit ? "T1 plays on transpose" : "OFF");
        break;
      default: break;
    }
    padsDirty = statDirty = true;
  }

  // ===========================================================================================
  // '>' context layers
  // ===========================================================================================
  bool contextShowsLanes() const {
    ux::Context c = def().context;
    return c == ux::Context::StepTools && isDrumSeqTrack();
  }

  void showContextGrid() {
    switch (def().context) {
      case ux::Context::MixerTools:  showPopup("Mixer Tools", "1:Unmute 2:Unsolo"); break;
      case ux::Context::StepTools:   showPopup(contextShowsLanes() ? "Tracks | Lanes" : "Tracks | Dup Rot< Rot>", "Func+Pad = Clear"); break;
      case ux::Context::EuclidView:  break; // a view toggle, not a layer
      case ux::Context::CellsTools:  showPopup("Cells Tools", "1:Reset Cue"); break;
      case ux::Context::None: break;
    }
  }

  void onContextPad(uint8_t idx) {
    switch (def().context) {
      case ux::Context::MixerTools:  onMixerTool(idx); break;
      case ux::Context::StepTools:   onSequenceContextPad(idx); break;
      case ux::Context::EuclidView:  break;
      case ux::Context::CellsTools:
        if (idx == ux::pad::TOOL_CUE_RESET && cellsPlayer) {
          cellsPlayer->resetCue();
          cellsLoopBars = 0;
          showPopup("Cells", "Cue Reset");
        }
        break;
      case ux::Context::None: break;
    }
    padsDirty = statDirty = true;
  }

  void onMixerTool(uint8_t idx) {
    bool isL6 = showsL6();
    if (idx != ux::pad::TOOL_UNMUTE_ALL && idx != ux::pad::TOOL_UNSOLO_ALL) return;
    bool solo = (idx == ux::pad::TOOL_UNSOLO_ALL);
    for (uint8_t i = 0; i < 8; ++i) {
      if (isL6) {
        if (solo ? l6.strip(i).solo : l6.strip(i).muted) solo ? l6.toggleSolo(i) : l6.toggleMute(i);
      } else {
        if (solo) seq.track(i).solo = false; else seq.track(i).muted = false;
      }
    }
    if (!isL6) seq.syncTrackMutes();
    showPopup(isL6 ? "L6max" : "Tracks", solo ? "All Solos Off" : "All Unmuted");
  }

  // Sequence context: top = tracks (Func + track = clear its pattern)
  //                   bottom = drum lanes (Func + lane = clear lane) or melodic tools
  void onSequenceContextPad(uint8_t idx) {
    if (idx < 8) {
      if (funcHeld) {
        funcComboUsed = true;
        seq.clearTrackPattern(idx);
        char msg[24];
        snprintf(msg, sizeof(msg), "T%d %s", idx + 1, seq.track(idx).label);
        showPopup("Pattern Cleared", msg);
      } else {
        selectTrack(idx);
      }
      return;
    }
    uint8_t col = static_cast<uint8_t>(idx - 8);
    if (contextShowsLanes()) {
      uint8_t lane = lanePadToDrum(col);
      uint8_t note = mc::gm::DRUM_PAD_NOTES[lane];
      if (funcHeld) {
        funcComboUsed = true;
        seq.eraseNoteLane(activeTrack, note);
        showPopup("Lane Cleared", mc::gm::DRUM_PAD_NAMES[lane]);
        return;
      }
      selectDrumLane(lane);
      const Track& tr = seq.track(activeTrack);
      voices.noteOn(tr.bus, tr.midiCh, note, 100);
      return;
    }
    // Melodic tools
    switch (col) {
      case 0: seq.duplicatePage1To2(activeTrack); stepPage = 1; showPopup("Page Duplicate", "1-16 -> 17-32"); break;
      case 1: seq.rotatePattern(activeTrack, -1); showPopup("Pattern Rotate", "<< Left"); break;
      case 2: seq.rotatePattern(activeTrack, 1);  showPopup("Pattern Rotate", "Right >>"); break;
      default: break;
    }
  }

  void selectDrumLane(uint8_t lane) {
    selectedDrumPad = lane & 0x0F;
    showPopup("Drum Lane", mc::gm::DRUM_PAD_NAMES[selectedDrumPad]);
    padsDirty = statDirty = true;
  }

  // ===========================================================================================
  // Keybed (USB port 0): keys, pitch, mod, sustain, Custom 1-4 pass-through, native Drum pads
  // ===========================================================================================
  void handleKeybedPort(const mc::MidiMsg& ev, uint8_t type) {
    bool isNote = (type == 0x90 || type == 0x80);
    // The Launchkey's own Drum pad mode (Shift + Pad 10) plays on Ch 10 -> the drum track
    if (isNote && (ev.status & 0x0F) == 9) {
      handleNativeDrumPad(ev, type);
      return;
    }

    const Track& tr = seq.track(activeTrack);
    if (type == 0x90 && ev.data2 > 0) {
      uint8_t key = ev.data1 & 0x7F;
      uint8_t vel = ev.data2 & 0x7F;

      // A. Hold step pad + keys = (poly) step recording
      if (def().pads == Pads::Steps && heldPad >= 0 && !contextHeld) {
        uint8_t stepIdx = stepIndex(static_cast<uint8_t>(heldPad));
        if (!stepRecCleared && !isDrumSeqTrack()) {
          seq.clearStepNotes(activeTrack, stepIdx);
          stepRecCleared = true;
        }
        heldPadUsedAsMod = true;
        seq.addStepNote(activeTrack, stepIdx, key, vel);
        char nBuf[8], title[20], val[24];
        mc::music::formatNote(key, nBuf, sizeof(nBuf));
        snprintf(title, sizeof(title), "STP %02d REC", stepIdx + 1);
        snprintf(val, sizeof(val), "%s (%d notes)", nBuf, seq.stepNoteCount(activeTrack, stepIdx));
        showPopup(title, val);
        padsDirty = true;
        voices.noteOn(tr.bus, tr.midiCh, key, vel);
        heldKeys[key] = {tr.bus, tr.midiCh, key};
        return;
      }

      // B. Transposition while the Transpose pad (or Shift) is held
      if (transpose.armed || shiftHeld) {
        transpose.requestFromKey(key, seq.isPlaying());
        char banner[24];
        transpose.formatBanner(banner, sizeof(banner));
        showPopup("Transpose", banner);
        statDirty = true;
        if (transpose.bassFollowSplit) {
          const Track& bass = seq.track(0);
          voices.noteOn(bass.bus, bass.midiCh, key, vel);
          heldKeys[key] = {bass.bus, bass.midiCh, key};
        }
        return;
      }

      // C. Drum track in a step view: playing a GM drum key selects that lane.
      //    Melodic Euclid lane (or held lane pad): keys set the lane's notes (chord = together).
      if ((def().pads == Pads::Steps || def().pads == Pads::Euclid) && isDrumSeqTrack()) {
        int8_t dIdx = drumPadIndexForNote(key);
        if (dIdx >= 0) {
          if (def().pads == Pads::Euclid) selectEuclidLane(static_cast<uint8_t>(dIdx));
          else selectDrumLane(static_cast<uint8_t>(dIdx));
        }
      } else if (euclidTakesKeys()) {
        enterEuclidKey(key, vel);
      }

      // D. Live recording
      if (seq.isRecording() && seq.isPlaying()) {
        seq.addStepNote(activeTrack, tr.curStep, key, vel);
        padsDirty = true;
      }

      // E. Play the active track
      if (heldKeys[key].ch != 0) voices.noteOff(heldKeys[key].bus, heldKeys[key].ch, heldKeys[key].note, 0);
      heldKeys[key] = {tr.bus, tr.midiCh, key};
      voices.noteOn(tr.bus, tr.midiCh, key, vel);
      return;
    }

    if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
      uint8_t key = ev.data1 & 0x7F;
      euEntryKeys[key >> 5] &= ~(1UL << (key & 31));
      if (heldKeys[key].ch != 0) {
        voices.noteOff(heldKeys[key].bus, heldKeys[key].ch, heldKeys[key].note, ev.data2);
        heldKeys[key].ch = 0;
      }
      return;
    }

    if (type == 0xB0) {
      if (inCustomEncMode && ev.data1 != 1 && ev.data1 != 64) {
        if (paramReg && paramReg->handleMidiCc(ev)) {
          lcdDirty = true;
          return;
        }
        uint8_t nativeCh = (ev.status & 0x0F) + 1;
        voices.cc(routes::Ext, nativeCh, ev.data1, ev.data2);
        return;
      }
      if (ev.data1 == 64) {
        if (ev.data2 >= 64) {
          if (sustainVoice.ch != 0 && (sustainVoice.bus != tr.bus || sustainVoice.ch != tr.midiCh)) {
            voices.cc(sustainVoice.bus, sustainVoice.ch, 64, 0);
          }
          sustainVoice = {tr.bus, tr.midiCh, 0};
          voices.cc(tr.bus, tr.midiCh, 64, ev.data2);
        } else if (sustainVoice.ch != 0) {
          voices.cc(sustainVoice.bus, sustainVoice.ch, 64, ev.data2);
          sustainVoice.ch = 0;
        } else {
          voices.cc(tr.bus, tr.midiCh, 64, ev.data2);
        }
      } else {
        voices.cc(tr.bus, tr.midiCh, ev.data1, ev.data2);
      }
      return;
    }

    if (type == 0xE0) voices.pitchBend(tr.bus, tr.midiCh, ev.data1, ev.data2);
    else if (type == 0xD0) voices.channelPressure(tr.bus, tr.midiCh, ev.data1);
  }

  void handleNativeDrumPad(const mc::MidiMsg& ev, uint8_t type) {
    int8_t dt = isDrumSeqTrack() ? static_cast<int8_t>(activeTrack) : firstDrumTrack();
    if (dt < 0) return;
    const Track& drm = seq.track(static_cast<uint8_t>(dt));
    uint8_t note = ev.data1 & 0x7F;
    if (type == 0x90 && ev.data2 > 0) {
      voices.noteOn(drm.bus, drm.midiCh, note, ev.data2);
      if (seq.isRecording() && seq.isPlaying()) seq.addStepNote(static_cast<uint8_t>(dt), drm.curStep, note, ev.data2);
      int8_t lane = drumPadIndexForNote(note);
      if (lane >= 0 && dt == activeTrack) selectDrumLane(static_cast<uint8_t>(lane));
    } else {
      voices.noteOff(drm.bus, drm.midiCh, note, 0);
    }
  }

  // ===========================================================================================
  // Encoders: held target -> guard -> bank
  // ===========================================================================================
  void dispatchEncoder(uint8_t enc, int val, bool isRel) {
    const ux::BankDef& d = def();
    if (d.pads == Pads::Steps && heldPad >= 0 && !contextHeld) {
      heldPadUsedAsMod = true;
      applyStepPLockEncoder(stepIndex(static_cast<uint8_t>(heldPad)), enc, val, isRel);
      return;
    }
    if (d.pads == Pads::MixerStrip && heldPad >= 0 && heldPad < 8) {
      applyMixerStripEncoder(static_cast<uint8_t>(heldPad), enc, val, isRel);
      return;
    }
    if (d.guard == ux::Guard::HoldTrackPad && !(heldPad >= 0 && heldPad < 8)) {
      previewEncoder(enc, "Hold track pad");
      return;
    }

    switch (d.bank) {
      case Bank::Sound:       applySoundEncoder(enc, val, isRel); break;
      case Bank::Tone:        applyToneEncoder(enc, val, isRel); break;
      case Bank::MixTracks:
      case Bank::MixL6:       applyMixerBankEncoder(enc, val, isRel); break;
      case Bank::FxMaster:    applyFxMasterEncoder(enc, val, isRel); break;
      case Bank::TrackConfig: applyTrackConfigEncoder(static_cast<uint8_t>(heldPad), enc, val, isRel); break;
      case Bank::Steps:       applyStepsEncoder(enc, val, isRel); break;
      case Bank::Euclid:      applyEuclidEncoder(enc, val, isRel); break;
      case Bank::Cells:       applyCellsEncoder(enc, val, isRel); break;
      case Bank::Global:      applyGlobalEncoder(enc, val, isRel); break;
    }
  }

  // Show the encoder's current value without changing it (guarded banks).
  void previewEncoder(uint8_t enc, const char* hint) {
    const char* labels[8];
    char vals[8][6];
    fillActiveEncLabels(labels);
    fillActiveEncValues(vals);
    char title[24], v[24];
    snprintf(title, sizeof(title), "T%d %s: %s", activeTrack + 1, labels[enc & 7], vals[enc & 7]);
    snprintf(v, sizeof(v), "%s", hint);
    showPopup(title, v);
  }

  void applySoundEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    bool ext = (tr.bus == routes::Ext);
    bool kit = !ext && tr.midiCh == 10;
    char vBuf[24];
    switch (enc) {
      case 0:
        if (kit) setDrumKit(tr, val, isRel);
        else {
          tr.program = turn7(tr.program, val, isRel);
          voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, trackPatchName(activeTrack));
          showPopup("Program", vBuf);
        }
        statDirty = padsDirty = true; // family color may change
        break;
      case 1:
        if (ext) {
          tr.bank = static_cast<uint8_t>(turnIdx(tr.bank, val, isRel, 0, 127));
          voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
          showPopup("Bank MSB", vBuf);
        } else if (kit) {
          setDrumKit(tr, val, isRel);
        } else {
          int fam = turnIdx(tr.program / 8, val, isRel, 0, 15);
          tr.program = static_cast<uint8_t>(fam * 8);
          voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          showPopup(mc::gm::FAMILY_NAMES[fam], trackPatchName(activeTrack));
        }
        statDirty = padsDirty = true;
        break;
      case 2:
        tr.volume = turn7(tr.volume, val, isRel);
        if (!seq.isTrackEffectivelyMuted(activeTrack)) voices.cc(tr.bus, tr.midiCh, 7, tr.volume);
        showParam7("Volume", tr.volume);
        break;
      case 3:
        tr.pan = turn7(tr.pan, val, isRel);
        voices.cc(tr.bus, tr.midiCh, 10, tr.pan);
        formatPan(vBuf, sizeof(vBuf), tr.pan);
        showParamBar("Pan", vBuf, tr.pan, 0, 127, true);
        break;
      case 4:
        if (ext) { tr.macro1 = turn7(tr.macro1, val, isRel); voices.cc(tr.bus, tr.midiCh, 80, tr.macro1); showParam7("Macro 1", tr.macro1); }
        else     { tr.reverb = turn7(tr.reverb, val, isRel); voices.cc(tr.bus, tr.midiCh, 91, tr.reverb); showParam7("Reverb", tr.reverb); }
        break;
      case 5:
        if (ext) { tr.macro2 = turn7(tr.macro2, val, isRel); voices.cc(tr.bus, tr.midiCh, 81, tr.macro2); showParam7("Macro 2", tr.macro2); }
        else     { tr.chorus = turn7(tr.chorus, val, isRel); voices.cc(tr.bus, tr.midiCh, 93, tr.chorus); showParam7("Chorus", tr.chorus); }
        break;
      case 6: tr.cutoff = turn7(tr.cutoff, val, isRel); voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, tr.cutoff); showParam7("Cutoff", tr.cutoff); break;
      case 7: tr.resonance = turn7(tr.resonance, val, isRel); voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Resonance, tr.resonance); showParam7("Resonance", tr.resonance); break;
    }
  }

  void setDrumKit(Track& tr, int val, bool isRel) {
    int k = turnIdx(mc::gm::drumKitIndex(tr.program), val, isRel, 0, static_cast<int>(mc::gm::DRUM_KIT_COUNT) - 1);
    tr.program = mc::gm::DRUM_KITS[k];
    voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
    showPopup("Drum Kit", mc::gm::drumKitName(tr.program));
  }

  void applyToneEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    switch (enc) {
      case 0: tr.attack   = turn7(tr.attack, val, isRel);   voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Attack, tr.attack);     showParam7("Attack", tr.attack); break;
      case 1: tr.decay    = turn7(tr.decay, val, isRel);    voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Decay, tr.decay);       showParam7("Decay", tr.decay); break;
      case 2: tr.release  = turn7(tr.release, val, isRel);  voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Release, tr.release);   showParam7("Release", tr.release); break;
      case 3: { // Glide time; 0 = portamento off (one control, no separate on/off toggle)
        tr.glideTime = turn7(tr.glideTime, val, isRel);
        tr.glideOn = tr.glideTime > 0;
        voices.glide(tr.bus, tr.midiCh, tr.glideOn, tr.glideTime);
        if (tr.glideOn) showParam7("Glide", tr.glideTime);
        else showParamBar("Glide", "OFF", 0, 0, 127);
        break;
      }
      case 4: tr.vibRate  = turn7(tr.vibRate, val, isRel);  voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibRate, tr.vibRate);   showParam7("Vib Rate", tr.vibRate); break;
      case 5: tr.vibDepth = turn7(tr.vibDepth, val, isRel); voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibDepth, tr.vibDepth); showParam7("Vib Depth", tr.vibDepth); break;
      case 6: tr.vibDelay = turn7(tr.vibDelay, val, isRel); voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibDelay, tr.vibDelay); showParam7("Vib Delay", tr.vibDelay); break;
      case 7: tr.expr     = turn7(tr.expr, val, isRel);     voices.cc(tr.bus, tr.midiCh, 11, tr.expr);          showParam7("Expression", tr.expr); break;
    }
  }

  // Mixer: encoder N = channel N level
  void applyMixerBankEncoder(uint8_t enc, int val, bool isRel) {
    char title[24];
    if (!showsL6()) {
      Track& tr = seq.track(enc);
      tr.volume = turn7(tr.volume, val, isRel);
      if (!seq.isTrackEffectivelyMuted(enc)) voices.cc(tr.bus, tr.midiCh, 7, tr.volume);
      snprintf(title, sizeof(title), "T%d:%s VOL", enc + 1, tr.label);
      showParam7(title, tr.volume);
    } else {
      lastL6Idx = enc;
      uint8_t lvl = turn7(l6.strip(enc).level, val, isRel);
      l6.setLevel(enc, lvl);
      snprintf(title, sizeof(title), "L6M CH%d LVL", enc + 1);
      showParam7(title, lvl);
    }
    padsDirty = true;
  }

  void applyMixerStripEncoder(uint8_t chIdx, uint8_t enc, int val, bool isRel) {
    char title[24], vBuf[24];
    if (!showsL6()) {
      Track& tr = seq.track(chIdx);
      static const char* const N[8] = {"CUTOFF", "RES", "REL", "PAN", "REV", "CHO", "EXPR", "VOL"};
      snprintf(title, sizeof(title), "T%d %s", chIdx + 1, N[enc & 7]);
      switch (enc) {
        case 0: tr.cutoff    = turn7(tr.cutoff, val, isRel);    voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, tr.cutoff);       showParam7(title, tr.cutoff); break;
        case 1: tr.resonance = turn7(tr.resonance, val, isRel); voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Resonance, tr.resonance); showParam7(title, tr.resonance); break;
        case 2: tr.release   = turn7(tr.release, val, isRel);   voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Release, tr.release);           showParam7(title, tr.release); break;
        case 3: tr.pan       = turn7(tr.pan, val, isRel);       voices.cc(tr.bus, tr.midiCh, 10, tr.pan); formatPan(vBuf, sizeof(vBuf), tr.pan); showParamBar(title, vBuf, tr.pan, 0, 127, true); break;
        case 4: tr.reverb    = turn7(tr.reverb, val, isRel);    voices.cc(tr.bus, tr.midiCh, 91, tr.reverb);                showParam7(title, tr.reverb); break;
        case 5: tr.chorus    = turn7(tr.chorus, val, isRel);    voices.cc(tr.bus, tr.midiCh, 93, tr.chorus);                showParam7(title, tr.chorus); break;
        case 6: tr.expr      = turn7(tr.expr, val, isRel);      voices.cc(tr.bus, tr.midiCh, 11, tr.expr);                  showParam7(title, tr.expr); break;
        case 7: tr.volume    = turn7(tr.volume, val, isRel);    if (!seq.isTrackEffectivelyMuted(chIdx)) voices.cc(tr.bus, tr.midiCh, 7, tr.volume); showParam7(title, tr.volume); break;
      }
      padsDirty = true;
      return;
    }
    lastL6Idx = chIdx;
    const auto& s = l6.strip(chIdx);
    static const char* const N[8] = {"HI", "MID", "LO", "PAN", "AUX1", "AUX2", "TRIM", "LVL"};
    snprintf(title, sizeof(title), "L6M CH%d %s", chIdx + 1, N[enc & 7]);
    auto eq = [&](uint8_t v) { snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showParamBar(title, vBuf, v, 0, 127, true); };
    switch (enc) {
      case 0: { uint8_t v = turn7(s.eqHigh, val, isRel); l6.setEqHigh(chIdx, v); eq(v); break; }
      case 1: { uint8_t v = turn7(s.eqMid, val, isRel);  l6.setEqMid(chIdx, v);  eq(v); break; }
      case 2: { uint8_t v = turn7(s.eqLow, val, isRel);  l6.setEqLow(chIdx, v);  eq(v); break; }
      case 3: { uint8_t v = turn7(s.pan, val, isRel);    l6.setPan(chIdx, v); formatPan(vBuf, sizeof(vBuf), v); showParamBar(title, vBuf, v, 0, 127, true); break; }
      case 4: { uint8_t v = turn7(s.aux1, val, isRel);   l6.setAux1(chIdx, v);  showParam7(title, v); break; }
      case 5: { uint8_t v = turn7(s.aux2, val, isRel);   l6.setAux2(chIdx, v);  showParam7(title, v); break; }
      case 6: { uint8_t v = turn7(s.efx, val, isRel);    l6.setEfx(chIdx, v);  showParam7(title, v); break; }
      case 7: { uint8_t v = turn7(s.level, val, isRel);  l6.setLevel(chIdx, v); showParam7(title, v); break; }
    }
    padsDirty = true;
  }

  void applyFxMasterEncoder(uint8_t enc, int val, bool isRel) {
    auto& gl = synth.globals();
    switch (enc) {
      case 0: synth.setReverbType(static_cast<uint8_t>(turnIdx(gl.reverbType, val, isRel, 0, 7))); showPopup("SAM Rev Type", mc::gm::REVERB_TYPES[gl.reverbType]); break;
      case 1: synth.setReverbLevel(turn7(gl.reverbLevel, val, isRel)); showParam7("SAM Rev Lvl", gl.reverbLevel); break;
      case 2: synth.setReverbTime(turn7(gl.reverbTime, val, isRel));   showParam7("SAM Rev Time", gl.reverbTime); break;
      case 3: synth.setChorusType(static_cast<uint8_t>(turnIdx(gl.chorusType, val, isRel, 0, 7))); showPopup("SAM Cho Type", mc::gm::CHORUS_TYPES[gl.chorusType]); break;
      case 4: synth.setChorusLevel(turn7(gl.chorusLevel, val, isRel)); showParam7("SAM Cho Lvl", gl.chorusLevel); break;
      case 5: synth.setChorusDepth(turn7(gl.chorusDepth, val, isRel)); showParam7("SAM Cho Dep", gl.chorusDepth); break;
      case 6: synth.setMasterVolume(turn7(gl.masterVol, val, isRel));  showParam7("SAM Master", gl.masterVol); break;
      case 7: {
        uint8_t mf = turn7(outputs.circuit.masterFilter(), val, isRel);
        outputs.circuit.setMasterFilter(mf);
        char vBuf[8];
        snprintf(vBuf, sizeof(vBuf), "%+d", int(mf) - 64);
        showParamBar("Circuit Flt", vBuf, mf, 0, 127, true);
        break;
      }
    }
  }

  // Guarded: only reached while track pad `tIdx` is held.
  void applyTrackConfigEncoder(uint8_t tIdx, uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(tIdx);
    char title[24], vBuf[24];
    snprintf(title, sizeof(title), "T%d Config", tIdx + 1);
    switch (enc) {
      case 0: { // Target bus A/B/C/A+C
        uint8_t nb = static_cast<uint8_t>(turnIdx(static_cast<int>(tr.bus), val, isRel, 0, 3));
        if (nb != tr.bus) {
          seq.withLock([&]() { seq.flushTrackNotes(tIdx); tr.bus = nb; });
          seq.saveTrackConfigs();
        }
        showPopup(title, routeName(tr.bus));
        padsDirty = true;
        break;
      }
      case 1: { // MIDI channel 1..16
        uint8_t nc = static_cast<uint8_t>(turnIdx(tr.midiCh, val, isRel, 1, 16));
        if (nc != tr.midiCh) {
          seq.withLock([&]() { seq.flushTrackNotes(tIdx); tr.midiCh = nc; });
          seq.saveTrackConfigs();
        }
        snprintf(vBuf, sizeof(vBuf), "MIDI Ch %d", tr.midiCh);
        showPopup(title, vBuf);
        padsDirty = true;
        break;
      }
      case 2:
        if (isSamBus(tr.bus) && tr.midiCh == 10) {
          setDrumKit(tr, val, isRel);
        } else {
          tr.program = turn7(tr.program, val, isRel);
          voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, trackPatchName(tIdx));
          showPopup(title, vBuf);
        }
        seq.saveTrackConfigs();
        padsDirty = true;
        break;
      case 3:
        if (isSamBus(tr.bus) && tr.midiCh == 10) {
          tr.bank = 0;
          showPopup(title, "Drum Bank Fixed");
        } else {
          tr.bank = static_cast<uint8_t>(turnIdx(tr.bank, val, isRel, 0, 127));
          voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
          showPopup(title, vBuf);
          seq.saveTrackConfigs();
        }
        break;
      case 4:
        tr.transposeFollow = isRel ? (val > 0) : (val >= 64);
        seq.saveTrackConfigs();
        showPopup("Transpose Flw", tr.transposeFollow ? "ON" : "OFF");
        break;
      case 5:
        tr.scaleLock = isRel ? (val > 0) : (val >= 64);
        seq.saveTrackConfigs();
        showPopup("Scale Lock", tr.scaleLock ? "ON" : "OFF");
        break;
      case 6: // Default note for new steps
        tr.defaultNote = static_cast<uint8_t>(turnIdx(tr.defaultNote, val, isRel, 24, 96));
        mc::music::formatNote(tr.defaultNote, vBuf, sizeof(vBuf));
        showParamBar("Default Note", vBuf, tr.defaultNote, 24, 96);
        break;
      default: break;
    }
    statDirty = true;
  }

  void applyStepsEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    char vBuf[24];
    switch (enc) {
      case 0: {
        int bpm = isRel ? static_cast<int>(seq.bpm()) + val : (40 + (val * 200) / 127);
        seq.setBpm(static_cast<uint16_t>(constrain(bpm, 40, 240)));
        snprintf(vBuf, sizeof(vBuf), "%u BPM", seq.bpm());
        showParamBar("Tempo", vBuf, seq.bpm(), 40, 240);
        statDirty = true;
        break;
      }
      case 1:
        seq.setGlobalSwing(static_cast<uint8_t>(turnIdx(seq.globalSwing(), val, isRel, 50, 75)));
        snprintf(vBuf, sizeof(vBuf), "%d%%", seq.globalSwing());
        showParamBar("Global Swing", vBuf, seq.globalSwing(), 50, 75);
        break;
      case 2:
        tr.length = static_cast<uint8_t>(turnIdx(tr.length, val, isRel, 1, 32));
        snprintf(vBuf, sizeof(vBuf), "%d st", tr.length);
        showParamBar("Track Length", vBuf, tr.length, 1, 32);
        padsDirty = statDirty = true;
        break;
      case 3:
        tr.clockDivIdx = static_cast<uint8_t>(turnIdx(tr.clockDivIdx, val, isRel, 0, 5));
        showPopup("Clock Div", Sequencer::DIV_NAMES[tr.clockDivIdx]);
        statDirty = true;
        break;
      case 4:
        tr.swing = static_cast<uint8_t>(turnIdx(tr.swing, val, isRel, 50, 75));
        snprintf(vBuf, sizeof(vBuf), "%d%%", tr.swing);
        showParamBar("Track Swing", vBuf, tr.swing, 50, 75);
        break;
      case 5:
        seq.rotatePattern(activeTrack, val > 0 ? 1 : -1);
        showPopup("Pattern Rotate", val > 0 ? "Right >>" : "<< Left");
        padsDirty = true;
        break;
      case 6:
        tr.defaultGate = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.defaultGate) + val * 5, 5, 100)
                                                    : constrain(5 + (val * 95) / 127, 5, 100));
        snprintf(vBuf, sizeof(vBuf), "%d%%", tr.defaultGate);
        showParamBar("Default Gate", vBuf, tr.defaultGate, 5, 100);
        break;
      case 7:
        tr.probBias = static_cast<int8_t>(isRel ? constrain(static_cast<int>(tr.probBias) + val * 2, -50, 50)
                                                : constrain(((val - 64) * 50) / 64, -50, 50));
        snprintf(vBuf, sizeof(vBuf), "%+d%%", static_cast<int>(tr.probBias));
        showParamBar("Prob Bias", vBuf, tr.probBias, -50, 50, true);
        break;
    }
  }

  // Euclid encoders: 1 = lane (both views). Lane steps view (or a held lane): the lane's own
  // Steps/Pulses/Rotation/Vel/Gate/Prob/Arp. All-lanes view: global probability, accent, defaults.
  void applyEuclidEncoder(uint8_t enc, int val, bool isRel) {
    char vBuf[24];
    uint8_t li = euclidLaneIdx();
    if (enc == 0) {
      selectEuclidLane(static_cast<uint8_t>(turnIdx(li, val, isRel, 0, euclidLaneCount() - 1)));
      return;
    }
    auto pct = [&](uint8_t cur, int lo, int hi) {
      return static_cast<uint8_t>(isRel ? constrain(static_cast<int>(cur) + val * 5, lo, hi)
                                        : constrain(lo + (val * (hi - lo)) / 127, lo, hi));
    };
    auto vel = [&](uint8_t cur, int lo, int hi) {
      return static_cast<uint8_t>(isRel ? constrain(static_cast<int>(cur) + val * 2, lo, hi) : constrain(val, lo, hi));
    };
    mc::seq::EuclidGlobals& g = seq.euclidGlobals();

    if (euLanesView && heldPad < 0) {
      switch (enc) {
        case 1: g.prob = pct(g.prob, 0, 100); snprintf(vBuf, sizeof(vBuf), "%d%%", g.prob); showParamBar("Euclid Prob", vBuf, g.prob, 0, 100); break;
        case 2: g.accent = vel(g.accent, 0, 60); snprintf(vBuf, sizeof(vBuf), "+%d", g.accent); showParamBar("Accent", vBuf, g.accent, 0, 60); break;
        case 3: g.defSteps = static_cast<uint8_t>(turnIdx(g.defSteps, val, isRel, 1, 32)); snprintf(vBuf, sizeof(vBuf), "%d st", g.defSteps); showParamBar("New Lane Steps", vBuf, g.defSteps, 1, 32); break;
        case 4: g.defVel = vel(g.defVel, 1, 127); snprintf(vBuf, sizeof(vBuf), "%d", g.defVel); showParamBar("New Lane Vel", vBuf, g.defVel, 1, 127); break;
        case 5: g.defGate = pct(g.defGate, 5, 100); snprintf(vBuf, sizeof(vBuf), "%d%%", g.defGate); showParamBar("New Lane Gate", vBuf, g.defGate, 5, 100); break;
        case 6: g.defProb = pct(g.defProb, 0, 100); snprintf(vBuf, sizeof(vBuf), "%d%%", g.defProb); showParamBar("New Lane Prob", vBuf, g.defProb, 0, 100); break;
        case 7:
          g.defRate = static_cast<uint8_t>(turnIdx(g.defRate, val, isRel, 0, mc::seq::RATE_COUNT - 1));
          showPopup("New Lane Rate", mc::seq::RATE_NAMES[g.defRate]);
          break;
        default: return;
      }
      statDirty = lcdDirty = true;
      return;
    }

    if (euLanesView) heldPadUsedAsMod = true; // held lane + encoder = edit that lane
    mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, li);
    l.touch(g);
    char title[24];
    snprintf(title, sizeof(title), "L%d ", li + 1);
    size_t tl = strlen(title);
    if (funcHeld && enc == 1) { // Func + Steps knob = step rate (how long one lane step is)
      funcComboUsed = true;
      l.rate = static_cast<uint8_t>(turnIdx(l.rate, val, isRel, 0, mc::seq::RATE_COUNT - 1));
      snprintf(title + tl, sizeof(title) - tl, "Rate");
      showPopup(title, mc::seq::RATE_NAMES[l.rate]);
      padsDirty = statDirty = lcdDirty = true;
      return;
    }
    switch (enc) {
      case 1:
        l.steps = static_cast<uint8_t>(turnIdx(l.steps, val, isRel, 1, 32));
        if (l.pulses > l.steps) l.pulses = l.steps;
        l.rotation %= l.steps;
        l.flips &= mc::seq::stepsMask(l.steps);
        snprintf(vBuf, sizeof(vBuf), "%d st", l.steps);
        snprintf(title + tl, sizeof(title) - tl, "Steps");
        showParamBar(title, vBuf, l.steps, 1, 32);
        break;
      case 2:
        l.pulses = static_cast<uint8_t>(turnIdx(l.pulses, val, isRel, 0, l.len()));
        snprintf(vBuf, sizeof(vBuf), "%d / %d", l.pulses, l.len());
        snprintf(title + tl, sizeof(title) - tl, "Pulses");
        showParamBar(title, vBuf, l.pulses, 0, l.len());
        break;
      case 3: {
        int n = l.len();
        l.rotation = static_cast<uint8_t>(isRel ? ((l.rotation + (val > 0 ? 1 : -1)) % n + n) % n : (val * n) / 128);
        snprintf(vBuf, sizeof(vBuf), "%d", l.rotation);
        snprintf(title + tl, sizeof(title) - tl, "Rotate");
        showParamBar(title, vBuf, l.rotation, 0, max(1, n - 1));
        break;
      }
      case 4: {
        bool drums = isDrumSeqTrack();
        int maxG = drums ? 400 : 800;
        int g = l.gate;
        if (!isRel) g = 5 + (val * (maxG - 5)) / 127;
        else if (val > 0) g += (g < 100) ? 5 : (drums ? 100 : 50);
        else g -= (g <= 100) ? 5 : (drums ? 100 : 50);
        l.gate = static_cast<uint16_t>(constrain(g, 5, maxG));
        formatEuclidGate(l, vBuf, sizeof(vBuf));
        snprintf(title + tl, sizeof(title) - tl, drums && l.gate > 100 ? "Ratchet" : (l.gate > 100 ? "Tie" : "Gate"));
        showParamBar(title, vBuf, l.gate, 5, maxG);
        break;
      }
      case 5:
        l.prob = pct(l.prob, 0, 100);
        snprintf(vBuf, sizeof(vBuf), "%d%%", l.prob);
        snprintf(title + tl, sizeof(title) - tl, "Prob");
        showParamBar(title, vBuf, l.prob, 0, 100);
        break;
      case 6: {
        l.mutate = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(l.mutate) + val, 0, 100) : (val * 100) / 127);
        if (l.mutate == 0) l.mutateCycle(mutateRng); // snap back to the edited settings
        static const char* const TIERS[5] = {"constant", "rotation", "rot+prob", "rot+prob+puls", "all+steps"};
        int tier = l.mutate == 0 ? 0 : l.mutate < mc::seq::EuclidLane::MUT_PROB ? 1 : l.mutate < mc::seq::EuclidLane::MUT_PULSES ? 2
                 : l.mutate < mc::seq::EuclidLane::MUT_STEPS ? 3 : 4;
        snprintf(vBuf, sizeof(vBuf), "%d %s", l.mutate, TIERS[tier]);
        snprintf(title + tl, sizeof(title) - tl, "Mutate");
        showParamBar(title, vBuf, l.mutate, 0, 100);
        break;
      }
      case 7:
        if (isDrumSeqTrack()) {
          l.vel = vel(l.vel, 1, 127);
          snprintf(vBuf, sizeof(vBuf), "%d", l.vel);
          snprintf(title + tl, sizeof(title) - tl, "Velocity");
          showParamBar(title, vBuf, l.vel, 1, 127);
          break;
        }
        l.arp = static_cast<mc::seq::Arp>(turnIdx(static_cast<int>(l.arp), val, isRel, 0, static_cast<int>(mc::seq::Arp::COUNT) - 1));
        snprintf(title + tl, sizeof(title) - tl, "Play");
        showPopup(title, mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]);
        break;
      default: return;
    }
    padsDirty = statDirty = lcdDirty = true;
  }

  void formatEuclidGate(const mc::seq::EuclidLane& l, char* buf, size_t len) const {
    mc::seq::formatGate(l, isDrumSeqTrack(), buf, len);
  }

  void applyCellsEncoder(uint8_t enc, int val, bool isRel) {
    if (!cellsLoaded()) {
      showPopup("Cells", "No piece loaded");
      return;
    }
    auto s = cellsStatus();
    char vBuf[24];
    if (enc == 0) { // Bar: scrub the playhead bar by bar (phase-aligned)
      int bars = max<int>(1, static_cast<int>(s.totalBars));
      int dst = isRel ? (static_cast<int>(s.currentBar) + (val > 0 ? 1 : -1) + bars) % bars : (val * bars) / 128;
      cellsPlayer->cueToBar(static_cast<uint32_t>(dst));
      if (cellsLoopBars) cellsPlayer->setLoopWindow(static_cast<uint32_t>(dst), cellsLoopBars);
      barPage = static_cast<uint8_t>(dst / 8);
      snprintf(vBuf, sizeof(vBuf), "%d / %d", dst + 1, bars);
      showParamBar("Cells Bar", vBuf, dst, 0, bars - 1);
    } else if (enc == 1) { // Loop window from the current bar: Off, 1, 2, 4, 8 bars
      static const uint8_t LENS[5] = {0, 1, 2, 4, 8};
      int i = 0;
      while (i < 4 && LENS[i] != cellsLoopBars) ++i;
      i = turnIdx(i, val, isRel, 0, 4);
      cellsLoopBars = LENS[i];
      cellsPlayer->setLoopWindow(s.currentBar, cellsLoopBars);
      if (cellsLoopBars) snprintf(vBuf, sizeof(vBuf), "%u bars", cellsLoopBars);
      else snprintf(vBuf, sizeof(vBuf), "OFF");
      showPopup("Cells Loop", vBuf);
    }
    padsDirty = statDirty = lcdDirty = true;
  }

  void applyGlobalEncoder(uint8_t enc, int val, bool isRel) {
    char vBuf[16];
    switch (enc) {
      case 0: {
        int sc = turnIdx(static_cast<int>(transpose.scale), val, isRel, 0, static_cast<int>(mc::ScaleType::Count) - 1);
        transpose.scale = static_cast<mc::ScaleType>(sc);
        showPopup("Scale", mc::music::SCALE_NAMES[sc]);
        break;
      }
      case 1:
        transpose.rootNote = static_cast<uint8_t>(turnIdx(transpose.rootNote, val, isRel, 24, 72));
        mc::music::formatNote(transpose.rootNote, vBuf, sizeof(vBuf));
        showParamBar("Transpose Root", vBuf, transpose.rootNote, 24, 72);
        break;
      case 2: {
        int q = turnIdx(static_cast<int>(transpose.quantize), val, isRel, 0, static_cast<int>(mc::QuantizeMode::Count) - 1);
        transpose.quantize = static_cast<mc::QuantizeMode>(q);
        showPopup("Transpose Quant", mc::music::QUANT_NAMES[q]);
        break;
      }
      default: return;
    }
    transpose.save();
    statDirty = true;
  }

  void applyStepPLockEncoder(uint8_t stepIdx, uint8_t enc, int val, bool isRel) {
    char title[24] = "";
    char vBuf[24] = "";
    bool hasBar = false, bipolar = false;
    int barVal = 0, barMin = 0, barMax = 127;
    seq.withLock([&]() {
      Track& tr = seq.track(activeTrack);
      Step& st = tr.steps[stepIdx & 0x1F];
      if (!st.active) {
        st.active = true;
        if (stepIdx >= tr.length) tr.length = (stepIdx >= 16) ? 32 : static_cast<uint8_t>(stepIdx + 1);
        if (st.headNote < 0) {
          uint8_t defN = isDrumSeqTrack() ? selectedDrumNote() : tr.defaultNote;
          seq.addStepNote(activeTrack, stepIdx, defN, st.vel);
        }
      }
      auto lock7 = [&](uint8_t& field, const char* name) {
        int cur = (field == 0xFF) ? -1 : static_cast<int>(field);
        int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
        field = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
        snprintf(title, sizeof(title), "S%02d %s", stepIdx + 1, name);
        if (field == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
        else { snprintf(vBuf, sizeof(vBuf), "%d LCK", field); hasBar = true; barVal = field; }
      };
      switch (enc) {
        case 0: // Pitch offset (-24..+24)
          st.pitchOff = static_cast<int8_t>(isRel ? constrain(static_cast<int>(st.pitchOff) + (val > 0 ? 1 : -1), -24, 24)
                                                  : constrain(((val - 64) * 24) / 64, -24, 24));
          snprintf(title, sizeof(title), "S%02d PITCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%+d st", static_cast<int>(st.pitchOff));
          hasBar = true; bipolar = true; barVal = st.pitchOff; barMin = -24; barMax = 24;
          break;
        case 1: // Step velocity (1..127)
          st.vel = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.vel) + val * 2, 1, 127) : constrain(val, 1, 127));
          snprintf(title, sizeof(title), "S%02d VEL", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d", st.vel);
          hasBar = true; barVal = st.vel; barMin = 1; barMax = 127;
          break;
        case 2: // Gate 5..100% -> legato -> 2..16 step tie
          if (isRel) {
            if (st.tieSteps > 1) {
              int nxt = static_cast<int>(st.tieSteps) + (val > 0 ? 1 : -1);
              if (nxt <= 1) { st.tieSteps = 1; st.gatePct = 100; }
              else st.tieSteps = static_cast<uint8_t>(constrain(nxt, 2, 16));
            } else if (st.gatePct >= 100 && val > 0) {
              st.tieSteps = 2;
              st.gatePct = 85;
            } else {
              st.gatePct = static_cast<uint8_t>(constrain(static_cast<int>(st.gatePct) + val * 5, 5, 100));
            }
          } else if (val <= 80) {
            st.tieSteps = 1;
            st.gatePct = static_cast<uint8_t>(constrain(5 + (val * 95) / 80, 5, 100));
          } else {
            st.tieSteps = static_cast<uint8_t>(constrain(2 + ((val - 81) * 14) / 46, 2, 16));
            st.gatePct = 85;
          }
          snprintf(title, sizeof(title), "S%02d GATE", stepIdx + 1);
          if (st.tieSteps > 1) { snprintf(vBuf, sizeof(vBuf), "%dst TIE", st.tieSteps); hasBar = true; barVal = st.tieSteps; barMin = 1; barMax = 16; }
          else if (st.gatePct >= 100) { snprintf(vBuf, sizeof(vBuf), "100%% LEG"); hasBar = true; barVal = 100; barMin = 5; barMax = 100; }
          else { snprintf(vBuf, sizeof(vBuf), "%d%%", st.gatePct); hasBar = true; barVal = st.gatePct; barMin = 5; barMax = 100; }
          break;
        case 3: // Probability
          st.prob = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.prob) + val * 5, 0, 100)
                                               : constrain((val * 100) / 127, 0, 100));
          snprintf(title, sizeof(title), "S%02d PROB", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d%%", st.prob);
          hasBar = true; barVal = st.prob; barMin = 0; barMax = 100;
          break;
        case 4: lock7(st.cutLock, "CUT"); break;
        case 5: lock7(st.resLock, "RES"); break;
        case 6: lock7(st.fxLock, "FX"); break;
        case 7: // Ratchet 1x..4x
          st.ratchet = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.ratchet) + (val > 0 ? 1 : -1), 1, 4)
                                                  : constrain(1 + val / 32, 1, 4));
          snprintf(title, sizeof(title), "S%02d RATCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%dx", st.ratchet);
          hasBar = true; barVal = st.ratchet; barMin = 1; barMax = 4;
          break;
      }
    });
    if (title[0]) {
      if (hasBar) showParamBar(title, vBuf, barVal, barMin, barMax, bipolar);
      else showPopup(title, vBuf);
    }
    padsDirty = true;
  }

  // ===========================================================================================
  // Feedback: pad LEDs, button LEDs, OLED
  // ===========================================================================================
  // Repaint pads when channel activity (flashes / meters) or the Cells bar changes.
  void pollLiveFeedback(uint32_t nowMs) {
    Pads p = def().pads;
    if (!contextHeld && (p == Pads::TrackPlay || p == Pads::MixerStrip || p == Pads::FxPerform)) {
      uint32_t sig = 0;
      for (uint8_t t = 0; t < 8; ++t) sig |= static_cast<uint32_t>(trackActivity(t, nowMs) >> 4) << (t * 3);
      if (sig != activitySig) {
        activitySig = sig;
        padsDirty = true;
      }
    }
    if (!contextHeld && p == Pads::Euclid && euLanesView) {
      uint32_t sig = 0;
      for (uint8_t li = 0; li < euclidLaneCount(); ++li) sig |= static_cast<uint32_t>(euclidLaneActivity(li, nowMs) >> 5) << (li * 2);
      if (sig != activitySig) {
        activitySig = sig;
        padsDirty = true;
      }
    }
    if (p == Pads::CellsCue && cellsLoaded()) {
      uint32_t bar = cellsStatus().currentBar;
      if (bar != cellsBarSig) {
        cellsBarSig = bar;
        padsDirty = lcdDirty = true;
      }
    }
  }

  void sendSurfaceLeds(uint32_t nowMs) {
    sendButtonLeds();
    ux::Rgb px[16];
    for (auto& c : px) c = ux::OFF;
    if (contextHeld) {
      renderContext(px, nowMs);
    } else {
      switch (def().pads) {
        case Pads::TrackPlay:   renderTrackPlay(px, nowMs); break;
        case Pads::MixerStrip:  renderMixer(px, nowMs); break;
        case Pads::FxPerform:   renderFx(px, nowMs); break;
        case Pads::TrackPick:   renderTrackPick(px, nowMs); break;
        case Pads::Steps:       renderSteps(px); break;
        case Pads::Euclid:      euLanesView ? renderEuclidLanes(px, nowMs) : renderEuclidSteps(px); break;
        case Pads::CellsCue:    renderCells(px); break;
        case Pads::GlobalTools: renderGlobal(px); break;
      }
    }
    for (uint8_t i = 0; i < 16; ++i) lk.setPadRgb(i, px[i].r, px[i].g, px[i].b);
    lk.commitPads();
  }

  // Top row "channel" pads: group color, bright when selected, flashing on note activity.
  void renderTrackRow(ux::Rgb* row, uint32_t nowMs, uint8_t selectedMask) {
    for (uint8_t t = 0; t < 8; ++t) {
      bool sel = (selectedMask >> t) & 1U;
      row[t] = ux::channelPad(trackColor(t), sel, trackActivity(t, nowMs));
      if (seq.isTrackEffectivelyMuted(t) && !sel) row[t] = ux::scaled(ux::RED, 30);
    }
  }

  void renderTrackPlay(ux::Rgb* px, uint32_t nowMs) {
    renderTrackRow(px, nowMs, static_cast<uint8_t>(1U << activeTrack));
    if (funcHeld && funcCopySourceTrack >= 0) px[funcCopySourceTrack] = {0x7F, 0x70, 0x00};
    px[ux::pad::SUSTAIN]   = padSustainVoice.ch ? ux::Rgb{0x30, 0x60, 0x7F} : ux::Rgb{0x06, 0x0C, 0x14};
    px[ux::pad::TRANSPOSE] = transpose.armed ? ux::Rgb{0x7F, 0x00, 0x7F} : ux::Rgb{0x14, 0x00, 0x18};
  }

  void renderMixer(ux::Rgb* px, uint32_t nowMs) {
    bool isL6 = showsL6();
    for (uint8_t i = 0; i < 8; ++i) {
      uint8_t lvl = isL6 ? l6.strip(i).level : seq.track(i).volume;
      ux::Rgb base = isL6 ? ux::Rgb{0x7F, 0x00, 0x7F} : trackColor(i);
      px[i] = (heldPad == i) ? ux::WHITE : ux::scaled(base, static_cast<uint8_t>(10 + (lvl * 117) / 127));

      bool muted = isL6 ? l6.effectiveMuted(i) : seq.isTrackEffectivelyMuted(i);
      bool solo  = isL6 ? l6.strip(i).solo : seq.track(i).solo;
      if (solo) px[8 + i] = ux::YELLOW;
      else if (muted) px[8 + i] = ux::scaled(ux::RED, 90);
      else px[8 + i] = isL6 ? ux::Rgb{0x08, 0x28, 0x08} : ux::channelPad(trackColor(i), false, trackActivity(i, nowMs));
    }
  }

  void renderFx(ux::Rgb* px, uint32_t nowMs) {
    for (uint8_t t = 0; t < 8; ++t) {
      bool target = (fxTargets >> t) & 1U;
      px[t] = target ? ux::channelPad(trackColor(t), true, trackActivity(t, nowMs)) : ux::scaled(trackColor(t), 8);
    }
    static constexpr ux::Rgb FX_COL[ux::pad::FX_COUNT] = {
      {0x30, 0x00, 0x7F}, {0x00, 0x50, 0x7F}, {0x7F, 0x30, 0x00}, {0x60, 0x7F, 0x00},
      {0x00, 0x7F, 0x30}, {0x00, 0x7F, 0x60}, {0x30, 0x7F, 0x7F}, {0x7F, 0x00, 0x00},
    };
    for (uint8_t fx = 0; fx < ux::pad::FX_COUNT; ++fx) {
      px[8 + fx] = ((fxOn >> fx) & 1U) ? FX_COL[fx] : ux::scaled(FX_COL[fx], 18);
    }
  }

  void renderTrackPick(ux::Rgb* px, uint32_t nowMs) {
    renderTrackRow(px, nowMs, static_cast<uint8_t>(1U << activeTrack));
    if (heldPad >= 0 && heldPad < 8) px[heldPad] = ux::WHITE;
  }

  // Steps (drum lanes aware): ties, locks, playhead, copy source
  void renderSteps(ux::Rgb* px) {
    const Track& tr = seq.track(activeTrack);
    bool lane = showsNoteLane();
    uint8_t ln = laneNote();
    uint8_t len = tr.length;
    ux::Rgb base = lane ? ux::drumLaneColor(selectedDrumPad) : trackColor(activeTrack);
    for (uint8_t i = 0; i < 16; ++i) {
      uint8_t s = stepIndex(i);
      bool inLen = (s < len);
      bool active = inLen && tr.steps[s].active;
      bool locked = active && tr.steps[s].hasLocks();
      ux::Rgb c = inLen ? ux::FAINT : ux::OFF;
      if (heldPad == i) c = ux::WHITE;
      else if (funcHeld && funcCopySourceStep == static_cast<int8_t>(s)) c = {0x7F, 0x70, 0x00};
      else if (seq.isPlaying() && tr.curStep == s) c = {0x70, 0x70, 0x70};
      else if (lane) {
        bool hit = inLen && seq.stepHasNote(activeTrack, s, ln);
        if (hit) c = locked ? ux::Rgb{0x7F, 0x48, 0x00} : base;
        else if (active) c = ux::scaled(trackColor(activeTrack), 20); // other notes on this step (groove ghost)
      } else if (locked) c = ux::AMBER;
      else if (active) c = base;
      else if (inLen && seq.isStepInTieTail(activeTrack, s)) c = ux::TEAL;
      px[i] = c;
    }
  }

  // Drum lanes are shaded by kind (kick, snare, toms, hats, cymbals, percussion); melodic = track color.
  ux::Rgb euclidLaneColor(uint8_t lane) const {
    return isDrumSeqTrack() ? ux::drumLaneColor(lane) : trackColor(activeTrack);
  }

  uint8_t euclidLaneActivity(uint8_t lane, uint32_t nowMs) const {
    uint32_t t = seq.euclidLaneHitMs(activeTrack, lane);
    return t ? ux::activityLevel(110, nowMs - t) : 0;
  }

  // Euclid lane steps: hits in the track color (manual flips cyan, removed hits dim red),
  // first hit accented, playhead white; a muted lane is drawn in red.
  void renderEuclidSteps(ux::Rgb* px) {
    uint8_t li = euclidLaneIdx();
    mc::seq::EuclidLane l = seq.euclidLane(activeTrack, li);
    l.touch(seq.euclidGlobals());
    ux::Rgb base = l.muted ? ux::RED : euclidLaneColor(li);
    uint32_t hits = l.hits();
    uint8_t pos = seq.euclidLanePos(activeTrack, li);
    for (uint8_t i = 0; i < 16; ++i) {
      uint8_t s = stepIndex(i);
      if (s >= l.curLen()) { px[i] = ux::OFF; continue; }
      bool hit = (hits >> s) & 1U;
      bool flipped = (l.flips >> s) & 1U;
      ux::Rgb c = ux::dimmed(base);
      if (hit) c = flipped ? ux::Rgb{0x00, 0x60, 0x70} : (l.isFirstHit(s) ? base : ux::scaled(base, 60));
      else if (flipped) c = ux::scaled(ux::RED, 25);
      if (seq.isPlaying() && pos == s) c = hit ? ux::WHITE : ux::Rgb{0x30, 0x30, 0x30};
      px[i] = c;
    }
  }

  // All lanes: brightness = lane in use, flash = lane fires, white = selected, red = muted.
  // Drums: 16 lanes on 16 pads (pad i = drum pad i). Melodic: top = 8 lanes, bottom = lane mutes.
  void renderEuclidLanes(ux::Rgb* px, uint32_t nowMs) {
    bool drums = isDrumSeqTrack();
    uint8_t count = euclidLaneCount();
    uint8_t sel = euclidLaneIdx();
    for (uint8_t li = 0; li < count; ++li) {
      const mc::seq::EuclidLane& l = seq.euclidLane(activeTrack, li);
      ux::Rgb base = euclidLaneColor(li);
      bool live = l.used && l.hits() != 0 && (drums || l.noteCount > 0);
      bool isSel = (li == sel);
      ux::Rgb c = live ? ux::channelPad(base, isSel, euclidLaneActivity(li, nowMs))
                       : (isSel ? ux::scaled(base, 40) : ux::dimmed(base));
      if (l.muted) c = ux::scaled(ux::RED, isSel ? 110 : (live ? 60 : 20));
      if (heldPad == static_cast<int8_t>(li)) c = ux::WHITE;
      px[li] = c;
      if (!drums) px[8 + li] = l.muted ? ux::scaled(ux::RED, 90) : (live ? ux::Rgb{0x00, 0x30, 0x08} : ux::dimmed(ux::Rgb{0x00, 0x30, 0x08}));
    }
  }

  void renderCells(ux::Rgb* px) {
    if (!cellsLoaded()) return;
    auto s = cellsStatus();
    px[ux::pad::CELLS_MUTE]   = s.muted ? ux::scaled(ux::RED, 100) : ux::Rgb{0x45, 0x00, 0x75};
    px[ux::pad::CELLS_FOLLOW] = s.transposeFollow ? ux::Rgb{0x65, 0x00, 0x55} : ux::Rgb{0x18, 0x18, 0x20};
    bool win = cellsPlayer->isLoopWindowActive();
    uint32_t winBar = cellsPlayer->loopWindowStartBar();
    for (uint8_t i = 0; i < 8; ++i) {
      uint32_t bar = static_cast<uint32_t>(barPage) * 8U + i;
      if (bar >= s.totalBars) continue;
      if (bar == s.currentBar) px[8 + i] = ux::WHITE;
      else if (win && bar >= winBar && bar < winBar + max<uint32_t>(1, cellsLoopBars)) px[8 + i] = ux::YELLOW;
      else px[8 + i] = {0x18, 0x00, 0x30};
    }
  }

  void renderGlobal(ux::Rgb* px) {
    px[ux::pad::GLOBAL_WIFI]       = {0x00, 0x25, 0x78};
    px[ux::pad::GLOBAL_PANIC]      = {0x68, 0x00, 0x00};
    px[ux::pad::GLOBAL_BASS_SPLIT] = transpose.bassFollowSplit ? ux::Rgb{0x7F, 0x00, 0x20} : ux::Rgb{0x18, 0x00, 0x06};
  }

  void renderContext(ux::Rgb* px, uint32_t nowMs) {
    switch (def().context) {
      case ux::Context::MixerTools:
        px[ux::pad::TOOL_UNMUTE_ALL] = {0x00, 0x50, 0x10};
        px[ux::pad::TOOL_UNSOLO_ALL] = ux::YELLOW;
        break;
      case ux::Context::StepTools:
        renderTrackRow(px, nowMs, static_cast<uint8_t>(1U << activeTrack));
        if (funcHeld) for (uint8_t t = 0; t < 8; ++t) px[t] = ux::scaled(ux::RED, 70); // Func + track = clear
        if (contextShowsLanes()) {
          for (uint8_t c = 0; c < 8; ++c) {
            uint8_t lane = lanePadToDrum(c);
            bool used = seq.trackHasNote(activeTrack, mc::gm::DRUM_PAD_NOTES[lane]);
            ux::Rgb dc = ux::drumLaneColor(lane);
            if (lane == selectedDrumPad) px[8 + c] = ux::WHITE;
            else px[8 + c] = used ? dc : ux::dimmed(dc);
          }
        } else {
          px[8]  = {0x00, 0x40, 0x60}; // duplicate page
          px[9]  = {0x20, 0x20, 0x40}; // rotate left
          px[10] = {0x20, 0x20, 0x40}; // rotate right
        }
        break;
      case ux::Context::CellsTools:
        px[ux::pad::TOOL_CUE_RESET] = {0x45, 0x00, 0x75};
        break;
      case ux::Context::EuclidView: break;
      case ux::Context::None: break;
    }
  }

  // Button LEDs light only in directions / layers that exist for the current bank.
  void sendButtonLeds() {
    lk.setButtonLed(0, 0xB0, lk4::BTN_PLAY, seq.isPlaying() ? 21 : 23);
    lk.setButtonLed(1, seq.isRecording() ? 0xB2 : 0xB0, lk4::BTN_RECORD, seq.isRecording() ? 5 : 7);
    bool hasCtx = def().context != ux::Context::None;
    bool ctxLit = contextHeld || (ux::isViewToggle(def().context) && euLanesView);
    lk.setButtonLed(2, 0xB0, lk4::BTN_SCENE_GT, ctxLit ? 3 : (hasCtx ? 1 : 0));
    lk.setButtonLed(3, 0xB0, lk4::BTN_FUNC, shiftHeld ? 5 : (funcHeld ? 13 : 1));

    bool encUp = shiftHeld ? (mode != Mode::Tracks) : (activeBankIndex() > 0);
    bool encDn = shiftHeld ? (mode != Mode::Global) : (activeBankIndex() + 1 < ux::bankCount(mode));
    lk.setButtonLed(4, 0xB0, lk4::BTN_ENC_UP,   encUp ? 3 : 0);
    lk.setButtonLed(5, 0xB0, lk4::BTN_ENC_DOWN, encDn ? 3 : 0);

    bool padUp = false, padDn = false;
    if (shiftHeld) {
      padUp = activeTrack > 0;
      padDn = activeTrack < 7;
    } else if (contextHeld && contextShowsLanes()) {
      padUp = (lanePage == 0);
      padDn = (lanePage == 1);
    } else {
      switch (def().padPage) {
        case ux::PadPage::Preset:   padUp = padDn = true; break;
        case ux::PadPage::StepPage:
          if (def().pads == Pads::Euclid && euLanesView) break;
          padUp = stepPage > 0; padDn = stepPage < 1; break;
        case ux::PadPage::BarPage:  padUp = barPage > 0; padDn = (barPage + 1U) * 8U < cellsStatus().totalBars; break;
        case ux::PadPage::None: break;
      }
    }
    lk.setButtonLed(6, 0xB0, lk4::BTN_PAD_UP,   padUp ? 3 : 0);
    lk.setButtonLed(7, 0xB0, lk4::BTN_PAD_DOWN, padDn ? 3 : 0);
    lk.commitButtons();
  }

  // Stationary OLED: line 0 = bank tag + track · line 1 = what the pads show · line 2 = status
  void sendStationaryOled() {
    char line0[24], line1[24], line2[24], trStr[8];
    const Track& tr = seq.track(activeTrack);
    transpose.formatShort(trStr, sizeof(trStr));
    snprintf(line0, sizeof(line0), "%s T%d:%s", def().tag, activeTrack + 1, tr.label);
    switch (def().pads) {
      case Pads::Euclid: {
        char name[20];
        uint8_t li = euclidLaneIdx();
        euclidLaneName(li, name, sizeof(name));
        mc::seq::EuclidLane l = seq.euclidLane(activeTrack, li);
        l.touch(seq.euclidGlobals());
        if (euLanesView) snprintf(line1, sizeof(line1), "All Lanes > %.10s", name);
        else snprintf(line1, sizeof(line1), "%.10s E%d/%d R%d", name, l.pulses, l.len(), l.rotation % l.len());
        snprintf(line2, sizeof(line2), "%uB %s GP%d%% %s", seq.bpm(), mc::seq::RATE_NAMES[l.rate % mc::seq::RATE_COUNT], seq.euclidGlobals().prob,
                 l.muted ? "MUTE" : (isDrumSeqTrack() ? "" : mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]));
        break;
      }
      case Pads::Steps: {
        const char* pg = (stepPage == 0) ? "1-16" : "17-32";
        if (showsNoteLane()) {
          snprintf(line1, sizeof(line1), "%.14s %s", selectedDrumName(), pg);
        } else {
          snprintf(line1, sizeof(line1), "Steps %s L%d", pg, tr.length);
        }
        snprintf(line2, sizeof(line2), "%uB %s Key:%s", seq.bpm(), Sequencer::DIV_NAMES[tr.clockDivIdx % 6], trStr);
        break;
      }
      case Pads::CellsCue: {
        auto s = cellsStatus();
        snprintf(line1, sizeof(line1), "%.16s", s.loaded ? s.name : "No Cells piece");
        snprintf(line2, sizeof(line2), "Bar %lu/%lu %s", static_cast<unsigned long>(s.currentBar + 1),
                 static_cast<unsigned long>(s.totalBars), s.muted ? "MUTED" : "");
        break;
      }
      case Pads::MixerStrip:
        if (showsL6()) {
          snprintf(line1, sizeof(line1), "L6max CH%d (Bus B)", lastL6Idx + 1);
          snprintf(line2, sizeof(line2), "Lvl:%d  %u BPM", l6.strip(lastL6Idx).level, seq.bpm());
          break;
        }
        // fallthrough
      default:
        snprintf(line1, sizeof(line1), "%03d %.14s", tr.program, trackPatchName(activeTrack));
        snprintf(line2, sizeof(line2), "%uB Key:%s %s", seq.bpm(), trStr,
                 mc::music::SCALE_NAMES[static_cast<uint8_t>(transpose.scale)]);
        break;
    }
    lk.showStationaryOled3(line0, line1, line2);
  }

  void sendPopupOled() {
    if (popupKind == PopupKind::Grid2x4) {
      lk.showPopupGrid2x4(lastLabel, popupGrid);
    } else {
      char hdr[24];
      snprintf(hdr, sizeof(hdr), "T%d:%s  %s", activeTrack + 1, seq.track(activeTrack).label, def().tag);
      lk.showPopupOled3(hdr, lastLabel, popupSub[0] ? popupSub : lastValue);
    }
  }
};
