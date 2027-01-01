#pragma once
#include <cstdlib>
#include "surface_core.h"
#include "pages/track_play.h"
#include "pages/mixer.h"
#include "pages/fx.h"
#include "pages/track_config.h"
#include "pages/steps.h"
#include "pages/euclid.h"
#include "pages/cells.h"
#include "pages/global.h"
#include "pages/scenes.h"

namespace mc {
namespace brain {

// Launchkey Mini MK4 surface controller.
// The grammar (modes, banks, pad layouts, context layers, guards) is declared in ux/surface_map.h;
// this class routes every input through that table:  input -> current BankDef -> its page.
class Surface : public Core, public mc::surface::Lk4Handler {
public:
  Surface(Outputs& o, Sequencer& s, mc::surface::LaunchkeyMk4& lkCard) : Core(o, s, lkCard) { nav.show(ux::BANKS_WITHOUT_SONGS); }

  // The song playing, on the Scenes bank, which is there from then on: a device that plays songs gives it once.
  void attachScenes(SceneDeck* deck) {
    scenes.attach(deck);
    nav.show(ux::BANK_COUNT);
  }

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
    if (!shiftHeld && hwMode == hwEncModeFor(nav.mode() == Mode::Global ? nav.previousMode() : nav.mode())) return;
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
      enterMode(nav.mode() == Mode::Global ? nav.previousMode() : Mode::Global, false);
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
    selectBank(static_cast<uint8_t>((nav.indexInMode() + 1) % nav.count()));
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

  void fillActiveEncValues(char out[8][6]) const {
    for (int i = 0; i < 8; ++i) snprintf(out[i], 6, "-");
    page().values(out);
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
    nav.enter(m);
    settleLayout();
    if (syncHardware) syncLaunchkeyEncMode();
    showEncBankGrid();
    padsDirty = statDirty = true;
  }

  void selectBank(uint8_t idx) {
    nav.select(idx);
    settleLayout();
    showEncBankGrid();
    padsDirty = statDirty = true;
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
        steps.clearHeldStep();
        return;
      }
      if (def().pads == Pads::Euclid && euLanesView && heldPad >= 0) {
        euclid.clearHeldEuclidLane();
        return;
      }
      funcHeld = true;
      funcComboUsed = false;
      funcCopySourceStep = -1;
      funcCopySourceTrack = -1;
      if (def().pads == Pads::Steps && !contextHeld) showPopup("COPY: Tap Src", "PadDn=Dup 16->32");
      else if (def().pads == Pads::TrackPlay) showPopup("COPY: Tap Src", "then tap dst track");
      else if (def().pads == Pads::Euclid && !euLanesView) showPopup("Func + Stp knob", "= Lane Rate");
      else if (def().pads == Pads::Scenes) showPopup("Func + Pad", contextHeld ? "Clip before" : "The other way");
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

  // Enc ▲/▼: bank within mode · Shift = prev/next mode (incl. Global)
  void onEncNav(int dir) {
    if (shiftHeld) {
      int m = constrain(static_cast<int>(nav.mode()) + dir, 0, ux::MODE_COUNT - 1);
      enterMode(static_cast<Mode>(m));
      return;
    }
    int b = static_cast<int>(activeBankIndex()) + dir;
    if (b < 0 || b >= nav.count()) {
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
      case ux::PadPage::Preset:   trackPlay.stepPreset(activeTrack, dir); break;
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
      case ux::PadPage::ScenePage: scenes.turnPage(dir); break;
      case ux::PadPage::None: break;
    }
    padsDirty = statDirty = true;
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
    page().press(idx, vel);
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
    page().release(idx);
  }

