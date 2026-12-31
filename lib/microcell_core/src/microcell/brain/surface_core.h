#pragma once
#include <Arduino.h>
#include <cstring>
#include <microcell/event_loop.h>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/surface/launchkey_mk4.h>
#include <microcell/surface/nav.h>
#include <microcell/gear/gm.h>
#include <microcell/keys/live.h>
#include "routes.h"
#include "tracks.h"
#include <microcell/ui/widgets.h>
#include "ux/colors.h"
#include "ux/surface_map.h"

namespace mc {
namespace brain {

namespace lk4 = mc::surface::lk4;

// What every page of companion's surface shares: the gear it plays, where the surface stands
// (mode, bank, track, held pads and modifiers) and the feedback it gives (popups, the OLED, dirty flags).
class Core {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  Core(Outputs& o, Sequencer& s, mc::surface::LaunchkeyMk4& lkCard)
      : outputs(o), voices(o.voices), seq(s), synth(o.sam), l6(o.l6), transpose(s.transposer()), lk(lkCard) {}

  void attachCells(mc::EventLoopPlayer* playerPtr, mc::ParamRegistry* paramsPtr) {
    cellsPlayer = playerPtr;
    paramReg = paramsPtr;
  }

  // Called when a program is chosen on the controller, with its track (patch_io.h: the program's default).
  using ProgramFn = void (*)(void* ctx, uint8_t track);
  void onProgramChosen(ProgramFn fn, void* ctx) { programFn = fn; programCtx = ctx; }
  void programTurned(uint8_t track, uint8_t was) {
    if (programFn && seq.track(track).program != was) programFn(programCtx, track);
  }

  bool cellsLoaded() const { return cellsPlayer && cellsPlayer->isLoaded(); }

  bool cellsMuted() const { return cellsPlayer && cellsPlayer->isMuted(); }

  const char* cellsPieceName() const { return cellsPlayer ? cellsPlayer->pieceName() : ""; }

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

  // ===========================================================================================
  // Read-only state for AtomDisplay
  // ===========================================================================================
  bool isDawActive() const { return lk.isDawActive(); }

  // The Launchkey sent something within the window (the screen's USB dot).
  // The keys held on the controller's keybed (and its drum pads, on channel 10) as it sent them,
  // before any transposing, a bit a note: a screen shows them on its own keys.
  bool keyHeld(uint8_t note) const { return (keysHeld[(note >> 5) & 3] >> (note & 31)) & 1u; }
  void noteKey(const mc::MidiMsg& ev) {
    const uint8_t type = ev.status & 0xF0, note = ev.data1 & 0x7F;
    if (type != 0x90 && type != 0x80) return;
    const uint32_t bit = 1u << (note & 31);
    if (type == 0x90 && ev.data2 > 0) keysHeld[note >> 5] |= bit;
    else keysHeld[note >> 5] &= ~bit;
  }

  bool surfaceActive(uint32_t nowMs, uint32_t winMs = 120) const {
    return seenSurface && (nowMs - lastSurfaceMs < winMs);
  }

  Mode currentMode() const { return nav.mode(); }

  Bank currentBank() const { return nav.def().bank; }

  const ux::BankDef& def() const { return ux::bankDef(currentBank()); }

  uint8_t activeBankIndex() const { return nav.indexInMode(); }

  const char* bankTag() const { return def().tag; }

  const char* bankTitle() const { return def().title; }

