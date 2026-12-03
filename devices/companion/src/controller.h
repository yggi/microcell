#pragma once
#include <Arduino.h>
#include <cstring>
#include <microcell/event_loop.h>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include "devices/launchkey_mk4_card.h"
#include "gm_names.h"
#include "midi_router.h"
#include "sequencer.h"
#include "ui/tft_widgets.h"

class SynthController : public Lk4Handler {
public:
  enum class Workspace : uint8_t { TrackMix = 0, Sequencer = 1, Euclidean = 2, DrumPads = 3 };
  enum class EncMode   : uint8_t { Plugin = 0, Mixer = 1, Sends = 2, Transport = 3 };

  SynthController(MidiRouter& r, Sequencer& s, LaunchkeyMk4Card& lkCard)
      : router(r), seq(s), synth(r.sam()), l6(r.l6()), transpose(s.transposer()), lk(lkCard) {}

  void attachCells(mc::EventLoopPlayer* playerPtr, mc::ParamRegistry* paramsPtr) {
    cellsPlayer = playerPtr;
    paramReg = paramsPtr;
  }

  bool cellsLoaded() const { return cellsPlayer && cellsPlayer->isLoaded(); }
  bool cellsMuted() const { return cellsPlayer && cellsPlayer->isMuted(); }
  const char* cellsPieceName() const { return cellsPlayer ? cellsPlayer->pieceName() : ""; }

  // --- Lk4Handler Semantic Callbacks ---
  void onLk4Connected() override {
    shiftHeld = false;
    funcHeld = false;
    funcComboUsed = false;
    funcCopySourceStep = -1;
    sceneHeld = false;
    sceneComboUsed = false;
    heldPad = -1;
    heldPadUsedAsMod = false;
    inCustomEncMode = false;
    encMapOverlayUntilMs = 0;
    showPopup("DAW Connected", seq.track(activeTrack).label);
    padsDirty = statDirty = popupDirty = lcdDirty = true;
  }

  void onLk4Disconnected() override {
    shiftHeld = false;
    funcHeld = false;
    funcCopySourceStep = -1;
    sceneHeld = false;
    heldPad = -1;
    heldPadUsedAsMod = false;
    encMapOverlayUntilMs = 0;
    releaseAllLiveNotes();
    snprintf(lastLabel, sizeof(lastLabel), "Waiting USB...");
    snprintf(lastValue, sizeof(lastValue), "Plug Launchkey");
    lastHasBar = false;
    lcdDirty = true;
  }

  void onLk4Activity(uint32_t nowMs) override { router.markUsbActivity(nowMs); }

  void onLk4KeybedMsg(const mc::MidiMsg& ev) override { handleKeybedPort(ev, ev.type()); }

  void onLk4Shift(bool held) override {
    if (held != shiftHeld) {
      shiftHeld = held;
      if (held && workspace == Workspace::Sequencer && isDrumSeqTrack()) {
        showPopup("PICK DRUM LANE", gm::DRUM_PAD_NAMES[selectedDrumPad]);
      }
      padsDirty = true;
    }
  }

  void onLk4EncModeReport(uint8_t hwMode) override { handleLaunchkeyEncModeReport(hwMode); }

  void onLk4PadPress(uint8_t padIdx, uint8_t vel) override { handleDawPadPress(padIdx, vel); }

  void onLk4PadRelease(uint8_t padIdx) override { handleDawPadRelease(padIdx); }

  void onLk4Encoder(uint8_t encIdx, int val, bool isRel) override { dispatchEncoder(encIdx, val, isRel); }

  void onLk4DawButton(uint8_t cc, bool pressed) override { handleDawButton(cc, pressed); }

  void cycleWorkspace() {
    workspace = static_cast<Workspace>((static_cast<uint8_t>(workspace) + 1) % 4);
    heldPad = -1;
    heldPadUsedAsMod = false;
    encMapOverlayUntilMs = 0;
    showPopup("Workspace", workspaceLongName());
    padsDirty = statDirty = lcdDirty = true;
  }

  // AtomS3R BtnA click: cleanly toggles Bank 1/2 <-> 2/2 within the active Encoder Mode
  void cyclePage() {
    uint8_t m = static_cast<uint8_t>(encMode);
    encBank[m] = (encBank[m] + 1) & 1;
    showEncBankGrid();
    padsDirty = statDirty = lcdDirty = true;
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

  void notifyExternalConfigChanged() {
    padsDirty = statDirty = lcdDirty = true;
  }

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

    if (cellsPlayer && cellsPlayer->consumeDirty()) {
      padsDirty = statDirty = lcdDirty = true;
    }

    if (seq.consumePlayheadDirty()) {
      if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
        padsDirty = true;
      }
      lcdDirty = true;
    }

    if (!lk.isDawActive()) return;
    if (!padsDirty && !statDirty && !popupDirty) return;
    if (nowMs - lastOledMs < 35) return;

    if (padsDirty) {
      sendPads();
      padsDirty = false;
    }
    if (statDirty) {
      sendStationaryOled();
      statDirty = false;
    }
    if (popupDirty) {
      sendPopupOled();
      popupDirty = false;
    }
    lastOledMs = nowMs;
  }

  // --- Accessors for AtomDisplay ---
  bool isDawActive() const { return lk.isDawActive(); }
  Workspace currentWorkspace() const { return workspace; }
  EncMode currentEncMode() const { return encMode; }
  uint8_t activeEncBank() const { return encBank[static_cast<uint8_t>(encMode)]; }
  uint8_t activeTrackIdx() const { return activeTrack; }
  uint8_t activeStepBank() const { return stepBank; }
  uint8_t activeMixerBank() const { return encBank[static_cast<uint8_t>(EncMode::Mixer)]; }
  uint8_t activeL6StripIdx() const { return lastL6Idx; }
  bool isDrumSeqTrack() const { return seq.track(activeTrack).midiCh == 10; }
  uint8_t selectedDrumPadIdx() const { return selectedDrumPad; }
  uint8_t selectedDrumNote() const { return gm::DRUM_PAD_NOTES[selectedDrumPad]; }
  const char* selectedDrumName() const { return gm::DRUM_PAD_NAMES[selectedDrumPad]; }
  int8_t copySourceStep() const { return funcHeld ? funcCopySourceStep : -1; }
  uint8_t lastDrumVel() const { return lastDrumHitVel; }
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

  const char* workspaceShortName() const {
    switch (workspace) {
      case Workspace::TrackMix:  return "TRK";
      case Workspace::Sequencer: return "SEQ";
      case Workspace::Euclidean: return "EUC";
      case Workspace::DrumPads:  return "DRM";
    }
    return "TRK";
  }

  const char* workspaceLongName() const {
    switch (workspace) {
      case Workspace::TrackMix:  return "Track / Mix";
      case Workspace::Sequencer: return "Step Sequencer";
      case Workspace::Euclidean: return "Euclidean Gen";
      case Workspace::DrumPads:  return "Drum Pads";
    }
    return "Track / Mix";
  }

  const char* encModeShortName() const {
    uint8_t b = activeEncBank();
    switch (encMode) {
      case EncMode::Plugin:    return b == 0 ? "PLG1" : "PLG2";
      case EncMode::Mixer:     return b == 0 ? "TRK1" : "L6M2";
      case EncMode::Sends:     return b == 0 ? "SND1" : "CFG2";
      case EncMode::Transport: return b == 0 ? "SEQ1" : "EUC2";
    }
    return "PLG1";
  }

  const char* encBankTitle() const {
    uint8_t b = activeEncBank();
    switch (encMode) {
      case EncMode::Plugin:    return b == 0 ? "Plug-in 1/2"   : "Plug-in 2/2";
      case EncMode::Mixer:     return b == 0 ? "Mixer 1/2 Trk" : "Mixer 2/2 L6M";
      case EncMode::Sends:     return b == 0 ? "Sends 1/2 FX"  : "Sends 2/2 Cfg";
      case EncMode::Transport: return b == 0 ? "Transp 1/2 Seq": "Transp 2/2 Euc";
    }
    return "Plug-in 1/2";
  }

  void fillActiveEncLabels(const char* out[8]) const {
    uint8_t b = activeEncBank();
    const Track& tr = seq.track(activeTrack);
    bool isExt = (tr.bus == BusRoute::BusC_Ext);
    if (encMode == EncMode::Plugin) {
      if (b == 0) {
        out[0] = "Pgm";
        out[1] = isExt ? "Bank" : (tr.midiCh == 10 ? "Kit" : "Fam");
        out[2] = "Vol"; out[3] = "Pan";
        out[4] = isExt ? "Mac1" : "Rev";
        out[5] = isExt ? "Mac2" : "Cho";
        out[6] = "Cut"; out[7] = "Res";
      } else {
        static const char* const L[8] = {"Atk", "Dec", "Rel", "Gld", "VRat", "VDep", "VDly", "Expr"};
        for (int i = 0; i < 8; ++i) out[i] = L[i];
      }
    } else if (encMode == EncMode::Mixer) {
      static const char* const L0[8] = {"T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8"};
      static const char* const L1[8] = {"CH1", "CH2", "CH3", "CH4", "CH5", "CH6", "CH7", "CH8"};
      for (int i = 0; i < 8; ++i) out[i] = (b == 0) ? L0[i] : L1[i];
    } else if (encMode == EncMode::Sends) {
      static const char* const L0[8] = {"RevT", "RevL", "RevD", "ChoT", "ChoL", "ChoD", "MVol", "CMF"};
      static const char* const L1[8] = {"Bus", "Ch", "Pgm", "Bank", "TrFl", "ScLk", "Pan", "Vol"};
      for (int i = 0; i < 8; ++i) out[i] = (b == 0) ? L0[i] : L1[i];
    } else {
      static const char* const L0[8] = {"BPM", "GSwg", "Len", "Div", "TSwg", "Rot", "Gate", "Prob"};
      static const char* const L1[8] = {"Stp", "Pls", "Rot", "Note", "Vel", "Prob", "Seed", "Scl"};
      for (int i = 0; i < 8; ++i) out[i] = (b == 0) ? L0[i] : L1[i];
    }
  }

  void fillActiveEncValues(char out[8][6]) const {
    uint8_t b = activeEncBank();
    const Track& tr = seq.track(activeTrack);
    bool isExt = (tr.bus == BusRoute::BusC_Ext);
    auto panShort = [](char* dst, uint8_t p) {
      int c = static_cast<int>(p) - 64;
      if (c == 0) snprintf(dst, 6, "C");
      else if (c < 0) snprintf(dst, 6, "L%d", -c);
      else snprintf(dst, 6, "R%d", c);
    };
    if (encMode == EncMode::Plugin) {
      if (b == 0) {
        snprintf(out[0], 6, "%d", tr.program);
        if (isExt) snprintf(out[1], 6, "%d", tr.bank);
        else if (tr.midiCh == 10) snprintf(out[1], 6, "K%d", gm::drumKitIndex(tr.program));
        else snprintf(out[1], 6, "%.4s", gm::FAMILY_NAMES[tr.program / 8]);
        snprintf(out[2], 6, "%d", tr.volume);
        panShort(out[3], tr.pan);
        snprintf(out[4], 6, "%d", isExt ? tr.macro1 : tr.reverb);
        snprintf(out[5], 6, "%d", isExt ? tr.macro2 : tr.chorus);
        snprintf(out[6], 6, "%d", tr.cutoff);
        snprintf(out[7], 6, "%d", tr.resonance);
      } else {
        snprintf(out[0], 6, "%d", tr.attack);
        snprintf(out[1], 6, "%d", tr.decay);
        snprintf(out[2], 6, "%d", tr.release);
        snprintf(out[3], 6, "%d", tr.glideTime);
        snprintf(out[4], 6, "%d", tr.vibRate);
        snprintf(out[5], 6, "%d", tr.vibDepth);
        snprintf(out[6], 6, "%d", tr.vibDelay);
        snprintf(out[7], 6, "%d", tr.expr);
      }
    } else if (encMode == EncMode::Mixer) {
      for (int i = 0; i < 8; ++i) {
        uint8_t v = (b == 0) ? seq.track(i).volume : l6.strip(i).level;
        bool m = (b == 0) ? seq.isTrackEffectivelyMuted(i) : l6.effectiveMuted(i);
        if (m) snprintf(out[i], 6, "MUTE");
        else snprintf(out[i], 6, "%d", v);
      }
    } else if (encMode == EncMode::Sends) {
      if (b == 0) {
        const auto& gl = synth.globals();
        snprintf(out[0], 6, "%.4s", gm::REVERB_TYPES[gl.reverbType]);
        snprintf(out[1], 6, "%d", gl.reverbLevel);
        snprintf(out[2], 6, "%d", gl.reverbTime);
        snprintf(out[3], 6, "%.4s", gm::CHORUS_TYPES[gl.chorusType]);
        snprintf(out[4], 6, "%d", gl.chorusLevel);
        snprintf(out[5], 6, "%d", gl.chorusDepth);
        snprintf(out[6], 6, "%d", gl.masterVol);
        snprintf(out[7], 6, "%+d", static_cast<int>(router.getCircuitMasterFilter()) - 64);
      } else {
        snprintf(out[0], 6, "%.4s", busRouteShortName(tr.bus));
        snprintf(out[1], 6, "C%d", tr.midiCh);
        snprintf(out[2], 6, "%d", tr.program);
        snprintf(out[3], 6, "%d", tr.bank);
        snprintf(out[4], 6, "%s", tr.transposeFollow ? "ON" : "OFF");
        snprintf(out[5], 6, "%s", tr.scaleLock ? "ON" : "OFF");
        panShort(out[6], tr.pan);
        snprintf(out[7], 6, "%d", tr.volume);
      }
    } else {
      if (b == 0) {
        snprintf(out[0], 6, "%u", seq.bpm());
        snprintf(out[1], 6, "%d%%", seq.globalSwing());
        snprintf(out[2], 6, "%d", tr.length);
        snprintf(out[3], 6, "%.4s", Sequencer::DIV_NAMES[tr.clockDivIdx % 6]);
        snprintf(out[4], 6, "%d%%", tr.swing);
        snprintf(out[5], 6, "<->");
        snprintf(out[6], 6, "%d%%", tr.defaultGate);
        snprintf(out[7], 6, "%+d", static_cast<int>(tr.probBias));
      } else {
        const auto& ec = tr.euclid;
        snprintf(out[0], 6, "%d", ec.steps);
        snprintf(out[1], 6, "%d", ec.pulses);
        snprintf(out[2], 6, "%d", ec.rotation);
        mc::music::formatNote(ec.baseNote, out[3], 6);
        snprintf(out[4], 6, "%d", ec.accentVel);
        snprintf(out[5], 6, "%d%%", ec.prob);
        snprintf(out[6], 6, "%d", ec.seed);
        snprintf(out[7], 6, "%.4s", mc::music::SCALE_NAMES[static_cast<uint8_t>(transpose.scale)]);
      }
    }
  }

  const char* trackPatchName(uint8_t tIdx) const {
    const Track& t = seq.track(tIdx);
    if (t.bus == BusRoute::BusA_Sam || t.bus == BusRoute::BusA_And_C) {
      return (t.midiCh == 10) ? gm::drumKitName(t.program) : gm::PATCH_NAMES[t.program];
    }
    return t.label;
  }

  bool consumeLcdDirty() {
    bool d = lcdDirty;
    lcdDirty = false;
    return d;
  }