  void onContextPad(uint8_t idx) {
    switch (def().context) {
      case ux::Context::MixerTools:  mixer.onMixerTool(idx); break;
      case ux::Context::StepTools:   onSequenceContextPad(idx); break;
      case ux::Context::EuclidView:  break;
      case ux::Context::CellsTools:
        if (idx == ux::pad::TOOL_CUE_RESET && cellsPlayer) {
          cellsPlayer->resetCue();
          cellsLoopBars = 0;
          showPopup("Cells", "Cue Reset");
        }
        break;
      case ux::Context::SceneTools: scenes.onTool(idx); break;
      case ux::Context::None: break;
    }
    padsDirty = statDirty = true;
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

  // ===========================================================================================
  // Keybed (USB port 0): keys, pitch, mod, sustain, Custom 1-4 pass-through, native Drum pads
  // ===========================================================================================
  void handleKeybedPort(const mc::MidiMsg& ev, uint8_t type) {
    noteKey(ev);
    bool isNote = (type == 0x90 || type == 0x80);
    // A step being edited (a screen holds it or shows its details): a key toggles its note there
    if (type == 0x90 && ev.data2 > 0 && editStep >= 0 && toggleEditNote(ev)) return;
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
        liveKeys.sound(tr.bus, tr.midiCh, key, vel);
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
          liveKeys.sound(bass.bus, bass.midiCh, key, vel);
        }
        return;
      }

      // C. Drum track in a step view: playing a GM drum key selects that lane.
      //    Melodic Euclid lane (or held lane pad): keys set the lane's notes (chord = together).
      if ((def().pads == Pads::Steps || def().pads == Pads::Euclid) && isDrumSeqTrack()) {
        int8_t dIdx = drumPadIndexForNote(key);
        if (dIdx >= 0) {
          if (def().pads == Pads::Euclid) euclid.selectEuclidLane(static_cast<uint8_t>(dIdx));
          else selectDrumLane(static_cast<uint8_t>(dIdx));
        }
      } else if (euclid.euclidTakesKeys()) {
        euclid.enterEuclidKey(key, vel);
      }

      // D. Live recording
      if (seq.isRecording() && seq.isPlaying()) {
        seq.addStepNote(activeTrack, tr.curStep, key, vel);
        padsDirty = true;
      }

      // E. Play the active track
      liveKeys.play(tr.bus, tr.midiCh, key, vel);
      return;
    }

    if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
      uint8_t key = ev.data1 & 0x7F;
      euEntryKeys[key >> 5] &= ~(1UL << (key & 31));
      liveKeys.release(key, ev.data2);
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
        liveKeys.pedal(tr.bus, tr.midiCh, ev.data2);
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
      steps.applyStepPLockEncoder(stepIndex(static_cast<uint8_t>(heldPad)), enc, val, isRel);
      return;
    }
    if (d.pads == Pads::MixerStrip && heldPad >= 0 && heldPad < 8) {
      mixer.applyMixerStripEncoder(static_cast<uint8_t>(heldPad), enc, val, isRel);
      return;
    }
    if (d.guard == ux::Guard::HoldTrackPad && !(heldPad >= 0 && heldPad < 8)) {
      previewEncoder(enc, "Hold track pad");
      return;
    }