  const char* modeShortName() const {
    static const char* const S[ux::MODE_COUNT] = {"TRK", "MIX", "FX", "SEQ", "GLB"};
    return S[static_cast<uint8_t>(nav.mode())];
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
    bool ext = isExtRoute(tr.bus);
    if (d.bank == Bank::Sound) {
      out[1] = ext ? "Bank" : (tr.midiCh == 10 ? "Kit" : "Fam");
      if (ext) { out[4] = "Mac1"; out[5] = "Mac2"; }
    } else if (d.bank == Bank::Euclid) {
      if (euLanesView) for (int i = 0; i < 8; ++i) out[i] = ux::EUCLID_GLOBAL_KNOBS[i];
      else if (isDrumSeqTrack()) out[7] = "Vel"; // melodic lanes take velocity from the keys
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
    return ux::instrumentColor(tr.midiCh == 10, isExtRoute(tr.bus), tr.program);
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

  // A pan position in at most 5 characters: C, L12, R30.
  static void panShort(char* dst, uint8_t p) {
    int c = static_cast<int>(p) - 64;
    if (c == 0) snprintf(dst, 6, "C");
    else if (c < 0) snprintf(dst, 6, "L%d", -c);
    else snprintf(dst, 6, "R%d", c);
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

  void releaseAllLiveNotes() { liveKeys.releaseAll(); }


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
    uint8_t hw = hwEncModeFor(nav.mode());
    if (!hw) return; // Global: encoders route by our bank anyway
    lk.setEncoderMode(hw);
    inCustomEncMode = false;
  }

  void toggleActiveTrackMute() {
    Track& tr = seq.track(activeTrack);
    tr.muted = !tr.muted;
    seq.syncTrackMutes();
    showPopup(tr.muted ? "Track Muted" : "Track Active", tr.label);
    padsDirty = statDirty = true;
  }

  void setPadSustain(bool on) {
    const Track& tr = seq.track(activeTrack);
    liveKeys.padSustain(on, tr.bus, tr.midiCh);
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
      case ux::Context::SceneTools:  showPopup("New Mt Ord Cut|Hold Bar", "Below: clips"); break;
      case ux::Context::None: break;
    }
  }

  void selectDrumLane(uint8_t lane) {
    selectedDrumPad = lane & 0x0F;
    showPopup("Drum Lane", mc::gm::DRUM_PAD_NAMES[selectedDrumPad]);
    padsDirty = statDirty = true;
  }

  void setDrumKit(Track& tr, int val, bool isRel) {
    int k = turnIdx(mc::gm::drumKitIndex(tr.program), val, isRel, 0, static_cast<int>(mc::gm::DRUM_KIT_COUNT) - 1);
    tr.program = mc::gm::DRUM_KITS[k];
    voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
    showPopup("Drum Kit", mc::gm::drumKitName(tr.program));
  }

  // Top row "channel" pads: group color, bright when selected, flashing on note activity.
  void renderTrackRow(ux::Rgb* row, uint32_t nowMs, uint8_t selectedMask) {
    for (uint8_t t = 0; t < 8; ++t) {
      bool sel = (selectedMask >> t) & 1U;
      row[t] = ux::channelPad(trackColor(t), sel, trackActivity(t, nowMs));
      if (seq.isTrackEffectivelyMuted(t) && !sel) row[t] = ux::scaled(ux::RED, 30);
    }
  }

  Outputs& outputs;
  mc::voice::Voices& voices;
  Sequencer& seq;
  mc::gear::Sam2695& synth;
  mc::gear::LiveTrakL6max& l6;
  volatile uint32_t lastSurfaceMs = 0;
  uint32_t keysHeld[4] = {};
  volatile bool seenSurface = false;
  mc::TransposeEngine& transpose;
  mc::surface::LaunchkeyMk4& lk;
  mc::EventLoopPlayer* cellsPlayer = nullptr;
  mc::ParamRegistry*   paramReg    = nullptr;
  ProgramFn programFn  = nullptr;
  void*     programCtx = nullptr;

  // --- Navigation state ---
  mc::surface::Nav<ux::BankDef, ux::BANK_COUNT, ux::MODE_COUNT> nav{ux::BANKS};  // mode, bank per mode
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

  // --- Performance FX: the FX page keeps its own (pages/fx.h) ---
  uint8_t cellsLoopBars = 0; // Cells encoder 2 loop window (0 = off)

  // Pad-tag for TapHold actions
  enum Tag : uint8_t { TAG_MUTE = 1, TAG_SOLO, TAG_FX, TAG_CELLS_MUTE };

  // Keys played live: each release where its press went (microcell/keys/live.h)
  mc::keys::LiveKeys liveKeys{voices};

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

};

}  // namespace brain
}  // namespace mc