private:
  MidiRouter& router;
  Sequencer& seq;
  Sam2695Device& synth;
  L6MaxDevice& l6;
  mc::TransposeEngine& transpose;
  LaunchkeyMk4Card& lk;
  mc::EventLoopPlayer* cellsPlayer = nullptr;
  mc::ParamRegistry*   paramReg    = nullptr;

  Workspace workspace  = Workspace::TrackMix;
  EncMode   encMode    = EncMode::Plugin;
  uint8_t   encBank[4] = {0, 0, 0, 0}; // Remembered 0 (1/2) or 1 (2/2) per Encoder Mode
  uint8_t   activeTrack     = 0;       // 0..7 (Tracks 1..8)
  uint8_t   stepBank        = 0;       // 0: Steps 1-16, 1: Steps 17-32
  uint8_t   lastL6Idx       = 0;       // 0..7 last touched L6max strip
  uint8_t   selectedDrumPad = 8;       // 0..15 (default 8 = Kick 1, note 36)

  bool   shiftHeld          = false;
  bool   funcHeld           = false;
  bool   funcComboUsed      = false;
  int8_t funcCopySourceStep = -1;      // 0..31 while Func-copying in Sequencer
  bool   sceneHeld          = false;
  bool   sceneComboUsed     = false;
  bool   inCustomEncMode    = false;
  bool   wifiToggleReq      = false;

  int8_t heldPad           = -1;       // 0..15 or -1
  bool   heldPadUsedAsMod  = false;
  bool   stepRecCleared    = false;

  StepClipboard stepClip;

  // Stuck-note & sustain tracking for live keybed playing
  struct LiveVoice {
    BusRoute bus  = BusRoute::BusA_Sam;
    uint8_t  ch   = 0; // 0 = inactive
    uint8_t  note = 0;
  };
  LiveVoice heldKeys[128];
  LiveVoice sustainVoice;
  LiveVoice auditionVoice;

  bool     padsDirty  = false;
  bool     statDirty  = false;
  bool     popupDirty = false;
  bool     lcdDirty   = true;
  uint32_t lastOledMs = 0;
  uint32_t encMapOverlayUntilMs = 0;

  enum class PopupKind : uint8_t { Line3 = 0, Grid2x4 = 1 };
  PopupKind popupKind = PopupKind::Line3;

  char    lastLabel[24]       = "Waiting USB...";
  char    lastValue[24]       = "Plug Launchkey";
  char    popupSub[24]        = "";
  const char* popupGrid[8]    = {};
  bool    lastHasBar          = false;
  bool    lastBarBipolar      = false;
  int     lastBarVal          = 0;
  int     lastBarMin          = 0;
  int     lastBarMax          = 127;

  uint8_t lastDrumHitVel      = 0;

  static uint8_t clamp7(int v) { return static_cast<uint8_t>(constrain(v, 0, 127)); }

  static int8_t drumPadIndexForNote(uint8_t note) {
    for (uint8_t i = 0; i < 16; ++i) {
      if (gm::DRUM_PAD_NOTES[i] == note) return static_cast<int8_t>(i);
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

  void showParamBar(const char* label, const char* valTxt,
                    int val, int minV, int maxV, bool bipolar = false) {
    popupKind = PopupKind::Line3;
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", valTxt);
    char bar[12];
    ui::formatAsciiBar(bar, sizeof(bar), val, minV, maxV, 8, bipolar);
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

  void showGridPopup(const char* title, const char* const cells[8], bool atomEncOverlay = false) {
    popupKind = PopupKind::Grid2x4;
    snprintf(lastLabel, sizeof(lastLabel), "%s", title);
    snprintf(lastValue, sizeof(lastValue), "%s", encModeShortName());
    for (int i = 0; i < 8; ++i) popupGrid[i] = cells[i];
    lastHasBar = false;
    if (atomEncOverlay) encMapOverlayUntilMs = millis() + 1800;
    popupDirty = true;
    lcdDirty = true;
  }

  void showEncBankGrid() {
    const char* cells[8];
    fillActiveEncLabels(cells);
    showGridPopup(encBankTitle(), cells, true);
  }

  void selectTrack(uint8_t idx) {
    activeTrack = idx & 0x07;
    char title[24];
    const Track& tr = seq.track(activeTrack);
    snprintf(title, sizeof(title), "T%d:%s [%s]", activeTrack + 1, tr.label,
             busRouteShortName(tr.bus));
    showPopup(title, trackPatchName(activeTrack));
    padsDirty = statDirty = true;
  }

  void releaseAllLiveNotes() {
    for (int i = 0; i < 128; ++i) {
      if (heldKeys[i].ch != 0) {
        router.noteOff(heldKeys[i].bus, heldKeys[i].ch, heldKeys[i].note, 0);
        heldKeys[i].ch = 0;
      }
    }
    if (sustainVoice.ch != 0) {
      router.cc(sustainVoice.bus, sustainVoice.ch, 64, 0);
      sustainVoice.ch = 0;
    }
    if (auditionVoice.ch != 0) {
      router.noteOff(auditionVoice.bus, auditionVoice.ch, auditionVoice.note, 0);
      auditionVoice.ch = 0;
    }
  }

  void syncLaunchkeyEncMode() {
    uint8_t hwMode = lk4::ENC_MODE_PLUGIN;
    switch (encMode) {
      case EncMode::Mixer:     hwMode = lk4::ENC_MODE_MIXER; break;
      case EncMode::Plugin:    hwMode = lk4::ENC_MODE_PLUGIN; break;
      case EncMode::Sends:     hwMode = lk4::ENC_MODE_SENDS; break;
      case EncMode::Transport: hwMode = lk4::ENC_MODE_TRANSPORT; break;
    }
    lk.setEncoderMode(hwMode);
    inCustomEncMode = false;
  }

  void handleLaunchkeyEncModeReport(uint8_t modeVal) {
    if (modeVal >= lk4::ENC_MODE_CUSTOM1) {
      inCustomEncMode = true;
      showPopup("Enc Mode", "Custom -> Bus C");
      return;
    }
    inCustomEncMode = false;
    switch (modeVal) {
      case lk4::ENC_MODE_MIXER:     encMode = EncMode::Mixer; break;
      case lk4::ENC_MODE_PLUGIN:    encMode = EncMode::Plugin; break;
      case lk4::ENC_MODE_SENDS:     encMode = EncMode::Sends; break;
      case lk4::ENC_MODE_TRANSPORT: encMode = EncMode::Transport; break;
      default: return;
    }
    showEncBankGrid();
    padsDirty = statDirty = true;
  }

  // --- USB Port 0: Keys, Pitch, Mod, Sustain, Custom 1-4 Pass-Through ---
  void handleKeybedPort(const mc::MidiMsg& ev, uint8_t type) {
    const Track& tr = seq.track(activeTrack);

    if (type == 0x90 && ev.data2 > 0) {
      uint8_t key = ev.data1 & 0x7F;
      uint8_t vel = ev.data2 & 0x7F;

      // A. Step-Sequencer Hold-Pad Polyphonic Chord Recording
      if (workspace == Workspace::Sequencer && heldPad >= 0) {
        uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + heldPad);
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
        router.noteOn(tr.bus, tr.midiCh, key, vel);
        heldKeys[key] = {tr.bus, tr.midiCh, key};
        return;
      }

      // B. Live Keyboard Transposition (Armed via Pad 16 OR Shift + Key)
      if (transpose.armed || shiftHeld) {
        transpose.requestFromKey(key, seq.isPlaying());
        char banner[24];
        transpose.formatBanner(banner, sizeof(banner));
        showPopup("Transpose", banner);
        statDirty = true;
        if (transpose.bassFollowSplit) {
          const Track& bass = seq.track(0);
          router.noteOn(bass.bus, bass.midiCh, key, vel);
          heldKeys[key] = {bass.bus, bass.midiCh, key};
        }
        return;
      }

      // C. Drum Sequencer: playing a GM drum key selects that drum lane too
      if (workspace == Workspace::Sequencer && isDrumSeqTrack()) {
        int8_t dIdx = drumPadIndexForNote(key);
        if (dIdx >= 0) {
          selectedDrumPad = static_cast<uint8_t>(dIdx);
          lastDrumHitVel = vel;
          showPopup("Drum Lane", gm::DRUM_PAD_NAMES[dIdx]);
          padsDirty = statDirty = true;
        }
      }

      // D. Real-time Sequencer Live Recording when Record is armed & playing
      if (seq.isRecording() && seq.isPlaying()) {
        seq.addStepNote(activeTrack, tr.curStep, key, vel);
        padsDirty = true;
      }

      // E. Normal real-time voice play
      if (heldKeys[key].ch != 0) {
        router.noteOff(heldKeys[key].bus, heldKeys[key].ch, heldKeys[key].note, 0);
      }
      heldKeys[key] = {tr.bus, tr.midiCh, key};
      router.noteOn(tr.bus, tr.midiCh, key, vel);
      return;
    }

    if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
      uint8_t key = ev.data1 & 0x7F;
      if (heldKeys[key].ch != 0) {
        router.noteOff(heldKeys[key].bus, heldKeys[key].ch, heldKeys[key].note, ev.data2);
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
        router.cc(BusRoute::BusC_Ext, nativeCh, ev.data1, ev.data2);
        return;
      }
      if (ev.data1 == 64) {
        if (ev.data2 >= 64) {
          if (sustainVoice.ch != 0 && (sustainVoice.bus != tr.bus || sustainVoice.ch != tr.midiCh)) {
            router.cc(sustainVoice.bus, sustainVoice.ch, 64, 0);
          }
          sustainVoice = {tr.bus, tr.midiCh, 0};
          router.cc(tr.bus, tr.midiCh, 64, ev.data2);
        } else if (sustainVoice.ch != 0) {
          router.cc(sustainVoice.bus, sustainVoice.ch, 64, ev.data2);
          sustainVoice.ch = 0;
        } else {
          router.cc(tr.bus, tr.midiCh, 64, ev.data2);
        }
      } else {
        router.cc(tr.bus, tr.midiCh, ev.data1, ev.data2);
      }
      return;
    }

    if (type == 0xE0) {
      router.pitchBend(tr.bus, tr.midiCh, ev.data1, ev.data2);
    } else if (type == 0xD0) {
      router.channelPressure(tr.bus, tr.midiCh, ev.data1);
    }
  }

  // --- DAW Control Buttons (Port 1) ---
  void handleDawButton(uint8_t cc, bool pressed) {
    // 1. '>' Scene Button: Tap to Cycle Workspace, Hold for Direct Jump + Track Select + Utility
    if (cc == lk4::BTN_SCENE_GT) {
      if (pressed) {
        if (shiftHeld) {
          workspace = Workspace::TrackMix;
          heldPad = -1;
          sceneHeld = false;
          sceneComboUsed = true;
          showPopup("Workspace", "Track / Mix");
          padsDirty = statDirty = true;
          return;
        }
        sceneHeld = true;
        sceneComboUsed = false;
        static const char* const JUMP_CELLS[8] = {"TRK", "SEQ", "EUC", "DRM", "-", "-", "CLR", "WIFI"};
        showGridPopup("JUMP (Bot: T1-8)", JUMP_CELLS, false);
        padsDirty = true;
      } else {
        if (sceneHeld && !sceneComboUsed) {
          cycleWorkspace();
        }
        sceneHeld = false;
        sceneComboUsed = false;
        padsDirty = statDirty = true;
      }
      return;
    }

    // 2. 'Func' Button: Shift=Panic, HoldStep+Func=Clear Locks/Step, HoldFunc=Copy/Dup, Tap=Mute
    if (cc == lk4::BTN_FUNC) {
      if (pressed) {
        if (shiftHeld) {
          triggerPanic();
          funcComboUsed = true;
          funcHeld = false;
          return;
        }
        // Hold Step Pad + tap Func -> Clear P-locks (or clear step if no locks!)
        if (workspace == Workspace::Sequencer && heldPad >= 0) {
          uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + heldPad);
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
          return;
        }
        funcHeld = true;
        funcComboUsed = false;
        funcCopySourceStep = -1;
        if (workspace == Workspace::Sequencer) {
          showPopup("COPY: Tap Src", "PadDn=Dup 16->32");
        }
        padsDirty = true;
      } else {
        if (funcHeld && !funcComboUsed) {
          handleFuncContextTap();
        }
        funcHeld = false;
        funcComboUsed = false;
        funcCopySourceStep = -1;
        padsDirty = true;
      }
      return;
    }

    if (!pressed) return;

    switch (cc) {
      // 3. Enc ▲ / ▼: Strictly directional! Plain = Bank 1/2 <-> 2/2; Shift = Prev/Next Mode
      case lk4::BTN_ENC_UP:
      case lk4::BTN_ENC_DOWN: {
        int dir = (cc == lk4::BTN_ENC_UP) ? -1 : 1;
        if (shiftHeld) {
          int nxt = constrain(static_cast<int>(encMode) + dir, 0, 3);
          encMode = static_cast<EncMode>(nxt);
          syncLaunchkeyEncMode();
        } else {
          uint8_t m = static_cast<uint8_t>(encMode);
          encBank[m] = (dir < 0) ? 0 : 1;
        }
        showEncBankGrid();
        padsDirty = statDirty = true;
        break;
      }

      // 4. Pad ▲ / ▼: Strictly directional!
      //    Shift = Prev/Next Track globally
      //    Func + Pad in Sequencer = cross-bank copy OR Duplicate 1-16 -> 17-32
      //    Sequencer/Euclidean = Bank 1 (1-16) vs Bank 2 (17-32)
      //    TrackMix = Prev/Next Track; DrumPads = Prev/Next Drum Kit
      case lk4::BTN_PAD_UP:
      case lk4::BTN_PAD_DOWN: {
        int dir = (cc == lk4::BTN_PAD_UP) ? -1 : 1;

        if (funcHeld && workspace == Workspace::Sequencer) {
          funcComboUsed = true;
          if (funcCopySourceStep >= 0 && stepClip.valid) {
            // Switch step bank mid-copy so user can paste across pages 1-16 <-> 17-32
            stepBank = (dir < 0) ? 0 : 1;
            showPopup("Copy Bank", stepBank == 0 ? "Paste in 1-16" : "Paste in 17-32");
            padsDirty = statDirty = true;
          } else if (dir > 0) {
            // Func + Pad ▼ (with no source step) -> Circuit Tracks Page Duplicate 1-16 -> 17-32!
            seq.duplicatePage1To2(activeTrack);
            stepBank = 1;
            showPopup("Page Duplicate", "1-16 -> 17-32");
            padsDirty = statDirty = true;
          }
          break;
        }

        if (shiftHeld) {
          int nxt = constrain(static_cast<int>(activeTrack) + dir, 0, 7);
          selectTrack(static_cast<uint8_t>(nxt));
        } else if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
          stepBank = (dir < 0) ? 0 : 1;
          showPopup("Step Bank", stepBank == 0 ? "Steps 1-16" : "Steps 17-32");
          padsDirty = statDirty = true;
        } else if (workspace == Workspace::DrumPads) {
          Track& drm = seq.track(3);
          int curIdx = static_cast<int>(gm::drumKitIndex(drm.program));
          int nxtIdx = constrain(curIdx + dir, 0, static_cast<int>(gm::DRUM_KIT_COUNT) - 1);
          drm.program = gm::DRUM_KITS[nxtIdx];
          router.setProgram(drm.bus, drm.midiCh, drm.bank, drm.program);
          showPopup("Drum Kit", gm::drumKitName(drm.program));
          padsDirty = statDirty = true;
        } else {
          int nxt = constrain(static_cast<int>(activeTrack) + dir, 0, 7);
          selectTrack(static_cast<uint8_t>(nxt));
        }
        break;
      }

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

  // Consistent across ALL 4 workspaces: tapping Func alone toggles Mute on the active track!
  void handleFuncContextTap() {
    uint8_t tIdx = (workspace == Workspace::DrumPads) ? 3 : activeTrack;
    Track& tr = seq.track(tIdx);
    tr.muted = !tr.muted;
    seq.syncTrackMutes();
    showPopup(tr.muted ? "Track Muted" : "Track Active", tr.label);
    padsDirty = statDirty = true;
  }

  // --- DAW Pad Press & Release (Port 1, 2x8 RGB Grid) ---
  void handleDawPadPress(uint8_t idx, uint8_t vel) {
    if (idx >= 16) return;

    // 0. Hold '>' Direct Jump & Utility Overlay (works from ANY workspace!)
    if (sceneHeld) {
      sceneComboUsed = true;
      if (idx < 4) {
        workspace = static_cast<Workspace>(idx);
        heldPad = -1;
        heldPadUsedAsMod = false;
        showPopup("Workspace", workspaceLongName());
        padsDirty = statDirty = true;
      } else if (idx == 4 && cellsPlayer && cellsPlayer->isLoaded()) {
        bool m = cellsPlayer->toggleMuted();
        showPopup("Cells Loop", m ? "MUTED" : cellsPlayer->pieceName());
        padsDirty = statDirty = lcdDirty = true;
      } else if (idx == 5 && cellsPlayer && cellsPlayer->isLoaded()) {
        bool tf = cellsPlayer->toggleTransposeFollow();
        showPopup("Cells Transp", tf ? "Follow ON" : "Follow OFF");
        padsDirty = statDirty = lcdDirty = true;
      } else if (idx == 6) {
        seq.clearTrackPattern(activeTrack);
        char msg[24];
        snprintf(msg, sizeof(msg), "T%d %s Cleared", activeTrack + 1, seq.track(activeTrack).label);
        showPopup("Pattern Clear", msg);
        padsDirty = statDirty = true;
      } else if (idx == 7) {
        wifiToggleReq = true;
      } else if (idx >= 8) {
        selectTrack(static_cast<uint8_t>(idx - 8));
      }
      return;
    }

    // --- Workspace 4: Drum Pads (Track 4 SAM Ch 10) ---
    if (workspace == Workspace::DrumPads) {
      Track& drm = seq.track(3);
      selectedDrumPad = idx;
      uint8_t drumNote = gm::DRUM_PAD_NOTES[idx];
      router.noteOn(drm.bus, drm.midiCh, drumNote, vel);
      if (seq.isRecording() && seq.isPlaying()) {
        seq.addStepNote(3, drm.curStep, drumNote, vel);
      }
      lastDrumHitVel = vel;
      char vStr[16];
      snprintf(vStr, sizeof(vStr), "Vel %d", vel);
      showPopup(gm::DRUM_PAD_NAMES[idx], vStr);
      heldPad = idx;
      padsDirty = statDirty = true;
      return;
    }

    // --- Workspace 3: Euclidean Generator ---
    if (workspace == Workspace::Euclidean) {
      uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + idx);
      if (stepIdx < seq.track(activeTrack).euclid.steps) {
        seq.toggleEuclideanXor(activeTrack, stepIdx);
        char title[20];
        snprintf(title, sizeof(title), "EUC Step %d", stepIdx + 1);
        showPopup(title, seq.track(activeTrack).steps[stepIdx].active ? "Pulse ON" : "Rest");
        padsDirty = true;
      }
      return;
    }

    // --- Workspace 2: Step Sequencer ---
    if (workspace == Workspace::Sequencer) {
      // A. Hold Shift on Drum Track -> 16-Voice Drum Picker!
      if (shiftHeld && isDrumSeqTrack()) {
        Track& drm = seq.track(activeTrack);
        selectedDrumPad = idx;
        uint8_t drumNote = gm::DRUM_PAD_NOTES[idx];
        router.noteOn(drm.bus, drm.midiCh, drumNote, vel ? vel : 110);
        lastDrumHitVel = vel;
        showPopup("Drum Lane", gm::DRUM_PAD_NAMES[idx]);
        padsDirty = statDirty = true;
        return;
      }

      // B. Hold Func -> Circuit Tracks Copy / Paste Step!
      if (funcHeld) {
        funcComboUsed = true;
        uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + idx);
        char title[22];
        if (funcCopySourceStep < 0) {
          seq.copyStep(activeTrack, stepIdx, stepClip);
          funcCopySourceStep = static_cast<int8_t>(stepIdx);
          snprintf(title, sizeof(title), "COPY STP %02d", stepIdx + 1);
          showPopup(title, "Tap dst (+Pad▲▼)");
        } else {
          seq.pasteStep(activeTrack, stepIdx, stepClip);
          snprintf(title, sizeof(title), "PASTE -> %02d", stepIdx + 1);
          showPopup(title, stepClip.active ? "Step Copied" : "Rest Copied");
        }
        padsDirty = statDirty = true;
        return;
      }

      // C. Hold Step A + Tap Step B -> Circuit Tracks Multi-Step Tie!
      if (heldPad >= 0 && heldPad != idx) {
        uint8_t startStep = static_cast<uint8_t>(stepBank * 16 + heldPad);
        uint8_t endStep   = static_cast<uint8_t>(stepBank * 16 + idx);
        heldPadUsedAsMod = true;
        char title[22], val[22];
        if (endStep > startStep) {
          uint8_t span = seq.setStepTie(activeTrack, startStep, endStep);
          snprintf(title, sizeof(title), "STP %02d -> %02d", startStep + 1, endStep + 1);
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

      // D. Press Step Pad (begins tap-toggle OR hold-for-P-locks/chord-rec/tie)
      heldPad = idx;
      heldPadUsedAsMod = false;
      stepRecCleared = false;
      showStepHoldInfo(static_cast<uint8_t>(stepBank * 16 + idx));
      padsDirty = true;
      return;
    }

    // --- Workspace 1: Track / Mix ---
    // If Encoder Mode is Mixer: Top Pads = Hold for Channel Strip; Bottom Pads = Mute (Shift = Solo)
    if (encMode == EncMode::Mixer) {
      uint8_t mBank = activeMixerBank(); // 0 = Tracks 1-8, 1 = L6max Bus B
      if (idx < 8) {
        heldPad = idx;
        heldPadUsedAsMod = true;
        char title[20];
        if (mBank == 0) {
          activeTrack = idx;
          snprintf(title, sizeof(title), "T%d:%s STRIP", idx + 1, seq.track(idx).label);
          static const char* const TRK_STRIP[8] = {"Cut", "Res", "Rel", "Pan", "Rev", "Cho", "Expr", "Vol"};
          showGridPopup(title, TRK_STRIP, false);
        } else {
          lastL6Idx = idx;
          snprintf(title, sizeof(title), "L6M CH%d STRIP", idx + 1);
          static const char* const L6_STRIP[8] = {"HiEQ", "MdEQ", "LoEQ", "Pan", "Aux1", "Aux2", "Trim", "Lvl"};
          showGridPopup(title, L6_STRIP, false);
        }
        padsDirty = statDirty = true;
      } else {
        uint8_t chIdx = static_cast<uint8_t>(idx - 8);
        if (mBank == 0) {
          Track& tr = seq.track(chIdx);
          if (shiftHeld) {
            tr.solo = !tr.solo;
            seq.syncTrackMutes();
            showPopup(tr.label, tr.solo ? "SOLO ON" : "SOLO OFF");
          } else {
            tr.muted = !tr.muted;
            seq.syncTrackMutes();
            showPopup(tr.label, tr.muted ? "MUTED" : "ACTIVE");
          }
        } else {
          lastL6Idx = chIdx;
          char t[20];
          snprintf(t, sizeof(t), "L6M CH%d", chIdx + 1);
          if (shiftHeld) {
            l6.toggleSolo(chIdx);
            showPopup(t, l6.strip(chIdx).solo ? "SOLO ON" : "SOLO OFF");
          } else {
            l6.toggleMute(chIdx);
            showPopup(t, l6.strip(chIdx).muted ? "MUTED" : "ACTIVE");
          }
        }
        padsDirty = true;
      }
      return;
    }

    // Track/Mix Home Base (non-Mixer Encoder Modes)
    if (idx < 8) {
      heldPad = idx;
      heldPadUsedAsMod = false;
      selectTrack(idx);
      return;
    }

    // Bottom Pads 9-16 (indices 8..15)
    Track& tr = seq.track(activeTrack);
    switch (idx) {
      case 8:  encMode = EncMode::Plugin;    syncLaunchkeyEncMode(); showEncBankGrid(); padsDirty = statDirty = true; break;
      case 9:  encMode = EncMode::Mixer;     syncLaunchkeyEncMode(); showEncBankGrid(); padsDirty = statDirty = true; break;
      case 10: encMode = EncMode::Sends;     syncLaunchkeyEncMode(); showEncBankGrid(); padsDirty = statDirty = true; break;
      case 11: encMode = EncMode::Transport; syncLaunchkeyEncMode(); showEncBankGrid(); padsDirty = statDirty = true; break;
      case 12: { // Pad 13: Next GM Family / Drum Kit
        if (tr.midiCh == 10 && (tr.bus == BusRoute::BusA_Sam || tr.bus == BusRoute::BusA_And_C)) {
          uint8_t nextIdx = (gm::drumKitIndex(tr.program) + 1) % gm::DRUM_KIT_COUNT;
          tr.program = gm::DRUM_KITS[nextIdx];
          router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
          showPopup("Drum Kit", gm::drumKitName(tr.program));
        } else {
          uint8_t nextFam = ((tr.program / 8) + 1) % 16;
          tr.program = static_cast<uint8_t>(nextFam * 8);
          router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
          showPopup(gm::FAMILY_NAMES[nextFam], trackPatchName(activeTrack));
        }
        statDirty = true;
        break;
      }
      case 13: { // Pad 14: Momentary Audition
        if (auditionVoice.ch != 0) {
          router.noteOff(auditionVoice.bus, auditionVoice.ch, auditionVoice.note, 0);
        }
        uint8_t n = (tr.midiCh == 10) ? selectedDrumNote() : tr.defaultNote;
        auditionVoice = {tr.bus, tr.midiCh, n};
        router.noteOn(tr.bus, tr.midiCh, n, 110);
        showPopup("Audition", (tr.midiCh == 10) ? selectedDrumName() : trackPatchName(activeTrack));
        padsDirty = true;
        break;
      }
      case 14: // Pad 15: Glide / Portamento toggle
        tr.glideOn = !tr.glideOn;
        router.setGlide(tr.bus, tr.midiCh, tr.glideOn, tr.glideTime);
        showPopup("Glide", tr.glideOn ? "ON" : "OFF");
        padsDirty = true;
        break;
      case 15: // Pad 16: Keyboard Transpose Arm toggle
        transpose.armed = !transpose.armed;
        showPopup("Transpose Arm", transpose.armed ? "ARMED" : "OFF");
        padsDirty = statDirty = true;
        break;
    }
  }

  void handleDawPadRelease(uint8_t idx) {
    if (idx >= 16) return;

    if (workspace == Workspace::DrumPads) {
      Track& drm = seq.track(3);
      router.noteOff(drm.bus, drm.midiCh, gm::DRUM_PAD_NOTES[idx], 0);
      if (heldPad == idx) {
        heldPad = -1;
        padsDirty = true;
      }
      return;
    }

    if (workspace == Workspace::Sequencer && shiftHeld && isDrumSeqTrack()) {
      Track& drm = seq.track(activeTrack);
      router.noteOff(drm.bus, drm.midiCh, gm::DRUM_PAD_NOTES[idx], 0);
      return;
    }

    if (workspace == Workspace::Sequencer && heldPad == idx) {
      if (!heldPadUsedAsMod) {
        uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + idx);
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
      return;
    }

    if (workspace == Workspace::TrackMix && encMode != EncMode::Mixer && idx == 13 && auditionVoice.ch != 0) {
      router.noteOff(auditionVoice.bus, auditionVoice.ch, auditionVoice.note, 0);
      auditionVoice.ch = 0;
      padsDirty = true;
      return;
    }

    if (heldPad == idx) {
      heldPad = -1;
      heldPadUsedAsMod = false;
      padsDirty = statDirty = true;
    }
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
    showGridPopup(title, STEP_CELLS, false);
  }

  // --- Strict Orthogonal Encoder Dispatcher ---
  // Priority 1: Explicit momentary Hold-Pad drill-downs.
  // Priority 2: Active Encoder Mode x Active Bank (NEVER silently hijacked by Workspace!).
  void dispatchEncoder(uint8_t enc, int val, bool isRel) {
    if (workspace == Workspace::Sequencer && heldPad >= 0) {
      heldPadUsedAsMod = true;
      applyStepPLockEncoder(static_cast<uint8_t>(stepBank * 16 + heldPad), enc, val, isRel);
      return;
    }
    if (workspace == Workspace::TrackMix && encMode == EncMode::Mixer && heldPad >= 0 && heldPad < 8) {
      applyMixerStripEncoder(static_cast<uint8_t>(heldPad), enc, val, isRel);
      return;
    }
    if (workspace == Workspace::TrackMix && encMode != EncMode::Mixer && heldPad >= 0 && heldPad < 8) {
      heldPadUsedAsMod = true;
      applyTrackSetupEncoder(static_cast<uint8_t>(heldPad), enc, val, isRel);
      return;
    }

    switch (encMode) {
      case EncMode::Plugin:    applyPluginEncoder(enc, val, isRel); break;
      case EncMode::Mixer:     applyMixerBankEncoder(enc, val, isRel); break;
      case EncMode::Sends:     applySendsEncoder(enc, val, isRel); break;
      case EncMode::Transport: applyTransportEncoder(enc, val, isRel); break;
    }
  }

  void applyTrackSetupEncoder(uint8_t tIdx, uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(tIdx);
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char title[24], vBuf[24];
    snprintf(title, sizeof(title), "T%d Setup", tIdx + 1);

    switch (enc) {
      case 0: { // Target Bus A/B/C/A+C
        int nxt = isRel ? constrain(static_cast<int>(tr.bus) + (val > 0 ? 1 : -1), 0, 3)
                        : constrain(val / 32, 0, 3);
        BusRoute newBus = static_cast<BusRoute>(nxt);
        if (newBus != tr.bus) {
          seq.withLock([&]() {
            seq.flushTrackNotes(tIdx);
            tr.bus = newBus;
          });
          seq.saveTrackConfigs();
        }
        showPopup(title, busRouteLongName(tr.bus));
        padsDirty = statDirty = true;
        break;
      }
      case 1: { // MIDI Channel 1..16
        int nxt = isRel ? constrain(static_cast<int>(tr.midiCh) + (val > 0 ? 1 : -1), 1, 16)
                        : constrain(1 + val / 8, 1, 16);
        uint8_t newCh = static_cast<uint8_t>(nxt);
        if (newCh != tr.midiCh) {
          seq.withLock([&]() {
            seq.flushTrackNotes(tIdx);
            tr.midiCh = newCh;
          });
          seq.saveTrackConfigs();
        }
        snprintf(vBuf, sizeof(vBuf), "MIDI Ch %d", tr.midiCh);
        showPopup(title, vBuf);
        statDirty = true;
        break;
      }
      case 2: // Program (snaps to valid SAM2695 drum kits on Bus A Ch 10)
        if ((tr.bus == BusRoute::BusA_Sam || tr.bus == BusRoute::BusA_And_C) && tr.midiCh == 10) {
          int maxI = static_cast<int>(gm::DRUM_KIT_COUNT) - 1;
          int idx = isRel ? constrain(static_cast<int>(gm::drumKitIndex(tr.program)) + (val > 0 ? 1 : -1), 0, maxI)
                          : constrain((val * static_cast<int>(gm::DRUM_KIT_COUNT)) / 128, 0, maxI);
          tr.program = gm::DRUM_KITS[idx];
          router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
          showPopup(title, gm::drumKitName(tr.program));
        } else {
          tr.program = step(tr.program);
          router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, trackPatchName(tIdx));
          showPopup(title, vBuf);
        }
        statDirty = true;
        break;
      case 3: // Bank MSB
        if (tr.bus == BusRoute::BusA_Sam && tr.midiCh == 10) {
          tr.bank = 0;
          showPopup(title, "Drum Bank Fixed");
        } else {
          tr.bank = isRel ? clamp7(static_cast<int>(tr.bank) + (val > 0 ? 1 : -1)) : clamp7(val);
          router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
          showPopup(title, vBuf);
        }
        break;
      case 4: // Transpose Follow On/Off
        tr.transposeFollow = isRel ? (val > 0) : (val >= 64);
        seq.saveTrackConfigs();
        showPopup("Transpose Flw", tr.transposeFollow ? "ON" : "OFF");
        break;
      case 5: // Scale Lock On/Off
        tr.scaleLock = isRel ? (val > 0) : (val >= 64);
        seq.saveTrackConfigs();
        showPopup("Scale Lock", tr.scaleLock ? "ON" : "OFF");
        break;
      case 6: // Track Pan
        tr.pan = step(tr.pan);
        router.cc(tr.bus, tr.midiCh, 10, tr.pan);
        formatPan(vBuf, sizeof(vBuf), tr.pan);
        showParamBar("Track Pan", vBuf, tr.pan, 0, 127, true);
        break;
      case 7: // Track Volume
        tr.volume = step(tr.volume);
        if (!seq.isTrackEffectivelyMuted(tIdx)) router.cc(tr.bus, tr.midiCh, 7, tr.volume);
        snprintf(vBuf, sizeof(vBuf), "%d", tr.volume);
        showParamBar("Track Volume", vBuf, tr.volume, 0, 127);
        break;
    }
  }

  void applyPluginEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    bool isExt = (tr.bus == BusRoute::BusC_Ext);
    char vBuf[24];

    if (activeEncBank() == 0) {
      switch (enc) {
        case 0:
          if (!isExt && tr.midiCh == 10) {
            int maxI = static_cast<int>(gm::DRUM_KIT_COUNT) - 1;
            int idx = isRel ? constrain(static_cast<int>(gm::drumKitIndex(tr.program)) + (val > 0 ? 1 : -1), 0, maxI)
                            : constrain((val * static_cast<int>(gm::DRUM_KIT_COUNT)) / 128, 0, maxI);
            tr.program = gm::DRUM_KITS[idx];
            router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
            showPopup("Drum Kit", gm::drumKitName(tr.program));
          } else {
            tr.program = step(tr.program);
            router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
            snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, trackPatchName(activeTrack));
            showPopup("Program", vBuf);
          }
          statDirty = true;
          break;
        case 1:
          if (isExt) {
            tr.bank = isRel ? clamp7(static_cast<int>(tr.bank) + (val > 0 ? 1 : -1)) : clamp7(val);
            router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
            snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
            showPopup("Bank MSB", vBuf);
          } else if (tr.midiCh == 10) {
            int maxI = static_cast<int>(gm::DRUM_KIT_COUNT) - 1;
            int idx = isRel ? constrain(static_cast<int>(gm::drumKitIndex(tr.program)) + (val > 0 ? 1 : -1), 0, maxI)
                            : constrain((val * static_cast<int>(gm::DRUM_KIT_COUNT)) / 128, 0, maxI);
            tr.program = gm::DRUM_KITS[idx];
            router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
            showPopup("Drum Kit", gm::drumKitName(tr.program));
          } else {
            int fam = isRel ? constrain((tr.program / 8) + (val > 0 ? 1 : -1), 0, 15)
                            : constrain(val / 8, 0, 15);
            tr.program = static_cast<uint8_t>(fam * 8);
            router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
            showPopup(gm::FAMILY_NAMES[fam], trackPatchName(activeTrack));
          }
          statDirty = true;
          break;
        case 2:
          tr.volume = step(tr.volume);
          if (!seq.isTrackEffectivelyMuted(activeTrack)) router.cc(tr.bus, tr.midiCh, 7, tr.volume);
          snprintf(vBuf, sizeof(vBuf), "%d", tr.volume);
          showParamBar("Volume", vBuf, tr.volume, 0, 127);
          break;
        case 3:
          tr.pan = step(tr.pan);
          router.cc(tr.bus, tr.midiCh, 10, tr.pan);
          formatPan(vBuf, sizeof(vBuf), tr.pan);
          showParamBar("Pan", vBuf, tr.pan, 0, 127, true);
          break;
        case 4:
          if (isExt) {
            tr.macro1 = step(tr.macro1);
            router.cc(tr.bus, tr.midiCh, 80, tr.macro1);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.macro1);
            showParamBar("Macro 1", vBuf, tr.macro1, 0, 127);
          } else {
            tr.reverb = step(tr.reverb);
            router.cc(tr.bus, tr.midiCh, 91, tr.reverb);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.reverb);
            showParamBar("Reverb", vBuf, tr.reverb, 0, 127);
          }
          break;
        case 5:
          if (isExt) {
            tr.macro2 = step(tr.macro2);
            router.cc(tr.bus, tr.midiCh, 81, tr.macro2);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.macro2);
            showParamBar("Macro 2", vBuf, tr.macro2, 0, 127);
          } else {
            tr.chorus = step(tr.chorus);
            router.cc(tr.bus, tr.midiCh, 93, tr.chorus);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.chorus);
            showParamBar("Chorus", vBuf, tr.chorus, 0, 127);
          }
          break;
        case 6:
          tr.cutoff = step(tr.cutoff);
          router.setFilterCutoff(tr.bus, tr.midiCh, tr.cutoff);
          snprintf(vBuf, sizeof(vBuf), "%d", tr.cutoff);
          showParamBar("Cutoff", vBuf, tr.cutoff, 0, 127);
          break;
        case 7:
          tr.resonance = step(tr.resonance);
          router.setFilterResonance(tr.bus, tr.midiCh, tr.resonance);
          snprintf(vBuf, sizeof(vBuf), "%d", tr.resonance);
          showParamBar("Resonance", vBuf, tr.resonance, 0, 127);
          break;
      }
    } else {
      switch (enc) {
        case 0: tr.attack    = step(tr.attack);    router.setAttack(tr.bus, tr.midiCh, tr.attack);       snprintf(vBuf, sizeof(vBuf), "%d", tr.attack);    showParamBar("Attack", vBuf, tr.attack, 0, 127); break;
        case 1: tr.decay     = step(tr.decay);     router.setDecay(tr.bus, tr.midiCh, tr.decay);         snprintf(vBuf, sizeof(vBuf), "%d", tr.decay);     showParamBar("Decay", vBuf, tr.decay, 0, 127); break;
        case 2: tr.release   = step(tr.release);   router.setRelease(tr.bus, tr.midiCh, tr.release);     snprintf(vBuf, sizeof(vBuf), "%d", tr.release);   showParamBar("Release", vBuf, tr.release, 0, 127); break;
        case 3: tr.glideTime = step(tr.glideTime); router.cc(tr.bus, tr.midiCh, 5, tr.glideTime);        snprintf(vBuf, sizeof(vBuf), "%d", tr.glideTime); showParamBar("Glide Time", vBuf, tr.glideTime, 0, 127); break;
        case 4: tr.vibRate   = step(tr.vibRate);   router.setVibRate(tr.bus, tr.midiCh, tr.vibRate);     snprintf(vBuf, sizeof(vBuf), "%d", tr.vibRate);   showParamBar("Vib Rate", vBuf, tr.vibRate, 0, 127); break;
        case 5: tr.vibDepth  = step(tr.vibDepth);  router.setVibDepth(tr.bus, tr.midiCh, tr.vibDepth);   snprintf(vBuf, sizeof(vBuf), "%d", tr.vibDepth);  showParamBar("Vib Depth", vBuf, tr.vibDepth, 0, 127); break;
        case 6: tr.vibDelay  = step(tr.vibDelay);  router.setVibDelay(tr.bus, tr.midiCh, tr.vibDelay);   snprintf(vBuf, sizeof(vBuf), "%d", tr.vibDelay);  showParamBar("Vib Delay", vBuf, tr.vibDelay, 0, 127); break;
        case 7: tr.expr      = step(tr.expr);      router.cc(tr.bus, tr.midiCh, 11, tr.expr);            snprintf(vBuf, sizeof(vBuf), "%d", tr.expr);      showParamBar("Expression", vBuf, tr.expr, 0, 127); break;
      }
    }
  }

  // Mixer Bank 0 = Companion Tracks 1-8; Bank 1 = Zoom L6max Bus B
  void applyMixerBankEncoder(uint8_t enc, int val, bool isRel) {
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char title[24], vBuf[16];
    if (activeEncBank() == 0) {
      Track& tr = seq.track(enc);
      tr.volume = step(tr.volume);
      if (!seq.isTrackEffectivelyMuted(enc)) router.cc(tr.bus, tr.midiCh, 7, tr.volume);
      snprintf(title, sizeof(title), "T%d:%s VOL", enc + 1, tr.label);
      snprintf(vBuf, sizeof(vBuf), "%d", tr.volume);
      showParamBar(title, vBuf, tr.volume, 0, 127);
    } else {
      lastL6Idx = enc;
      uint8_t lvl = step(l6.strip(enc).level);
      l6.setLevel(enc, lvl);
      snprintf(title, sizeof(title), "L6M CH%d LVL", enc + 1);
      snprintf(vBuf, sizeof(vBuf), "%d", lvl);
      showParamBar(title, vBuf, lvl, 0, 127);
    }
    padsDirty = true;
  }

  void applyMixerStripEncoder(uint8_t chIdx, uint8_t enc, int val, bool isRel) {
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char title[24], vBuf[24];

    if (activeMixerBank() == 0) {
      Track& tr = seq.track(chIdx);
      switch (enc) {
        case 0: tr.cutoff    = step(tr.cutoff);    router.setFilterCutoff(tr.bus, tr.midiCh, tr.cutoff);       snprintf(title, sizeof(title), "T%d CUTOFF", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", tr.cutoff); showParamBar(title, vBuf, tr.cutoff, 0, 127); break;
        case 1: tr.resonance = step(tr.resonance); router.setFilterResonance(tr.bus, tr.midiCh, tr.resonance); snprintf(title, sizeof(title), "T%d RES", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.resonance); showParamBar(title, vBuf, tr.resonance, 0, 127); break;
        case 2: tr.release   = step(tr.release);   router.setRelease(tr.bus, tr.midiCh, tr.release);           snprintf(title, sizeof(title), "T%d REL", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.release); showParamBar(title, vBuf, tr.release, 0, 127); break;
        case 3: tr.pan       = step(tr.pan);       router.cc(tr.bus, tr.midiCh, 10, tr.pan);                   snprintf(title, sizeof(title), "T%d PAN", chIdx + 1);    formatPan(vBuf, sizeof(vBuf), tr.pan); showParamBar(title, vBuf, tr.pan, 0, 127, true); break;
        case 4: tr.reverb    = step(tr.reverb);    router.cc(tr.bus, tr.midiCh, 91, tr.reverb);                snprintf(title, sizeof(title), "T%d REV", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.reverb); showParamBar(title, vBuf, tr.reverb, 0, 127); break;
        case 5: tr.chorus    = step(tr.chorus);    router.cc(tr.bus, tr.midiCh, 93, tr.chorus);                snprintf(title, sizeof(title), "T%d CHO", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.chorus); showParamBar(title, vBuf, tr.chorus, 0, 127); break;
        case 6: tr.expr      = step(tr.expr);      router.cc(tr.bus, tr.midiCh, 11, tr.expr);                  snprintf(title, sizeof(title), "T%d EXPR", chIdx + 1);   snprintf(vBuf, sizeof(vBuf), "%d", tr.expr); showParamBar(title, vBuf, tr.expr, 0, 127); break;
        case 7: tr.volume    = step(tr.volume);    if (!seq.isTrackEffectivelyMuted(chIdx)) router.cc(tr.bus, tr.midiCh, 7, tr.volume); snprintf(title, sizeof(title), "T%d VOL", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", tr.volume); showParamBar(title, vBuf, tr.volume, 0, 127); break;
      }
    } else {
      lastL6Idx = chIdx;
      const auto& s = l6.strip(chIdx);
      switch (enc) {
        case 0: { uint8_t v = step(s.eqHigh); l6.setEqHigh(chIdx, v); snprintf(title, sizeof(title), "L6M CH%d HI", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showParamBar(title, vBuf, v, 0, 127, true); break; }
        case 1: { uint8_t v = step(s.eqMid);  l6.setEqMid(chIdx, v);  snprintf(title, sizeof(title), "L6M CH%d MID", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showParamBar(title, vBuf, v, 0, 127, true); break; }
        case 2: { uint8_t v = step(s.eqLow);  l6.setEqLow(chIdx, v);  snprintf(title, sizeof(title), "L6M CH%d LO", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showParamBar(title, vBuf, v, 0, 127, true); break; }
        case 3: { uint8_t v = step(s.pan);    l6.setPan(chIdx, v);    snprintf(title, sizeof(title), "L6M CH%d PAN", chIdx + 1); formatPan(vBuf, sizeof(vBuf), v); showParamBar(title, vBuf, v, 0, 127, true); break; }
        case 4: { uint8_t v = step(s.aux1);   l6.setAux1(chIdx, v);   snprintf(title, sizeof(title), "L6M CH%d AUX1", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", v); showParamBar(title, vBuf, v, 0, 127); break; }
        case 5: { uint8_t v = step(s.aux2);   l6.setAux2(chIdx, v);   snprintf(title, sizeof(title), "L6M CH%d AUX2", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", v); showParamBar(title, vBuf, v, 0, 127); break; }
        case 6: { uint8_t v = step(s.trim);   l6.setTrim(chIdx, v);   snprintf(title, sizeof(title), "L6M CH%d TRIM", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", v); showParamBar(title, vBuf, v, 0, 127); break; }
        case 7: { uint8_t v = step(s.level);  l6.setLevel(chIdx, v);  snprintf(title, sizeof(title), "L6M CH%d LVL", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", v); showParamBar(title, vBuf, v, 0, 127); break; }
      }
    }
  }

  // Sends Bank 0 = SAM Global FX & Circuit MFilter; Bank 1 = Active Track Routing/Setup
  void applySendsEncoder(uint8_t enc, int val, bool isRel) {
    if (activeEncBank() == 1) {
      applyTrackSetupEncoder(activeTrack, enc, val, isRel);
      return;
    }
    auto& gl = synth.globals();
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char vBuf[24];
    switch (enc) {
      case 0: {
        uint8_t rt = static_cast<uint8_t>(isRel ? constrain(gl.reverbType + (val > 0 ? 1 : -1), 0, 7) : constrain(val / 16, 0, 7));
        synth.setReverbType(rt);
        showPopup("SAM Rev Type", gm::REVERB_TYPES[gl.reverbType]);
        break;
      }
      case 1: synth.setReverbLevel(step(gl.reverbLevel)); snprintf(vBuf, sizeof(vBuf), "%d", gl.reverbLevel); showParamBar("SAM Rev Lvl", vBuf, gl.reverbLevel, 0, 127); break;
      case 2: synth.setReverbTime(step(gl.reverbTime));   snprintf(vBuf, sizeof(vBuf), "%d", gl.reverbTime);  showParamBar("SAM Rev Time", vBuf, gl.reverbTime, 0, 127); break;
      case 3: {
        uint8_t ct = static_cast<uint8_t>(isRel ? constrain(gl.chorusType + (val > 0 ? 1 : -1), 0, 7) : constrain(val / 16, 0, 7));
        synth.setChorusType(ct);
        showPopup("SAM Cho Type", gm::CHORUS_TYPES[gl.chorusType]);
        break;
      }
      case 4: synth.setChorusLevel(step(gl.chorusLevel)); snprintf(vBuf, sizeof(vBuf), "%d", gl.chorusLevel); showParamBar("SAM Cho Lvl", vBuf, gl.chorusLevel, 0, 127); break;
      case 5: synth.setChorusDepth(step(gl.chorusDepth)); snprintf(vBuf, sizeof(vBuf), "%d", gl.chorusDepth); showParamBar("SAM Cho Dep", vBuf, gl.chorusDepth, 0, 127); break;
      case 6: synth.setMasterVolume(step(gl.masterVol));  snprintf(vBuf, sizeof(vBuf), "%d", gl.masterVol);   showParamBar("SAM Master", vBuf, gl.masterVol, 0, 127); break;
      case 7: {
        uint8_t mf = step(router.getCircuitMasterFilter());
        router.sendCircuitMasterFilter(mf);
        snprintf(vBuf, sizeof(vBuf), "%+d", int(mf) - 64);
        showParamBar("Circuit Flt", vBuf, mf, 0, 127, true);
        break;
      }
    }
  }

  // Transport Bank 0 = Clock & Pattern (BPM, GSwing, Len, Div, TSwing, Rotate, Gate, ProbBias)
  // Transport Bank 1 = Euclidean & Scale (Steps, Pulses, Rot, Note, AccVel, Prob, Seed, Scale)
  void applyTransportEncoder(uint8_t enc, int val, bool isRel) {
    if (activeEncBank() == 1) {
      applyEuclideanEncoder(enc, val, isRel);
      return;
    }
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
      case 1: {
        int sw = isRel ? static_cast<int>(seq.globalSwing()) + (val > 0 ? 1 : -1) : (50 + (val * 25) / 127);
        seq.setGlobalSwing(static_cast<uint8_t>(constrain(sw, 50, 75)));
        snprintf(vBuf, sizeof(vBuf), "%d%%", seq.globalSwing());
        showParamBar("Global Swing", vBuf, seq.globalSwing(), 50, 75);
        break;
      }
      case 2:
        tr.length = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.length) + (val > 0 ? 1 : -1), 1, 32)
                                               : constrain(1 + val / 4, 1, 32));
        snprintf(vBuf, sizeof(vBuf), "%d st", tr.length);
        showParamBar("Track Length", vBuf, tr.length, 1, 32);
        padsDirty = statDirty = true;
        break;
      case 3:
        tr.clockDivIdx = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.clockDivIdx) + (val > 0 ? 1 : -1), 0, 5)
                                                    : constrain((val * 6) / 128, 0, 5));
        showPopup("Clock Div", Sequencer::DIV_NAMES[tr.clockDivIdx]);
        statDirty = true;
        break;
      case 4:
        tr.swing = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.swing) + (val > 0 ? 1 : -1), 50, 75)
                                              : (50 + (val * 25) / 127));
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

  void applyEuclideanEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    EuclidConfig& ec = tr.euclid;
    char vBuf[24];
    switch (enc) {
      case 0:
        ec.steps = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.steps) + (val > 0 ? 1 : -1), 1, 32)
                                              : constrain(1 + val / 4, 1, 32));
        if (ec.pulses > ec.steps) ec.pulses = ec.steps;
        snprintf(vBuf, sizeof(vBuf), "%d st", ec.steps);
        showParamBar("Euclid Steps", vBuf, ec.steps, 1, 32);
        break;
      case 1:
        ec.pulses = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.pulses) + (val > 0 ? 1 : -1), 0, ec.steps)
                                               : constrain((val * (ec.steps + 1)) / 128, 0, ec.steps));
        snprintf(vBuf, sizeof(vBuf), "%d/%d", ec.pulses, ec.steps);
        showParamBar("Euclid Pulses", vBuf, ec.pulses, 0, ec.steps);
        break;
      case 2:
        ec.rotation = static_cast<uint8_t>(isRel ? (ec.rotation + ec.steps + (val > 0 ? 1 : -1)) % ec.steps
                                                 : (val * ec.steps) / 128);
        snprintf(vBuf, sizeof(vBuf), "Rot %d", ec.rotation);
        showParamBar("Euclid Rotate", vBuf, ec.rotation, 0, max<int>(1, ec.steps - 1));
        break;
      case 3:
        ec.baseNote = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.baseNote) + (val > 0 ? 1 : -1), 24, 96)
                                                 : constrain(24 + (val * 72) / 127, 24, 96));
        mc::music::formatNote(ec.baseNote, vBuf, sizeof(vBuf));
        showParamBar("Euclid Note", vBuf, ec.baseNote, 24, 96);
        break;
      case 4:
        ec.accentVel = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.accentVel) + val * 2, 20, 127)
                                                  : constrain(val, 20, 127));
        snprintf(vBuf, sizeof(vBuf), "%d", ec.accentVel);
        showParamBar("Accent Vel", vBuf, ec.accentVel, 20, 127);
        break;
      case 5:
        ec.prob = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.prob) + val * 5, 0, 100)
                                             : constrain((val * 100) / 127, 0, 100));
        snprintf(vBuf, sizeof(vBuf), "%d%%", ec.prob);
        showParamBar("Euclid Prob", vBuf, ec.prob, 0, 100);
        break;
      case 6:
        ec.seed = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.seed) + (val > 0 ? 1 : -1), 1, 127)
                                             : constrain(1 + val, 1, 127));
        snprintf(vBuf, sizeof(vBuf), "Seed %d", ec.seed);
        showPopup("Euclid Seed", vBuf);
        break;
      case 7: {
        int maxS = static_cast<int>(mc::ScaleType::Count) - 1;
        int sc = isRel ? constrain(static_cast<int>(transpose.scale) + (val > 0 ? 1 : -1), 0, maxS)
                       : constrain((val * static_cast<int>(mc::ScaleType::Count)) / 128, 0, maxS);
        transpose.scale = static_cast<mc::ScaleType>(sc);
        transpose.save();
        showPopup("Scale", mc::music::SCALE_NAMES[sc]);
        statDirty = true;
        return;
      }
    }
    seq.applyEuclidean(activeTrack);
    padsDirty = statDirty = true;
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
        if (stepIdx >= tr.length) {
          tr.length = (stepIdx >= 16) ? 32 : static_cast<uint8_t>(stepIdx + 1);
        }
        if (st.headNote < 0) {
          uint8_t defN = isDrumSeqTrack() ? selectedDrumNote() : tr.defaultNote;
          seq.addStepNote(activeTrack, stepIdx, defN, st.vel);
        }
      }
      switch (enc) {
        case 0: // Pitch Offset (-24..+24)
          st.pitchOff = static_cast<int8_t>(isRel ? constrain(static_cast<int>(st.pitchOff) + (val > 0 ? 1 : -1), -24, 24)
                                                  : constrain(((val - 64) * 24) / 64, -24, 24));
          snprintf(title, sizeof(title), "S%02d PITCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%+d st", static_cast<int>(st.pitchOff));
          hasBar = true; bipolar = true; barVal = st.pitchOff; barMin = -24; barMax = 24;
          break;
        case 1: // Step Velocity (1..127)
          st.vel = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.vel) + val * 2, 1, 127) : constrain(val, 1, 127));
          snprintf(title, sizeof(title), "S%02d VEL", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d", st.vel);
          hasBar = true; barVal = st.vel; barMin = 1; barMax = 127;
          break;
        case 2: // Gate Length (5..100% -> 2..16 Steps Tie!)
          if (isRel) {
            if (st.tieSteps > 1) {
              int nxt = static_cast<int>(st.tieSteps) + (val > 0 ? 1 : -1);
              if (nxt <= 1) {
                st.tieSteps = 1;
                st.gatePct = 100;
              } else {
                st.tieSteps = static_cast<uint8_t>(constrain(nxt, 2, 16));
              }
            } else if (st.gatePct >= 100 && val > 0) {
              st.tieSteps = 2;
              st.gatePct = 85;
            } else {
              st.gatePct = static_cast<uint8_t>(constrain(static_cast<int>(st.gatePct) + val * 5, 5, 100));
            }
          } else {
            if (val <= 80) {
              st.tieSteps = 1;
              st.gatePct = static_cast<uint8_t>(constrain(5 + (val * 95) / 80, 5, 100));
            } else {
              st.tieSteps = static_cast<uint8_t>(constrain(2 + ((val - 81) * 14) / 46, 2, 16));
              st.gatePct = 85;
            }
          }
          snprintf(title, sizeof(title), "S%02d GATE", stepIdx + 1);
          if (st.tieSteps > 1) {
            snprintf(vBuf, sizeof(vBuf), "%dst TIE", st.tieSteps);
            hasBar = true; barVal = st.tieSteps; barMin = 1; barMax = 16;
          } else if (st.gatePct >= 100) {
            snprintf(vBuf, sizeof(vBuf), "100%% LEG");
            hasBar = true; barVal = 100; barMin = 5; barMax = 100;
          } else {
            snprintf(vBuf, sizeof(vBuf), "%d%%", st.gatePct);
            hasBar = true; barVal = st.gatePct; barMin = 5; barMax = 100;
          }
          break;
        case 3: // Probability (0..100%)
          st.prob = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.prob) + val * 5, 0, 100)
                                               : constrain((val * 100) / 127, 0, 100));
          snprintf(title, sizeof(title), "S%02d PROB", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d%%", st.prob);
          hasBar = true; barVal = st.prob; barMin = 0; barMax = 100;
          break;
        case 4: { // Cutoff Lock (Off, 0..127)
          int cur = (st.cutLock == 0xFF) ? -1 : static_cast<int>(st.cutLock);
          int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
          st.cutLock = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
          snprintf(title, sizeof(title), "S%02d CUT", stepIdx + 1);
          if (st.cutLock == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
          else { snprintf(vBuf, sizeof(vBuf), "%d LCK", st.cutLock); hasBar = true; barVal = st.cutLock; }
          break;
        }
        case 5: { // Resonance Lock (Off, 0..127)
          int cur = (st.resLock == 0xFF) ? -1 : static_cast<int>(st.resLock);
          int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
          st.resLock = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
          snprintf(title, sizeof(title), "S%02d RES", stepIdx + 1);
          if (st.resLock == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
          else { snprintf(vBuf, sizeof(vBuf), "%d LCK", st.resLock); hasBar = true; barVal = st.resLock; }
          break;
        }
        case 6: { // FX Send Lock (Off, 0..127)
          int cur = (st.fxLock == 0xFF) ? -1 : static_cast<int>(st.fxLock);
          int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
          st.fxLock = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
          snprintf(title, sizeof(title), "S%02d FX", stepIdx + 1);
          if (st.fxLock == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
          else { snprintf(vBuf, sizeof(vBuf), "%d LCK", st.fxLock); hasBar = true; barVal = st.fxLock; }
          break;
        }
        case 7: // Ratchet (1x..4x)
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

  // --- Launchkey Mini MK4 Surface Feedback (8 DAW Buttons + 16 RGB Pads + OLED) ---
  void sendDawButtonLeds() {
    // 0: Play LED
    lk.setButtonLed(0, 0xB0, lk4::BTN_PLAY, seq.isPlaying() ? 21 : 23);
    // 1: Record LED (pulsing red when armed)
    lk.setButtonLed(1, seq.isRecording() ? 0xB2 : 0xB0, lk4::BTN_RECORD,
                    seq.isRecording() ? 5 : 7);
    // 2: '>' Workspace LED (White when held; Cyan=TRK, Green=SEQ, Purple=EUC, Orange=DRM)
    uint8_t wsCol = 37;
    if (sceneHeld) wsCol = 3;
    else if (workspace == Workspace::Sequencer) wsCol = 21;
    else if (workspace == Workspace::Euclidean) wsCol = 49;
    else if (workspace == Workspace::DrumPads) wsCol = 9;
    lk.setButtonLed(2, 0xB0, lk4::BTN_SCENE_GT, wsCol);

    // 3: Func LED (Red=Shift Panic, Yellow=Func held, Dim White=idle)
    uint8_t funcCol = shiftHeld ? 5 : (funcHeld ? 13 : 1);
    lk.setButtonLed(3, 0xB0, lk4::BTN_FUNC, funcCol);

    // 4 & 5: Enc ▲ / ▼ directional availability LEDs
    bool encCanUp = shiftHeld ? (static_cast<uint8_t>(encMode) > 0) : (activeEncBank() > 0);
    bool encCanDn = shiftHeld ? (static_cast<uint8_t>(encMode) < 3) : (activeEncBank() < 1);
    lk.setButtonLed(4, 0xB0, lk4::BTN_ENC_UP,   encCanUp ? 3 : 0);
    lk.setButtonLed(5, 0xB0, lk4::BTN_ENC_DOWN, encCanDn ? 3 : 0);

    // 6 & 7: Pad ▲ / ▼ directional availability LEDs
    bool padCanUp = false, padCanDn = false;
    if (shiftHeld) {
      padCanUp = (activeTrack > 0);
      padCanDn = (activeTrack < 7);
    } else if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
      padCanUp = (stepBank > 0);
      padCanDn = (stepBank < 1);
    } else if (workspace == Workspace::DrumPads) {
      uint8_t ki = gm::drumKitIndex(seq.track(3).program);
      padCanUp = (ki > 0);
      padCanDn = (ki + 1 < gm::DRUM_KIT_COUNT);
    } else {
      padCanUp = (activeTrack > 0);
      padCanDn = (activeTrack < 7);
    }
    lk.setButtonLed(6, 0xB0, lk4::BTN_PAD_UP,   padCanUp ? 3 : 0);
    lk.setButtonLed(7, 0xB0, lk4::BTN_PAD_DOWN, padCanDn ? 3 : 0);
    lk.commitButtons();
  }

  static void trackBaseColor(uint8_t tIdx, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (tIdx < 3) { r = 0x00; g = 0x18; b = 0x55; }       // SAM 1-3: Blue
    else if (tIdx == 3) { r = 0x55; g = 0x28; b = 0x00; } // SAM Drums: Amber
    else { r = 0x00; g = 0x40; b = 0x48; }                // Ext 1-4: Cyan
  }

  void sendPads() {
    sendDawButtonLeds();

    // 0. Hold '>' Direct Jump & Track Select Overlay
    if (sceneHeld) {
      const uint8_t wsRgb[4][3] = {
        {0x00, 0x55, 0x65}, // TrackMix: Cyan
        {0x00, 0x65, 0x18}, // Sequencer: Green
        {0x55, 0x00, 0x70}, // Euclidean: Purple
        {0x70, 0x28, 0x00}  // DrumPads: Orange
      };
      for (uint8_t i = 0; i < 4; ++i) {
        bool cur = (static_cast<uint8_t>(workspace) == i);
        lk.setPadRgb(i, cur ? 0x7F : wsRgb[i][0], cur ? 0x7F : wsRgb[i][1], cur ? 0x7F : wsRgb[i][2]);
      }
      if (cellsPlayer && cellsPlayer->isLoaded()) {
        if (cellsPlayer->isMuted()) lk.setPadRgb(4, 0x35, 0x00, 0x00); // Cells Muted (Dim Red)
        else                        lk.setPadRgb(4, 0x45, 0x00, 0x75); // Cells Active (Violet)
        if (cellsPlayer->isTransposeFollow()) lk.setPadRgb(5, 0x65, 0x00, 0x55); // Cells Transp ON (Magenta)
        else                                  lk.setPadRgb(5, 0x18, 0x18, 0x20); // Cells Transp OFF (Dim)
      } else {
        lk.setPadRgb(4, 0, 0, 0);
        lk.setPadRgb(5, 0, 0, 0);
      }
      lk.setPadRgb(6, 0x68, 0x00, 0x00); // Clear Pattern (Red)
      lk.setPadRgb(7, 0x00, 0x25, 0x78); // Wi-Fi Toggle (Blue)
      for (uint8_t i = 0; i < 8; ++i) {
        if (i == activeTrack) {
          lk.setPadRgb(8 + i, 0x7F, 0x7F, 0x7F);
        } else {
          uint8_t r, g, b;
          trackBaseColor(i, r, g, b);
          lk.setPadRgb(8 + i, r, g, b);
        }
      }
      lk.commitPads();
      return;
    }

    // 1. Drum Pads Workspace OR Shift-Held Drum Lane Picker inside Drum Sequencer
    if (workspace == Workspace::DrumPads ||
        (workspace == Workspace::Sequencer && isDrumSeqTrack() && shiftHeld)) {
      uint8_t drmTrk = (workspace == Workspace::DrumPads) ? 3 : activeTrack;
      for (uint8_t i = 0; i < 16; ++i) {
        bool sel = (i == selectedDrumPad);
        bool hit = (workspace == Workspace::DrumPads && heldPad == i);
        bool used = seq.trackHasNote(drmTrk, gm::DRUM_PAD_NOTES[i]);
        uint8_t r, g, b;
        if (hit || sel) {
          r = 0x7F; g = 0x7F; b = 0x7F;
        } else if (used) {
          r = 0x68; g = 0x28; b = 0x00; // Used in pattern: warm orange
        } else if (i >= 8) {
          r = 0x28; g = 0x10; b = 0x00; // Core kit row: dim amber
        } else {
          r = 0x0C; g = 0x18; b = 0x28; // Aux perc row: dim slate-blue
        }
        lk.setPadRgb(i, r, g, b);
      }
      lk.commitPads();
      return;
    }

    // 2. Step Sequencer / Euclidean Grid
    if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
      const Track& tr = seq.track(activeTrack);
      bool drumLane = (workspace == Workspace::Sequencer && isDrumSeqTrack());
      uint8_t selDrum = selectedDrumNote();
      uint8_t br, bg, bb;
      trackBaseColor(activeTrack, br, bg, bb);

      for (uint8_t i = 0; i < 16; ++i) {
        uint8_t sIdx = static_cast<uint8_t>(stepBank * 16 + i);
        bool inLen    = (sIdx < tr.length);
        bool playhead = seq.isPlaying() && (tr.curStep == sIdx);
        bool isCopySrc = (funcHeld && funcCopySourceStep == static_cast<int8_t>(sIdx));
        bool active   = inLen && tr.steps[sIdx].active;
        bool locked   = active && tr.steps[sIdx].hasLocks();

        uint8_t r = 0, g = 0, b = 0;
        if (heldPad == i) {
          r = 0x7F; g = 0x7F; b = 0x7F;
        } else if (isCopySrc) {
          r = 0x7F; g = 0x70; b = 0x00; // Copy source: bright yellow
        } else if (playhead) {
          r = 0x70; g = 0x70; b = 0x70;
        } else if (drumLane) {
          bool hasSel = inLen && seq.stepHasNote(activeTrack, sIdx, selDrum);
          if (hasSel && locked) {
            r = 0x7F; g = 0x48; b = 0x00; // Selected drum + P-lock
          } else if (hasSel) {
            r = 0x7F; g = 0x28; b = 0x00; // Selected drum active
          } else if (active) {
            r = 0x00; g = 0x22; b = 0x2C; // Other drum voice(s) active (groove ghost)
          } else if (inLen) {
            r = 0x05; g = 0x05; b = 0x08;
          }
        } else {
          bool inTie = inLen && !active && seq.isStepInTieTail(activeTrack, sIdx);
          if (locked) {
            r = 0x70; g = 0x40; b = 0x00; // Amber P-lock / tie-head highlight
          } else if (active) {
            r = min<int>(0x7F, br + 0x20);
            g = min<int>(0x7F, bg + 0x28);
            b = min<int>(0x7F, bb + 0x20);
          } else if (inTie) {
            r = 0x00; g = 0x38; b = 0x44; // Multi-step tie tail: soft cyan/teal
          } else if (inLen) {
            r = 0x05; g = 0x05; b = 0x08;
          }
        }
        lk.setPadRgb(i, r, g, b);
      }
      lk.commitPads();
      return;
    }

    // 3. Workspace 1: Track / Mix (Mixer Encoder Mode)
    if (encMode == EncMode::Mixer) {
      uint8_t mBank = activeMixerBank(); // 0 = Tracks 1-8, 1 = L6max
      for (uint8_t i = 0; i < 8; ++i) {
        bool isHeld = (heldPad == i);
        uint8_t lvl = (mBank == 0) ? seq.track(i).volume : l6.strip(i).level;
        uint8_t bright = static_cast<uint8_t>(0x08 + (lvl * 0x6F) / 127);
        if (isHeld) {
          lk.setPadRgb(i, 0x7F, 0x7F, 0x7F);
        } else if (mBank == 0) {
          lk.setPadRgb(i, 0x00, bright, bright / 2); // Track Green/Cyan meters
        } else {
          lk.setPadRgb(i, bright, 0x00, bright);     // L6max Magenta meters
        }

        bool muted = (mBank == 0) ? seq.isTrackEffectivelyMuted(i) : l6.effectiveMuted(i);
        bool solo  = (mBank == 0) ? seq.track(i).solo              : l6.strip(i).solo;
        if (solo) {
          lk.setPadRgb(8 + i, 0x7F, 0x65, 0x00); // Solo yellow
        } else if (muted) {
          lk.setPadRgb(8 + i, 0x60, 0x00, 0x00); // Muted red
        } else {
          lk.setPadRgb(8 + i, 0x08, 0x28, 0x08); // Active green
        }
      }
      lk.commitPads();
      return;
    }

    // 4. Workspace 1: Track / Mix Home Base (non-Mixer Encoder Modes)
    for (uint8_t i = 0; i < 8; ++i) {
      bool sel = (i == activeTrack);
      bool muted = seq.isTrackEffectivelyMuted(i);
      uint8_t r, g, b;
      if (heldPad == i && heldPadUsedAsMod) {
        r = 0x7F; g = 0x7F; b = 0x7F;
      } else if (sel) {
        r = 0x20; g = 0x7F; b = 0x40;
      } else if (muted) {
        r = 0x30; g = 0x00; b = 0x00;
      } else {
        trackBaseColor(i, r, g, b);
      }
      lk.setPadRgb(i, r, g, b);
    }

    const Track& tr = seq.track(activeTrack);
    for (uint8_t i = 0; i < 4; ++i) {
      bool sel = (static_cast<uint8_t>(encMode) == i);
      lk.setPadRgb(8 + i,
                   sel ? 0x50 : 0x10,
                   sel ? 0x20 : 0x05,
                   sel ? 0x7F : 0x20);
    }
    lk.setPadRgb(12, 0x00, 0x30, 0x40); // Next GM Family / Drum Kit
    uint8_t aud = (auditionVoice.ch != 0) ? 0x7F : 0x25;
    lk.setPadRgb(13, aud, aud, aud);    // Audition
    lk.setPadRgb(14, tr.glideOn ? 0x60 : 0x10, 0x00, tr.glideOn ? 0x7F : 0x15); // Glide
    lk.setPadRgb(15, transpose.armed ? 0x65 : 0x14, 0x00, transpose.armed ? 0x7F : 0x20); // Transpose Arm

    lk.commitPads();
  }

  // Stationary OLED (Native MK4 3-Line Arrangement 0x02):
  //   Line 0 (Title): Workspace · Active Track · Active Encoder Bank
  //   Line 1 (Main):  Patch / Drum Lane / Step Bank / Euclid Ratio
  //   Line 2 (Sub):   BPM · Clock Div · Key/Transpose · Contextual Hint
  void sendStationaryOled() {
    char line0[24], line1[24], line2[24], trStr[8];
    const Track& tr = seq.track(activeTrack);
    transpose.formatShort(trStr, sizeof(trStr));

    snprintf(line0, sizeof(line0), "%s T%d:%s %s", workspaceShortName(),
             activeTrack + 1, tr.label, encModeShortName());

    if (workspace == Workspace::Sequencer) {
      const char* bk = (stepBank == 0) ? "1-16" : "17-32";
      if (isDrumSeqTrack()) {
        snprintf(line1, sizeof(line1), "DRM: %.13s", selectedDrumName());
        snprintf(line2, sizeof(line2), "%s  Shift:Pick", bk);
      } else {
        snprintf(line1, sizeof(line1), "Steps %s (L%d)", bk, tr.length);
        snprintf(line2, sizeof(line2), "%uB %s Key:%s", seq.bpm(),
                 Sequencer::DIV_NAMES[tr.clockDivIdx % 6], trStr);
      }
    } else if (workspace == Workspace::Euclidean) {
      char nBuf[6];
      mc::music::formatNote(tr.euclid.baseNote, nBuf, sizeof(nBuf));
      snprintf(line1, sizeof(line1), "Euclid %d/%d R%d", tr.euclid.pulses,
               tr.euclid.steps, tr.euclid.rotation);
      snprintf(line2, sizeof(line2), "%s %s %u BPM", nBuf,
               Sequencer::DIV_NAMES[tr.clockDivIdx % 6], seq.bpm());
    } else if (workspace == Workspace::DrumPads) {
      snprintf(line1, sizeof(line1), "%.16s", selectedDrumName());
      snprintf(line2, sizeof(line2), "%03d %.14s", seq.track(3).program,
               gm::drumKitName(seq.track(3).program));
    } else if (encMode == EncMode::Mixer && activeMixerBank() == 1) {
      snprintf(line1, sizeof(line1), "L6max CH%d (Bus B)", lastL6Idx + 1);
      snprintf(line2, sizeof(line2), "Lvl:%d  %u BPM",
               l6.strip(lastL6Idx).level, seq.bpm());
    } else {
      snprintf(line1, sizeof(line1), "%03d %.14s", tr.program,
               trackPatchName(activeTrack));
      snprintf(line2, sizeof(line2), "%uB Key:%s %s", seq.bpm(), trStr,
               mc::music::SCALE_NAMES[static_cast<uint8_t>(transpose.scale)]);
    }

    lk.showStationaryOled3(line0, line1, line2);
  }

  void sendPopupOled() {
    if (popupKind == PopupKind::Grid2x4) {
      lk.showPopupGrid2x4(lastLabel, popupGrid);
    } else {
      char hdr[24];
      const Track& tr = seq.track(activeTrack);
      snprintf(hdr, sizeof(hdr), "T%d:%s  %s", activeTrack + 1, tr.label, encModeShortName());
      lk.showPopupOled3(hdr, lastLabel, popupSub[0] ? popupSub : lastValue);
    }
  }
};