    page().turn(enc, val, isRel);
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
      for (uint8_t li = 0; li < euclidLaneCount(); ++li) sig |= static_cast<uint32_t>(euclid.euclidLaneActivity(li, nowMs) >> 5) << (li * 2);
      if (sig != activitySig) {
        activitySig = sig;
        padsDirty = true;
      }
    }
    if (p == Pads::Scenes) {
      const uint32_t look = scenes.look(nowMs);
      if (look != activitySig) {
        activitySig = look;
        padsDirty = statDirty = lcdDirty = true;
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
      page().render(px, 16, nowMs);
    }
    for (uint8_t i = 0; i < 16; ++i) lk.setPadRgb(i, px[i].r, px[i].g, px[i].b);
    lk.commitPads();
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
      case ux::Context::SceneTools: scenes.renderTools(px, nowMs); break;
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

    bool encUp = shiftHeld ? (nav.mode() != Mode::Tracks) : (activeBankIndex() > 0);
    bool encDn = shiftHeld ? (nav.mode() != Mode::Global) : (activeBankIndex() + 1 < nav.count());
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
        case ux::PadPage::ScenePage: padUp = scenes.canPage(-1); padDn = scenes.canPage(1); break;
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
      case Pads::Scenes: scenes.lines(line1, sizeof(line1), line2, sizeof(line2)); break;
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

  // A touch screen's way to the pages (fifth): a pad of a bank's page pressed or released, as the
  // Launchkey's pad would be while that bank is shown; the bank shown does not change.
  void touchPad(ux::Bank b, uint8_t pad, bool down, uint8_t vel = 100) {
    auto& p = *bankPages[static_cast<uint8_t>(b)];
    if (down) p.press(pad, vel);
    else p.release(pad);
    padsDirty = statDirty = true;
  }
  uint8_t fxOnMask() const { return fx.onMask(); }
  uint8_t fxTargetMask() const { return fx.targetMask(); }
  // The value a performance effect holds a track's sound at (-1 it doesn't), and its roll taken up again
  // after another's.
  int fxHolds(uint8_t f, uint8_t track) const { return fx.holds(f, track); }
  void fxRollAgain() { fx.rollAgain(); }

  // A bank's encoder turned by `delta` detents, one relative turn each as the Launchkey sends them
  // (many of the pages step by one whatever a turn's size), the bank shown unchanged. The
  // Euclid bank's own way: `lanesView` picks the all-lanes encoders (global probability, accent, a new
  // lane's defaults) over the selected lane's, `rate` the selected lane's rate (Func + its Steps knob).
  void touchTurn(ux::Bank b, uint8_t enc, int delta, bool lanesView = false, bool rate = false) {
    if (b == ux::Bank::Euclid) {
      const bool view = euLanesView, func = funcHeld, combo = funcComboUsed, mod = heldPadUsedAsMod;
      const int8_t held = heldPad;
      euLanesView = lanesView;
      funcHeld = rate;
      heldPad = -1;
      for (int i = 0; i < std::abs(delta); ++i) euclid.turn(rate ? 1 : enc, delta > 0 ? 1 : -1, true);
      euLanesView = view;
      funcHeld = func;
      funcComboUsed = combo;
      heldPadUsedAsMod = mod;
      heldPad = held;
    } else {
      for (int i = 0; i < std::abs(delta); ++i) bankPages[static_cast<uint8_t>(b)]->turn(enc, delta > 0 ? 1 : -1, true);
    }
    statDirty = lcdDirty = true;
  }
  // What a bank's encoders show (the controller's screen grid), and the Euclid bank's in either view.
  void bankValues(ux::Bank b, char out[8][6], bool lanesView = false) {
    for (int i = 0; i < 8; ++i) out[i][0] = 0;
    const bool view = euLanesView;
    if (b == ux::Bank::Euclid) euLanesView = lanesView;
    bankPages[static_cast<uint8_t>(b)]->values(out);
    euLanesView = view;
  }

  // Steps by touch: a step toggled as a tap on its pad (a drum track's selected lane), a step's
  // lock turned (Pitch, Vel, Gate, Prob, Cut, Res, FX, Ratchet, as when it is held), its locks or
  // the whole step cleared, a drum lane chosen, and the pattern's tools. A screen shows what a step
  // switched off keeps, so nothing here loses it: switched on again, the step is as it was.
  void touchStep(uint8_t step) {
    char title[22];
    if (isDrumSeqTrack()) {
      const bool back = !seq.track(activeTrack).steps[step & 0x1F].active && seq.stepKeepsNote(activeTrack, step, selectedDrumNote());
      if (back) seq.setStepOn(activeTrack, step, true, selectedDrumNote());
      const bool on = back || seq.editStepNote(activeTrack, step, selectedDrumNote(), 105);
      snprintf(title, sizeof(title), "S%02d %s", step + 1, selectedDrumName());
      showPopup(title, on ? "ON" : "OFF");
    } else {
      touchStepOn(step, !seq.track(activeTrack).steps[step & 0x1F].active);
    }
    padsDirty = statDirty = true;
  }
  // A step on or off as a whole (a drum step with all its drums), keeping what it holds.
  void touchStepOn(uint8_t step, bool on) {
    char title[22];
    seq.setStepOn(activeTrack, step, on, isDrumSeqTrack() ? selectedDrumNote() : seq.track(activeTrack).defaultNote);
    snprintf(title, sizeof(title), "Step %d", step + 1);
    showPopup(title, on ? "Active" : "Off");
    padsDirty = statDirty = true;
  }
  // A step whose notes the keys toggle instead of playing them (a screen holds the step or shows its
  // details), -1 none: the keybed's keys toggle a melodic step's sounding notes (its pitch offset
  // taken off), the drum pads (channel 10) a drum step's; each toggled note sounds while its key is
  // held. How many it has toggled since it was set tells a screen whether the hold edited notes.
  void setEditStep(int8_t step) {
    editStep = step < 32 ? step : static_cast<int8_t>(-1);
    editToggles = 0;
  }
  int8_t editingStep() const { return editStep; }
  uint8_t editToggleCount() const { return editToggles; }

  // A lock on a rest makes it a step; a step switched off that keeps its notes stays off, its locks
  // set for when it is on.
  void touchStepLock(uint8_t step, uint8_t enc, int delta) {
    const bool wake = seq.stepNoteCount(activeTrack, step) == 0;
    for (int i = 0; i < std::abs(delta); ++i) steps.applyStepPLockEncoder(step & 0x1F, enc & 7, delta > 0 ? 1 : -1, true, wake);
  }
  // A step's notes moved a semitone at a time (a chord as a whole), as a touch screen drags it.
  void touchStepNote(uint8_t step, int delta) {
    if (!delta || !seq.track(activeTrack).steps[step & 0x1F].active) return;
    seq.shiftStepNotes(activeTrack, step & 0x1F, delta);
    char title[20], val[8] = "---";
    const int16_t fn = seq.stepFirstNote(activeTrack, step & 0x1F);
    if (fn >= 0) mc::music::formatNote(static_cast<uint8_t>(fn), val, sizeof(val));
    snprintf(title, sizeof(title), "S%02d NOTE", (step & 0x1F) + 1);
    showPopup(title, val);
    padsDirty = true;
  }
  void touchClearStep(uint8_t step, bool whole) {
    char title[20];
    snprintf(title, sizeof(title), "STP %02d", step + 1);
    if (!whole) {
      seq.clearStepLocks(activeTrack, step);
      showPopup(title, "Locks Cleared");
    } else {
      seq.clearStepNotes(activeTrack, step);
      seq.withLock([&]() {
        seq.track(activeTrack).steps[step & 0x1F].active = false;
        seq.track(activeTrack).steps[step & 0x1F].tieSteps = 1;
      });
      showPopup(title, "Step Cleared");
    }
    padsDirty = true;
  }
  void touchDrumLane(uint8_t lane) {
    selectDrumLane(lane & 0x0F);
    const Track& tr = seq.track(activeTrack);
    voices.noteOn(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[lane & 0x0F], 100);
    voices.noteOff(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[lane & 0x0F], 0);
  }
  enum class Tool : uint8_t { ClearPattern, Duplicate, RotateLeft, RotateRight, ClearLane, EuclidClearLane, CellsCueReset };
  void touchTool(Tool t) {
    char msg[24];
    switch (t) {
      case Tool::ClearPattern:
        seq.clearTrackPattern(activeTrack);
        snprintf(msg, sizeof(msg), "T%d %s", activeTrack + 1, seq.track(activeTrack).label);
        showPopup("Pattern Cleared", msg);
        break;
      case Tool::Duplicate: seq.duplicatePage1To2(activeTrack); showPopup("Page Duplicate", "1-16 -> 17-32"); break;
      case Tool::RotateLeft: seq.rotatePattern(activeTrack, -1); showPopup("Pattern Rotate", "<< Left"); break;
      case Tool::RotateRight: seq.rotatePattern(activeTrack, 1); showPopup("Pattern Rotate", "Right >>"); break;
      case Tool::ClearLane:
        if (!isDrumSeqTrack()) return;
        seq.eraseNoteLane(activeTrack, selectedDrumNote());
        showPopup("Lane Cleared", selectedDrumName());
        break;
      case Tool::EuclidClearLane: {
        seq.clearEuclidLane(activeTrack, euclidLaneIdx());
        char name[20];
        euclidLaneName(euclidLaneIdx(), name, sizeof(name));
        showPopup(name, "Lane Cleared");
        break;
      }
      case Tool::CellsCueReset:
        if (!cellsPlayer) return;
        cellsPlayer->resetCue();
        cellsLoopBars = 0;
        showPopup("Cells", "Cue Reset");
        break;
    }
    padsDirty = statDirty = lcdDirty = true;
  }

  // Euclid by touch: a lane chosen (its steps shown), a step of it flipped, a lane muted.
  void touchEuclidLane(uint8_t lane) { euclid.selectEuclidLane(lane); }
  void touchEuclidFlip(uint8_t step) { euclid.flipEuclidStep(step); }
  void touchEuclidMute(uint8_t lane) { euclid.toggleEuclidLaneMute(lane); }

  // A bar of the Cells piece pressed (jumps there and loops it while held) or let go (plays on).
  void touchCellsBar(uint32_t bar, bool down) {
    barPage = static_cast<uint8_t>(bar / 8);
    if (down) cells.press(static_cast<uint8_t>(8 + bar % 8), 100);
    else cells.release(static_cast<uint8_t>(8 + bar % 8));
  }

  // The page each bank shows (ux::Bank order).
  mc::surface::Page& page() const { return *bankPages[static_cast<uint8_t>(currentBank())]; }

private:
  int8_t editStep = -1;
  uint8_t editToggles = 0;

  // A key's note toggled on the step being edited, sounding while held; false when it is not for it
  // (a drum pad on a melodic track), and the key does what it always does.
  bool toggleEditNote(const mc::MidiMsg& ev) {
    const bool pad = (ev.status & 0x0F) == 9, drums = isDrumSeqTrack();
    if (pad && !drums) return false;
    const Track& tr = seq.track(activeTrack);
    const uint8_t step = static_cast<uint8_t>(editStep), key = ev.data1 & 0x7F, vel = ev.data2 & 0x7F;
    const int stored = drums ? key : key - tr.steps[step].pitchOff;
    if (stored < 0 || stored > 127) return true;
    const bool on = seq.editStepNote(activeTrack, step, static_cast<uint8_t>(stored), vel);
    ++editToggles;
    char title[20], val[24], nb[8];
    mc::music::formatNote(key, nb, sizeof(nb));
    snprintf(title, sizeof(title), "STP %02d", step + 1);
    snprintf(val, sizeof(val), "%s %s", nb, on ? "on" : "off");
    showPopup(title, val);
    padsDirty = statDirty = true;
    if (pad) voices.noteOn(tr.bus, tr.midiCh, key, vel);  // let go as a drum pad is (handleNativeDrumPad)
    else liveKeys.sound(tr.bus, tr.midiCh, key, vel);     // let go as a key is (liveKeys.release)
    return true;
  }

  TrackPlayPage trackPlay{*this};
  MixerPage mixer{*this};
  FxPage fx{*this};
  TrackConfigPage trackConfig{*this};
  StepsPage steps{*this};
  EuclidPage euclid{*this};
  CellsPage cells{*this};
  GlobalPage global{*this};
  ScenesPage scenes{*this};
  mc::surface::Page* const bankPages[ux::BANK_COUNT] = {&trackPlay, &trackPlay, &mixer, &mixer, &fx,
                                                         &trackConfig, &steps, &euclid, &cells, &global, &scenes};
};

}  // namespace brain
}  // namespace mc
