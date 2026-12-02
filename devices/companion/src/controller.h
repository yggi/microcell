#pragma once
#include <Arduino.h>
#include <cstring>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/usb_midi_host.h>
#include "gm_names.h"
#include "launchkey_mk4.h"
#include "midi_router.h"
#include "scales.h"
#include "sequencer.h"

class SynthController {
public:
  enum class Workspace : uint8_t { TrackMix = 0, Sequencer = 1, Euclidean = 2, DrumPads = 3 };
  enum class EncMode   : uint8_t { Plugin = 0, Mixer = 1, Sends = 2, Transport = 3 };

  SynthController(MidiRouter& r, Sequencer& s, mc::UsbMidiHost& u)
      : router(r), seq(s), synth(r.synth()), transpose(s.transposer()), usb(u) {}

  void onUsbConnected() {
    const uint8_t dawOn[3] = {0x9F, lk4::DAW_MODE_NOTE, 0x7F};
    usb.send(lk4::DAW_PORT, dawOn, sizeof(dawOn));
    for (int i = 0; i < 25; ++i) {
      usb.task();
      delay(1);
    }
    const uint8_t relEnc[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x7F};
    usb.send(lk4::DAW_PORT, relEnc, sizeof(relEnc));

    // Disable raw numeric auto-popups on encoder targets 0x15..0x1C (Bit 6 = 0)
    uint8_t buf[16];
    for (uint8_t i = 0; i < 8; ++i) {
      usb.send(lk4::DAW_PORT, buf,
               lk4::buildDisplayConfig(buf, lk4::DISP_ENCODER_BASE + i, lk4::DISP_CFG_2LINE));
    }

    dawActive = true;
    triedAltRel = false;
    padCacheValid = false;
    btnCacheValid = false;
    shiftHeld = false;
    funcHeld = false;
    funcComboUsed = false;
    heldPad = -1;
    inCustomEncMode = false;
    snprintf(lastLabel, sizeof(lastLabel), "DAW Connected");
    snprintf(lastValue, sizeof(lastValue), "T%d:%s Ready", activeTrack + 1,
             seq.track(activeTrack).label);
    padsDirty = statDirty = popupDirty = lcdDirty = true;
    mc::logPrintf("USB MIDI connected -> DAW mode + RelEnc active");
  }

  void onUsbDisconnected() {
    dawActive = false;
    triedAltRel = false;
    padCacheValid = false;
    btnCacheValid = false;
    shiftHeld = false;
    funcHeld = false;
    heldPad = -1;
    releaseAllLiveNotes();
    snprintf(lastLabel, sizeof(lastLabel), "Waiting USB...");
    snprintf(lastValue, sizeof(lastValue), "Plug Launchkey");
    lcdDirty = true;
    mc::logPrintf("USB MIDI disconnected");
  }

  void cycleWorkspace() {
    workspace = static_cast<Workspace>((static_cast<uint8_t>(workspace) + 1) % 4);
    heldPad = -1;
    showPopup("Workspace", workspaceLongName());
    padsDirty = statDirty = lcdDirty = true;
  }

  void cyclePage() {
    if (encMode == EncMode::Plugin) {
      pluginSubPage = (pluginSubPage + 1) & 1;
      showPopup("Plug-in Page", pluginSubPage == 0 ? "Sound & Mix" : "Tone & Env");
    } else if (encMode == EncMode::Mixer) {
      mixerBank = (mixerBank + 1) & 1;
      showPopup("Mixer Bank", mixerBank == 0 ? "L6max (Bus B)" : "SAM/Tracks");
      padsDirty = true;
    } else {
      encMode = static_cast<EncMode>((static_cast<uint8_t>(encMode) + 1) % 4);
      syncLaunchkeyEncMode();
      showPopup("Enc Mode", encModeLongName());
      padsDirty = true;
    }
    statDirty = lcdDirty = true;
  }

  void triggerPanic() {
    releaseAllLiveNotes();
    seq.panic();
    showPopup("MIDI Panic", "All Notes Off");
    padsDirty = true;
    mc::logPrintf("MIDI Panic triggered");
  }

  void notifyWifiState(bool enabled, const char* info) {
    showPopup(enabled ? "Wi-Fi ON" : "Wi-Fi OFF", info);
    statDirty = true;
  }

  void notifyExternalConfigChanged() {
    padsDirty = statDirty = lcdDirty = true;
  }

  bool consumeWifiToggleRequest() {
    bool req = wifiToggleReq;
    wifiToggleReq = false;
    return req;
  }

  void handleMidi(const mc::MidiMsg& ev) {
    router.markUsbActivity(millis());
    const uint8_t type = ev.type();

    // 1. Hot-path real-time keyboard / custom-mode routing (Port 0)
    if (ev.port == lk4::MIDI_PORT) {
      handleKeybedPort(ev, type);
      return;
    }

    // 2. DAW Port (Port 1): Channel 7 Feature Reports (Shift / Encoder Mode)
    if (ev.status == lk4::FEATURE_CC_STATUS) {
      if (ev.data1 == lk4::FEATURE_SHIFT_CC) {
        bool nowShift = (ev.data2 > 0);
        if (nowShift != shiftHeld) {
          shiftHeld = nowShift;
          padsDirty = true;
        }
      } else if (ev.data1 == lk4::FEATURE_ENC_MODE_CC) {
        handleLaunchkeyEncModeReport(ev.data2);
      }
      return;
    }

    // 3. DAW Port (Port 1): Pads (Notes on Ch 1)
    if (ev.isNoteOn()) {
      handleDawPadPress(ev.data1, ev.data2);
      return;
    }
    if (ev.isNoteOff()) {
      handleDawPadRelease(ev.data1);
      return;
    }

    // 4. DAW Port (Port 1): Relative/Absolute Encoders on Ch 16 (0xBF)
    if (ev.status == 0xBF) {
      if (ev.data1 >= lk4::ENCODER_REL_CC_START && ev.data1 <= lk4::ENCODER_REL_CC_END) {
        uint8_t encIdx = ev.data1 - lk4::ENCODER_REL_CC_START;
        int delta = static_cast<int>(ev.data2) - 64;
        if (delta != 0) dispatchEncoder(encIdx, delta, true);
        return;
      }
      if (ev.data1 >= lk4::ENCODER_ABS_CC_START && ev.data1 <= lk4::ENCODER_ABS_CC_END) {
        if (!triedAltRel) {
          triedAltRel = true;
          const uint8_t relEncAlt[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x01};
          usb.send(lk4::DAW_PORT, relEncAlt, sizeof(relEncAlt));
          mc::logPrintf("Abs encoder CC seen; retried B6 45 01");
        }
        uint8_t encIdx = ev.data1 - lk4::ENCODER_ABS_CC_START;
        dispatchEncoder(encIdx, ev.data2, false);
        return;
      }
    }

    // 5. DAW Port (Port 1): Control Buttons (Ch 1 0xB0 or Ch 16 0xBF)
    if (ev.status == 0xB0 || ev.status == 0xBF) {
      handleDawButton(ev.data1, ev.data2);
    }
  }

  void updateUi(uint32_t nowMs) {
    if (seq.consumePlayheadDirty()) {
      if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
        padsDirty = true;
      }
      lcdDirty = true;
    }

    if (!dawActive) return;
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
  bool isDawActive() const { return dawActive; }
  Workspace currentWorkspace() const { return workspace; }
  EncMode currentEncMode() const { return encMode; }
  uint8_t activeTrackIdx() const { return activeTrack; }
  uint8_t activeStepBank() const { return stepBank; }
  uint8_t activeMixerBank() const { return mixerBank; }
  uint8_t activeL6StripIdx() const { return lastL6Idx; }
  uint8_t activePluginSubPage() const { return pluginSubPage; }
  const char* lastDrumName() const { return lastDrumHitName; }
  uint8_t lastDrumVel() const { return lastDrumHitVel; }
  const char* lastParamLabel() const { return lastLabel; }
  const char* lastParamValue() const { return lastValue; }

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
    switch (encMode) {
      case EncMode::Plugin:    return pluginSubPage == 0 ? "PLG1" : "PLG2";
      case EncMode::Mixer:     return mixerBank == 0 ? "L6M" : "MIX";
      case EncMode::Sends:     return "SND";
      case EncMode::Transport: return "TRN";
    }
    return "PLG1";
  }

  const char* encModeLongName() const {
    switch (encMode) {
      case EncMode::Plugin:    return "Plug-in";
      case EncMode::Mixer:     return "Mixer";
      case EncMode::Sends:     return "Sends / FX";
      case EncMode::Transport: return "Transport";
    }
    return "Plug-in";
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
  Sam2695& synth;
  TransposeEngine& transpose;
  mc::UsbMidiHost& usb;

  Workspace workspace = Workspace::TrackMix;
  EncMode   encMode   = EncMode::Plugin;
  uint8_t   activeTrack   = 0; // 0..7 (Tracks 1..8)
  uint8_t   pluginSubPage = 0; // 0: Sound, 1: Tone
  uint8_t   mixerBank     = 0; // 0: L6max (Bus B), 1: SAM/Tracks
  uint8_t   stepBank      = 0; // 0: Steps 1-16, 1: Steps 17-32
  uint8_t   lastL6Idx     = 0; // 0..7 last touched L6max strip

  bool dawActive       = false;
  bool triedAltRel     = false;
  bool shiftHeld       = false;
  bool funcHeld        = false;
  bool funcComboUsed   = false;
  bool inCustomEncMode = false;
  bool wifiToggleReq   = false;

  int8_t heldPad           = -1; // 0..15 or -1
  bool   heldPadUsedAsMod  = false;
  bool   stepRecCleared    = false;

  // Stuck-note & sustain tracking for live keybed playing
  struct LiveVoice {
    BusRoute bus = BusRoute::BusA_Sam;
    uint8_t  ch  = 0; // 0 = inactive
    uint8_t  note = 0;
  };
  LiveVoice heldKeys[128];
  LiveVoice sustainVoice;
  LiveVoice auditionVoice;

  uint8_t padRgbCache[16][3] = {};
  bool    padCacheValid = false;
  uint8_t btnLedCache[4][2] = {}; // [slot]{status, color} for Play, Rec, '>', Func
  bool    btnCacheValid = false;

  bool     padsDirty  = false;
  bool     statDirty  = false;
  bool     popupDirty = false;
  bool     lcdDirty   = true;
  uint32_t lastOledMs = 0;

  char    lastLabel[24]       = "Waiting USB...";
  char    lastValue[24]       = "Plug Launchkey";
  char    lastDrumHitName[18] = "Standard Kit";
  uint8_t lastDrumHitVel      = 0;

  static uint8_t clamp7(int v) { return static_cast<uint8_t>(constrain(v, 0, 127)); }

  static int8_t padIndexFromNote(uint8_t note) {
    for (uint8_t i = 0; i < 8; ++i) {
      if (note == lk4::PAD_TOP_ROW[i]) return static_cast<int8_t>(i);
      if (note == lk4::PAD_BOT_ROW[i]) return static_cast<int8_t>(8 + i);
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
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", val);
    popupDirty = true;
    lcdDirty = true;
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
    const uint8_t msg[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_MODE_CC, hwMode};
    usb.send(lk4::DAW_PORT, msg, sizeof(msg));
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
    showPopup("Enc Mode", encModeLongName());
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
        if (!stepRecCleared) {
          seq.clearStepNotes(activeTrack, stepIdx);
          stepRecCleared = true;
        }
        heldPadUsedAsMod = true;
        seq.addStepNote(activeTrack, stepIdx, key, vel);
        char nBuf[8], title[20];
        music::formatNote(key, nBuf, sizeof(nBuf));
        snprintf(title, sizeof(title), "STP %02d REC", stepIdx + 1);
        char val[24];
        snprintf(val, sizeof(val), "%s (%d notes)", nBuf, seq.stepNoteCount(activeTrack, stepIdx));
        showPopup(title, val);
        padsDirty = true;
        // Audition the note live too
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
        // Optional Bass-Follow Split: route key directly to Track 1 (SAM Bass)
        if (transpose.bassFollowSplit) {
          const Track& bass = seq.track(0);
          router.noteOn(bass.bus, bass.midiCh, key, vel);
          heldKeys[key] = {bass.bus, bass.midiCh, key};
        }
        return;
      }

      // C. Real-time Sequencer Live Recording when Record is armed & playing
      if (seq.isRecording() && seq.isPlaying()) {
        seq.addStepNote(activeTrack, tr.curStep, key, vel);
        padsDirty = true;
      }

      // D. Normal real-time voice play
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
      // Custom Modes 1-4 pass straight through to Bus C on their native MIDI channel
      if (inCustomEncMode && ev.data1 != 1 && ev.data1 != 64) {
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
  void handleDawButton(uint8_t cc, uint8_t val) {
    bool pressed = (val > 0);
    if (cc == lk4::BTN_FUNC) {
      if (pressed) {
        if (shiftHeld) {
          triggerPanic();
          funcComboUsed = true;
          funcHeld = false;
          return;
        }
        // Hold Step Pad + tap Func -> Clear step P-locks
        if (workspace == Workspace::Sequencer && heldPad >= 0) {
          uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + heldPad);
          seq.clearStepLocks(activeTrack, stepIdx);
          heldPadUsedAsMod = true;
          char title[20];
          snprintf(title, sizeof(title), "STP %02d", stepIdx + 1);
          showPopup(title, "P-Locks Cleared");
          padsDirty = true;
          return;
        }
        funcHeld = true;
        funcComboUsed = false;
      } else {
        if (funcHeld && !funcComboUsed) {
          handleFuncContextTap();
        }
        funcHeld = false;
        funcComboUsed = false;
      }
      return;
    }

    if (!pressed) return;

    switch (cc) {
      case lk4::BTN_SCENE_GT: // '>' button
        if (shiftHeld) {
          workspace = Workspace::TrackMix;
          heldPad = -1;
          showPopup("Workspace", "Track / Mix");
          padsDirty = statDirty = true;
        } else {
          cycleWorkspace();
        }
        break;

      case lk4::BTN_ENC_UP:
      case lk4::BTN_ENC_DOWN:
        cyclePage();
        break;

      case lk4::BTN_PAD_UP:
      case lk4::BTN_PAD_DOWN: {
        int dir = (cc == lk4::BTN_PAD_UP) ? -1 : 1;
        if (shiftHeld) {
          // Shift + Pad ▲/▼ -> Horizontal track step (wraps 1..8)
          activeTrack = static_cast<uint8_t>((activeTrack + 8 + dir) % 8);
          char title[20];
          snprintf(title, sizeof(title), "T%d: %s", activeTrack + 1, seq.track(activeTrack).label);
          showPopup(title, trackPatchName(activeTrack));
          padsDirty = statDirty = true;
        } else if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
          stepBank = (stepBank + 1) & 1;
          showPopup("Step Bank", stepBank == 0 ? "Steps 1-16" : "Steps 17-32");
          padsDirty = statDirty = true;
        } else if (workspace == Workspace::DrumPads) {
          Track& drm = seq.track(3);
          uint8_t curIdx = gm::drumKitIndex(drm.program);
          uint8_t nxtIdx = static_cast<uint8_t>((curIdx + gm::DRUM_KIT_COUNT + dir) % gm::DRUM_KIT_COUNT);
          drm.program = gm::DRUM_KITS[nxtIdx];
          router.setProgram(drm.bus, drm.midiCh, drm.bank, drm.program);
          snprintf(lastDrumHitName, sizeof(lastDrumHitName), "%s", gm::drumKitName(drm.program));
          showPopup("Drum Kit", gm::drumKitName(drm.program));
          statDirty = true;
        } else {
          activeTrack = static_cast<uint8_t>((activeTrack + 8 + dir) % 8);
          char title[20];
          snprintf(title, sizeof(title), "T%d: %s", activeTrack + 1, seq.track(activeTrack).label);
          showPopup(title, trackPatchName(activeTrack));
          padsDirty = statDirty = true;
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

  void handleFuncContextTap() {
    if (workspace == Workspace::TrackMix) {
      Track& tr = seq.track(activeTrack);
      tr.muted = !tr.muted;
      seq.syncTrackMutes();
      showPopup(tr.muted ? "Track Muted" : "Track Active", tr.label);
      padsDirty = true;
    } else if (workspace == Workspace::Euclidean) {
      Track& tr = seq.track(activeTrack);
      tr.euclid.seed = static_cast<uint8_t>((tr.euclid.seed + 1) & 0x7F);
      seq.applyEuclidean(activeTrack);
      char val[16];
      snprintf(val, sizeof(val), "Seed %d", tr.euclid.seed);
      showPopup("Euclidean", val);
      padsDirty = true;
    } else if (workspace == Workspace::Sequencer) {
      Track& tr = seq.track(activeTrack);
      tr.muted = !tr.muted;
      seq.syncTrackMutes();
      showPopup(tr.muted ? "Track Muted" : "Track Active", tr.label);
    } else if (workspace == Workspace::DrumPads) {
      Track& drm = seq.track(3);
      drm.muted = !drm.muted;
      seq.syncTrackMutes();
      showPopup(drm.muted ? "Drums Muted" : "Drums Active", gm::drumKitName(drm.program));
    }
  }

  // --- DAW Pad Press & Release (Port 1, 2x8 RGB Grid) ---
  void handleDawPadPress(uint8_t note, uint8_t vel) {
    int8_t idx = padIndexFromNote(note);
    if (idx < 0) return;

    // Combo: Hold Func + Top Pad 1 -> Toggle Wi-Fi/OTA
    if (funcHeld && idx == 0) {
      funcComboUsed = true;
      wifiToggleReq = true;
      return;
    }

    // --- Workspace 4: Drum Pads (Track 4 SAM Ch 10) ---
    if (workspace == Workspace::DrumPads) {
      Track& drm = seq.track(3);
      uint8_t drumNote = gm::DRUM_PAD_NOTES[idx];
      router.noteOn(drm.bus, drm.midiCh, drumNote, vel);
      if (seq.isRecording() && seq.isPlaying()) {
        seq.addStepNote(3, drm.curStep, drumNote, vel);
      }
      snprintf(lastDrumHitName, sizeof(lastDrumHitName), "%s", gm::DRUM_PAD_NAMES[idx]);
      lastDrumHitVel = vel;
      char vStr[16];
      snprintf(vStr, sizeof(vStr), "Vel %d", vel);
      showPopup(gm::DRUM_PAD_NAMES[idx], vStr);
      heldPad = idx;
      padsDirty = true;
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
      heldPad = idx;
      heldPadUsedAsMod = false;
      stepRecCleared = false;
      padsDirty = true;
      return;
    }

    // --- Workspace 1: Track / Mix ---
    // If Encoder Mode is Mixer: Top Pads = Hold for Channel Strip; Bottom Pads = Mute (Shift = Solo)
    if (encMode == EncMode::Mixer) {
      if (idx < 8) {
        heldPad = idx;
        heldPadUsedAsMod = true;
        char title[20];
        if (mixerBank == 0) {
          lastL6Idx = static_cast<uint8_t>(idx);
          snprintf(title, sizeof(title), "L6M CH%d STRIP", idx + 1);
          showPopup(title, "EQ/Pan/Aux/Lvl");
        } else {
          snprintf(title, sizeof(title), "T%d:%s STRIP", idx + 1, seq.track(idx).label);
          showPopup(title, "Cut/Res/Rel/FX");
        }
        padsDirty = true;
      } else {
        uint8_t chIdx = static_cast<uint8_t>(idx - 8);
        if (mixerBank == 0) {
          lastL6Idx = chIdx;
          if (shiftHeld) {
            router.toggleL6Solo(chIdx);
            char t[20];
            snprintf(t, sizeof(t), "L6M CH%d", chIdx + 1);
            showPopup(t, router.l6Strip(chIdx).solo ? "SOLO ON" : "SOLO OFF");
          } else {
            router.toggleL6Mute(chIdx);
            char t[20];
            snprintf(t, sizeof(t), "L6M CH%d", chIdx + 1);
            showPopup(t, router.l6Strip(chIdx).muted ? "MUTED" : "ACTIVE");
          }
        } else {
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
        }
        padsDirty = true;
      }
      return;
    }

    // Track/Mix Home Base (non-Mixer Encoder Modes)
    if (idx < 8) {
      // Top Pads 1-8: Select Track (and hold for Track Setup drill-down!)
      activeTrack = static_cast<uint8_t>(idx);
      heldPad = idx;
      heldPadUsedAsMod = false;
      const Track& tr = seq.track(activeTrack);
      char title[24];
      snprintf(title, sizeof(title), "T%d:%s [%s]", activeTrack + 1, tr.label,
               busRouteShortName(tr.bus));
      showPopup(title, trackPatchName(activeTrack));
      padsDirty = statDirty = true;
      return;
    }

    // Bottom Pads 9-16 (indices 8..15)
    Track& tr = seq.track(activeTrack);
    switch (idx) {
      case 8:  encMode = EncMode::Plugin;    syncLaunchkeyEncMode(); showPopup("Enc Mode", "Plug-in");   padsDirty = statDirty = true; break;
      case 9:  encMode = EncMode::Mixer;     syncLaunchkeyEncMode(); showPopup("Enc Mode", "Mixer");     padsDirty = statDirty = true; break;
      case 10: encMode = EncMode::Sends;     syncLaunchkeyEncMode(); showPopup("Enc Mode", "Sends/FX");  padsDirty = statDirty = true; break;
      case 11: encMode = EncMode::Transport; syncLaunchkeyEncMode(); showPopup("Enc Mode", "Transport"); padsDirty = statDirty = true; break;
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
        uint8_t n = (tr.midiCh == 10) ? 36 : tr.defaultNote;
        auditionVoice = {tr.bus, tr.midiCh, n};
        router.noteOn(tr.bus, tr.midiCh, n, 110);
        showPopup("Audition", trackPatchName(activeTrack));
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

  void handleDawPadRelease(uint8_t note) {
    int8_t idx = padIndexFromNote(note);
    if (idx < 0) return;

    if (workspace == Workspace::DrumPads) {
      Track& drm = seq.track(3);
      router.noteOff(drm.bus, drm.midiCh, gm::DRUM_PAD_NOTES[idx], 0);
      if (heldPad == idx) {
        heldPad = -1;
        padsDirty = true;
      }
      return;
    }

    if (workspace == Workspace::Sequencer && heldPad == idx) {
      if (!heldPadUsedAsMod) {
        uint8_t stepIdx = static_cast<uint8_t>(stepBank * 16 + idx);
        bool on = seq.toggleStep(activeTrack, stepIdx);
        char title[20];
        snprintf(title, sizeof(title), "Step %d", stepIdx + 1);
        showPopup(title, on ? "Active" : "Off");
      }
      heldPad = -1;
      heldPadUsedAsMod = false;
      stepRecCleared = false;
      padsDirty = true;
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
      padsDirty = true;
    }
  }

  // --- Contextual Encoder Dispatcher ---
  void dispatchEncoder(uint8_t enc, int val, bool isRel) {
    // Priority 1: Hold-Pad Contextual Drill-Downs!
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

    // Priority 2: Workspace-Specific Unheld Encoders (Euclidean / Sequencer)
    if (workspace == Workspace::Euclidean && encMode != EncMode::Mixer && encMode != EncMode::Sends) {
      applyEuclideanEncoder(enc, val, isRel);
      return;
    }
    if (workspace == Workspace::Sequencer && encMode == EncMode::Plugin) {
      applySequencerTrackEncoder(enc, val, isRel);
      return;
    }

    // Priority 3: Active Encoder Mode (Plug-in / Mixer / Sends / Transport)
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
      case 2: // Program
        tr.program = step(tr.program);
        router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
        snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, trackPatchName(tIdx));
        showPopup(title, vBuf);
        statDirty = true;
        break;
      case 3: // Bank MSB
        tr.bank = isRel ? clamp7(static_cast<int>(tr.bank) + (val > 0 ? 1 : -1)) : clamp7(val);
        router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
        snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
        showPopup(title, vBuf);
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
        showPopup("Track Pan", vBuf);
        break;
      case 7: // Track Volume
        tr.volume = step(tr.volume);
        if (!seq.isTrackEffectivelyMuted(tIdx)) router.cc(tr.bus, tr.midiCh, 7, tr.volume);
        snprintf(vBuf, sizeof(vBuf), "%d", tr.volume);
        showPopup("Track Volume", vBuf);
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

    if (pluginSubPage == 0) {
      switch (enc) {
        case 0: // Program
          tr.program = step(tr.program);
          router.setProgram(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, trackPatchName(activeTrack));
          showPopup("Program", vBuf);
          statDirty = true;
          break;
        case 1: // GM Family / Drum Kit (SAM) or Bank MSB (Ext)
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
        case 2: // Volume
          tr.volume = step(tr.volume);
          if (!seq.isTrackEffectivelyMuted(activeTrack)) router.cc(tr.bus, tr.midiCh, 7, tr.volume);
          snprintf(vBuf, sizeof(vBuf), "%d", tr.volume);
          showPopup("Volume", vBuf);
          break;
        case 3: // Pan
          tr.pan = step(tr.pan);
          router.cc(tr.bus, tr.midiCh, 10, tr.pan);
          formatPan(vBuf, sizeof(vBuf), tr.pan);
          showPopup("Pan", vBuf);
          break;
        case 4: // Reverb Send (SAM) or Macro 1 CC 80 (Ext)
          if (isExt) {
            tr.macro1 = step(tr.macro1);
            router.cc(tr.bus, tr.midiCh, 80, tr.macro1);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.macro1);
            showPopup("Macro 1 (CC80)", vBuf);
          } else {
            tr.reverb = step(tr.reverb);
            router.cc(tr.bus, tr.midiCh, 91, tr.reverb);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.reverb);
            showPopup("Reverb Send", vBuf);
          }
          break;
        case 5: // Chorus Send (SAM) or Macro 2 CC 81 (Ext)
          if (isExt) {
            tr.macro2 = step(tr.macro2);
            router.cc(tr.bus, tr.midiCh, 81, tr.macro2);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.macro2);
            showPopup("Macro 2 (CC81)", vBuf);
          } else {
            tr.chorus = step(tr.chorus);
            router.cc(tr.bus, tr.midiCh, 93, tr.chorus);
            snprintf(vBuf, sizeof(vBuf), "%d", tr.chorus);
            showPopup("Chorus Send", vBuf);
          }
          break;
        case 6: // Cutoff (Live SAM2695 CC1/CC2 or Ext CC 74)
          tr.cutoff = step(tr.cutoff);
          router.setFilterCutoff(tr.bus, tr.midiCh, tr.cutoff);
          snprintf(vBuf, sizeof(vBuf), "%d", tr.cutoff);
          showPopup("Cutoff", vBuf);
          break;
        case 7: // Resonance
          tr.resonance = step(tr.resonance);
          router.setFilterResonance(tr.bus, tr.midiCh, tr.resonance);
          snprintf(vBuf, sizeof(vBuf), "%d", tr.resonance);
          showPopup("Resonance", vBuf);
          break;
      }
    } else {
      // Sub-Page 2: Tone / Envelope
      switch (enc) {
        case 0: tr.attack    = step(tr.attack);    router.setAttack(tr.bus, tr.midiCh, tr.attack);       snprintf(vBuf, sizeof(vBuf), "%d", tr.attack);    showPopup("Attack", vBuf); break;
        case 1: tr.decay     = step(tr.decay);     router.setDecay(tr.bus, tr.midiCh, tr.decay);         snprintf(vBuf, sizeof(vBuf), "%d", tr.decay);     showPopup("Decay", vBuf); break;
        case 2: tr.release   = step(tr.release);   router.setRelease(tr.bus, tr.midiCh, tr.release);     snprintf(vBuf, sizeof(vBuf), "%d", tr.release);   showPopup("Release", vBuf); break;
        case 3: tr.glideTime = step(tr.glideTime); router.cc(tr.bus, tr.midiCh, 5, tr.glideTime);        snprintf(vBuf, sizeof(vBuf), "%d", tr.glideTime); showPopup("Glide Time", vBuf); break;
        case 4: tr.vibRate   = step(tr.vibRate);   router.setVibRate(tr.bus, tr.midiCh, tr.vibRate);     snprintf(vBuf, sizeof(vBuf), "%d", tr.vibRate);   showPopup("Vib Rate", vBuf); break;
        case 5: tr.vibDepth  = step(tr.vibDepth);  router.setVibDepth(tr.bus, tr.midiCh, tr.vibDepth);   snprintf(vBuf, sizeof(vBuf), "%d", tr.vibDepth);  showPopup("Vib Depth", vBuf); break;
        case 6: tr.vibDelay  = step(tr.vibDelay);  router.setVibDelay(tr.bus, tr.midiCh, tr.vibDelay);   snprintf(vBuf, sizeof(vBuf), "%d", tr.vibDelay);  showPopup("Vib Delay", vBuf); break;
        case 7: tr.expr      = step(tr.expr);      router.cc(tr.bus, tr.midiCh, 11, tr.expr);            snprintf(vBuf, sizeof(vBuf), "%d", tr.expr);      showPopup("Expression", vBuf); break;
      }
    }
  }

  void applyMixerBankEncoder(uint8_t enc, int val, bool isRel) {
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char title[24], vBuf[16];
    if (mixerBank == 0) {
      lastL6Idx = enc;
      uint8_t lvl = step(router.l6Strip(enc).level);
      router.setL6Level(enc, lvl);
      snprintf(title, sizeof(title), "L6M CH%d LVL", enc + 1);
      snprintf(vBuf, sizeof(vBuf), "%d", lvl);
      showPopup(title, vBuf);
    } else {
      Track& tr = seq.track(enc);
      tr.volume = step(tr.volume);
      if (!seq.isTrackEffectivelyMuted(enc)) router.cc(tr.bus, tr.midiCh, 7, tr.volume);
      snprintf(title, sizeof(title), "T%d:%s VOL", enc + 1, tr.label);
      snprintf(vBuf, sizeof(vBuf), "%d", tr.volume);
      showPopup(title, vBuf);
    }
    padsDirty = true;
  }

  void applyMixerStripEncoder(uint8_t chIdx, uint8_t enc, int val, bool isRel) {
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char title[24], vBuf[24];

    if (mixerBank == 0) {
      lastL6Idx = chIdx;
      const auto& s = router.l6Strip(chIdx);
      switch (enc) {
        case 0: { uint8_t v = step(s.eqHigh); router.setL6EqHigh(chIdx, v); snprintf(title, sizeof(title), "L6M CH%d HI EQ", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showPopup(title, vBuf); break; }
        case 1: { uint8_t v = step(s.eqMid);  router.setL6EqMid(chIdx, v);  snprintf(title, sizeof(title), "L6M CH%d MID EQ", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showPopup(title, vBuf); break; }
        case 2: { uint8_t v = step(s.eqLow);  router.setL6EqLow(chIdx, v);  snprintf(title, sizeof(title), "L6M CH%d LO EQ", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); showPopup(title, vBuf); break; }
        case 3: { uint8_t v = step(s.pan);    router.setL6Pan(chIdx, v);    snprintf(title, sizeof(title), "L6M CH%d PAN", chIdx + 1); formatPan(vBuf, sizeof(vBuf), v); showPopup(title, vBuf); break; }
        case 4: { uint8_t v = step(s.aux1);   router.setL6Aux1(chIdx, v);   snprintf(title, sizeof(title), "L6M CH%d AUX1", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d (MS-70CDR)", v); showPopup(title, vBuf); break; }
        case 5: { uint8_t v = step(s.aux2);   router.setL6Aux2(chIdx, v);   snprintf(title, sizeof(title), "L6M CH%d AUX2", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d (NTS-1)", v); showPopup(title, vBuf); break; }
        case 6: { uint8_t v = step(s.trim);   router.setL6Trim(chIdx, v);   snprintf(title, sizeof(title), "L6M CH%d TRIM", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", v); showPopup(title, vBuf); break; }
        case 7: { uint8_t v = step(s.level);  router.setL6Level(chIdx, v);  snprintf(title, sizeof(title), "L6M CH%d LVL", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", v); showPopup(title, vBuf); break; }
      }
    } else {
      Track& tr = seq.track(chIdx);
      switch (enc) {
        case 0: tr.cutoff    = step(tr.cutoff);    router.setFilterCutoff(tr.bus, tr.midiCh, tr.cutoff);       snprintf(title, sizeof(title), "T%d CUTOFF", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", tr.cutoff); showPopup(title, vBuf); break;
        case 1: tr.resonance = step(tr.resonance); router.setFilterResonance(tr.bus, tr.midiCh, tr.resonance); snprintf(title, sizeof(title), "T%d RES", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.resonance); showPopup(title, vBuf); break;
        case 2: tr.release   = step(tr.release);   router.setRelease(tr.bus, tr.midiCh, tr.release);           snprintf(title, sizeof(title), "T%d REL", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.release); showPopup(title, vBuf); break;
        case 3: tr.pan       = step(tr.pan);       router.cc(tr.bus, tr.midiCh, 10, tr.pan);                   snprintf(title, sizeof(title), "T%d PAN", chIdx + 1);    formatPan(vBuf, sizeof(vBuf), tr.pan); showPopup(title, vBuf); break;
        case 4: tr.reverb    = step(tr.reverb);    router.cc(tr.bus, tr.midiCh, 91, tr.reverb);                snprintf(title, sizeof(title), "T%d REV", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.reverb); showPopup(title, vBuf); break;
        case 5: tr.chorus    = step(tr.chorus);    router.cc(tr.bus, tr.midiCh, 93, tr.chorus);                snprintf(title, sizeof(title), "T%d CHO", chIdx + 1);    snprintf(vBuf, sizeof(vBuf), "%d", tr.chorus); showPopup(title, vBuf); break;
        case 6: tr.expr      = step(tr.expr);      router.cc(tr.bus, tr.midiCh, 11, tr.expr);                  snprintf(title, sizeof(title), "T%d EXPR", chIdx + 1);   snprintf(vBuf, sizeof(vBuf), "%d", tr.expr); showPopup(title, vBuf); break;
        case 7: tr.volume    = step(tr.volume);    if (!seq.isTrackEffectivelyMuted(chIdx)) router.cc(tr.bus, tr.midiCh, 7, tr.volume); snprintf(title, sizeof(title), "T%d VOL", chIdx + 1); snprintf(vBuf, sizeof(vBuf), "%d", tr.volume); showPopup(title, vBuf); break;
      }
    }
  }

  void applySendsEncoder(uint8_t enc, int val, bool isRel) {
    auto& gl = synth.globals();
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char vBuf[24];
    switch (enc) {
      case 0: {
        uint8_t rt = static_cast<uint8_t>(isRel ? constrain(gl.reverbType + (val > 0 ? 1 : -1), 0, 7) : constrain(val / 16, 0, 7));
        router.setReverbType(rt);
        showPopup("SAM Rev Type", gm::REVERB_TYPES[gl.reverbType]);
        break;
      }
      case 1: router.setReverbLevel(step(gl.reverbLevel)); snprintf(vBuf, sizeof(vBuf), "%d", gl.reverbLevel); showPopup("SAM Rev Level", vBuf); break;
      case 2: router.setReverbTime(step(gl.reverbTime));   snprintf(vBuf, sizeof(vBuf), "%d", gl.reverbTime);  showPopup("SAM Rev Time", vBuf); break;
      case 3: {
        uint8_t ct = static_cast<uint8_t>(isRel ? constrain(gl.chorusType + (val > 0 ? 1 : -1), 0, 7) : constrain(val / 16, 0, 7));
        router.setChorusType(ct);
        showPopup("SAM Cho Type", gm::CHORUS_TYPES[gl.chorusType]);
        break;
      }
      case 4: router.setChorusLevel(step(gl.chorusLevel)); snprintf(vBuf, sizeof(vBuf), "%d", gl.chorusLevel); showPopup("SAM Cho Level", vBuf); break;
      case 5: router.setChorusDepth(step(gl.chorusDepth)); snprintf(vBuf, sizeof(vBuf), "%d", gl.chorusDepth); showPopup("SAM Cho Depth", vBuf); break;
      case 6: router.setMasterVolume(step(gl.masterVol));  snprintf(vBuf, sizeof(vBuf), "%d", gl.masterVol);   showPopup("SAM Master Vol", vBuf); break;
      case 7: {
        uint8_t mf = step(router.getCircuitMasterFilter());
        router.sendCircuitMasterFilter(mf);
        snprintf(vBuf, sizeof(vBuf), "%+d (BusC Ch16)", int(mf) - 64);
        showPopup("Circuit MFilter", vBuf);
        break;
      }
    }
  }

  void applyTransportEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    char vBuf[24];
    switch (enc) {
      case 0: { // Tempo BPM (40..240)
        int bpm = isRel ? static_cast<int>(seq.bpm()) + val : (40 + (val * 200) / 127);
        seq.setBpm(static_cast<uint16_t>(constrain(bpm, 40, 240)));
        snprintf(vBuf, sizeof(vBuf), "%u BPM", seq.bpm());
        showPopup("Tempo", vBuf);
        break;
      }
      case 1: { // Global Swing (50..75%)
        int sw = isRel ? static_cast<int>(seq.globalSwing()) + (val > 0 ? 1 : -1) : (50 + (val * 25) / 127);
        seq.setGlobalSwing(static_cast<uint8_t>(constrain(sw, 50, 75)));
        snprintf(vBuf, sizeof(vBuf), "%d%%", seq.globalSwing());
        showPopup("Global Swing", vBuf);
        break;
      }
      case 2: // Track Length (1..32)
        tr.length = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.length) + (val > 0 ? 1 : -1), 1, 32)
                                               : constrain(1 + val / 4, 1, 32));
        snprintf(vBuf, sizeof(vBuf), "%d steps", tr.length);
        showPopup("Track Length", vBuf);
        padsDirty = true;
        break;
      case 3: // Clock Division
        tr.clockDivIdx = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.clockDivIdx) + (val > 0 ? 1 : -1), 0, 5)
                                                    : constrain((val * 6) / 128, 0, 5));
        showPopup("Clock Div", Sequencer::DIV_NAMES[tr.clockDivIdx]);
        break;
      case 4: // Euclidean Steps
        tr.euclid.steps = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.euclid.steps) + (val > 0 ? 1 : -1), 1, 32)
                                                     : constrain(1 + val / 4, 1, 32));
        if (tr.euclid.pulses > tr.euclid.steps) tr.euclid.pulses = tr.euclid.steps;
        seq.applyEuclidean(activeTrack);
        snprintf(vBuf, sizeof(vBuf), "%d steps", tr.euclid.steps);
        showPopup("Euclid Steps", vBuf);
        padsDirty = true;
        break;
      case 5: // Euclidean Pulses
        tr.euclid.pulses = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.euclid.pulses) + (val > 0 ? 1 : -1), 0, tr.euclid.steps)
                                                      : constrain((val * (tr.euclid.steps + 1)) / 128, 0, tr.euclid.steps));
        seq.applyEuclidean(activeTrack);
        snprintf(vBuf, sizeof(vBuf), "%d / %d", tr.euclid.pulses, tr.euclid.steps);
        showPopup("Euclid Pulses", vBuf);
        padsDirty = true;
        break;
      case 6: // Euclidean Rotation
        tr.euclid.rotation = static_cast<uint8_t>(isRel ? (tr.euclid.rotation + tr.euclid.steps + (val > 0 ? 1 : -1)) % tr.euclid.steps
                                                        : (val * tr.euclid.steps) / 128);
        seq.applyEuclidean(activeTrack);
        snprintf(vBuf, sizeof(vBuf), "Rot %d", tr.euclid.rotation);
        showPopup("Euclid Rotate", vBuf);
        padsDirty = true;
        break;
      case 7: { // Transpose Scale
        int maxS = static_cast<int>(ScaleType::Count) - 1;
        int sc = isRel ? constrain(static_cast<int>(transpose.scale) + (val > 0 ? 1 : -1), 0, maxS)
                       : constrain((val * static_cast<int>(ScaleType::Count)) / 128, 0, maxS);
        transpose.scale = static_cast<ScaleType>(sc);
        transpose.save();
        showPopup("Scale", music::SCALE_NAMES[sc]);
        statDirty = true;
        break;
      }
    }
  }

  void applySequencerTrackEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = seq.track(activeTrack);
    char vBuf[24];
    switch (enc) {
      case 0:
        tr.length = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.length) + (val > 0 ? 1 : -1), 1, 32)
                                               : constrain(1 + val / 4, 1, 32));
        snprintf(vBuf, sizeof(vBuf), "%d steps", tr.length);
        showPopup("Track Length", vBuf);
        padsDirty = true;
        break;
      case 1:
        tr.clockDivIdx = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.clockDivIdx) + (val > 0 ? 1 : -1), 0, 5)
                                                    : constrain((val * 6) / 128, 0, 5));
        showPopup("Clock Div", Sequencer::DIV_NAMES[tr.clockDivIdx]);
        break;
      case 2:
        tr.swing = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.swing) + (val > 0 ? 1 : -1), 50, 75)
                                              : (50 + (val * 25) / 127));
        snprintf(vBuf, sizeof(vBuf), "%d%%", tr.swing);
        showPopup("Track Swing", vBuf);
        break;
      case 3:
        seq.rotatePattern(activeTrack, val > 0 ? 1 : -1);
        showPopup("Pattern Rotate", val > 0 ? "Right >>" : "<< Left");
        padsDirty = true;
        break;
      case 4:
        tr.defaultGate = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.defaultGate) + val * 5, 5, 100)
                                                    : constrain(5 + (val * 95) / 127, 5, 100));
        snprintf(vBuf, sizeof(vBuf), "%d%%", tr.defaultGate);
        showPopup("Default Gate", vBuf);
        break;
      case 5:
        tr.probBias = static_cast<int8_t>(isRel ? constrain(static_cast<int>(tr.probBias) + val * 2, -50, 50)
                                                : constrain(((val - 64) * 50) / 64, -50, 50));
        snprintf(vBuf, sizeof(vBuf), "%+d%%", static_cast<int>(tr.probBias));
        showPopup("Prob Bias", vBuf);
        break;
      case 6:
        tr.cutoff = isRel ? clamp7(static_cast<int>(tr.cutoff) + val) : clamp7(val);
        router.setFilterCutoff(tr.bus, tr.midiCh, tr.cutoff);
        snprintf(vBuf, sizeof(vBuf), "%d", tr.cutoff);
        showPopup("Track Cutoff", vBuf);
        break;
      case 7: {
        int bpm = isRel ? static_cast<int>(seq.bpm()) + val : (40 + (val * 200) / 127);
        seq.setBpm(static_cast<uint16_t>(constrain(bpm, 40, 240)));
        snprintf(vBuf, sizeof(vBuf), "%u BPM", seq.bpm());
        showPopup("Tempo", vBuf);
        break;
      }
    }
  }

  void applyStepPLockEncoder(uint8_t stepIdx, uint8_t enc, int val, bool isRel) {
    char title[24] = "";
    char vBuf[24] = "";
    seq.withLock([&]() {
      Track& tr = seq.track(activeTrack);
      Step& st = tr.steps[stepIdx & 0x1F];
      if (!st.active) {
        st.active = true;
        if (st.headNote < 0) {
          seq.addStepNote(activeTrack, stepIdx, tr.defaultNote, st.vel);
        }
      }
      switch (enc) {
        case 0: // Pitch Offset (-24..+24)
          st.pitchOff = static_cast<int8_t>(isRel ? constrain(static_cast<int>(st.pitchOff) + (val > 0 ? 1 : -1), -24, 24)
                                                  : constrain(((val - 64) * 24) / 64, -24, 24));
          snprintf(title, sizeof(title), "STP %02d PITCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%+d st", static_cast<int>(st.pitchOff));
          break;
        case 1: // Step Velocity (1..127)
          st.vel = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.vel) + val * 2, 1, 127) : constrain(val, 1, 127));
          snprintf(title, sizeof(title), "STP %02d VEL", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d", st.vel);
          break;
        case 2: // Gate Length (5..100% Tie)
          st.gatePct = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.gatePct) + val * 5, 5, 100)
                                                  : constrain(5 + (val * 95) / 127, 5, 100));
          snprintf(title, sizeof(title), "STP %02d GATE", stepIdx + 1);
          if (st.gatePct >= 100) snprintf(vBuf, sizeof(vBuf), "100%% [TIE]");
          else snprintf(vBuf, sizeof(vBuf), "%d%%", st.gatePct);
          break;
        case 3: // Probability (0..100%)
          st.prob = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.prob) + val * 5, 0, 100)
                                               : constrain((val * 100) / 127, 0, 100));
          snprintf(title, sizeof(title), "STP %02d PROB", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d%%", st.prob);
          break;
        case 4: { // Cutoff Lock (Off, 0..127)
          int cur = (st.cutLock == 0xFF) ? -1 : static_cast<int>(st.cutLock);
          int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
          st.cutLock = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
          snprintf(title, sizeof(title), "STP %02d CUTOFF", stepIdx + 1);
          if (st.cutLock == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
          else snprintf(vBuf, sizeof(vBuf), "%d [LOCKED]", st.cutLock);
          break;
        }
        case 5: { // Resonance Lock (Off, 0..127)
          int cur = (st.resLock == 0xFF) ? -1 : static_cast<int>(st.resLock);
          int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
          st.resLock = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
          snprintf(title, sizeof(title), "STP %02d RES", stepIdx + 1);
          if (st.resLock == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
          else snprintf(vBuf, sizeof(vBuf), "%d [LOCKED]", st.resLock);
          break;
        }
        case 6: { // FX Send Lock (Off, 0..127)
          int cur = (st.fxLock == 0xFF) ? -1 : static_cast<int>(st.fxLock);
          int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
          st.fxLock = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
          snprintf(title, sizeof(title), "STP %02d FX", stepIdx + 1);
          if (st.fxLock == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
          else snprintf(vBuf, sizeof(vBuf), "%d [LOCKED]", st.fxLock);
          break;
        }
        case 7: // Ratchet (1x..4x)
          st.ratchet = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.ratchet) + (val > 0 ? 1 : -1), 1, 4)
                                                  : constrain(1 + val / 32, 1, 4));
          snprintf(title, sizeof(title), "STP %02d RATCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%dx", st.ratchet);
          break;
      }
    });
    if (title[0]) showPopup(title, vBuf);
    padsDirty = true;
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
        snprintf(vBuf, sizeof(vBuf), "%d steps", ec.steps);
        showPopup("Euclid Steps", vBuf);
        break;
      case 1:
        ec.pulses = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.pulses) + (val > 0 ? 1 : -1), 0, ec.steps)
                                               : constrain((val * (ec.steps + 1)) / 128, 0, ec.steps));
        snprintf(vBuf, sizeof(vBuf), "%d / %d", ec.pulses, ec.steps);
        showPopup("Euclid Pulses", vBuf);
        break;
      case 2:
        ec.rotation = static_cast<uint8_t>(isRel ? (ec.rotation + ec.steps + (val > 0 ? 1 : -1)) % ec.steps
                                                 : (val * ec.steps) / 128);
        snprintf(vBuf, sizeof(vBuf), "Rot %d", ec.rotation);
        showPopup("Euclid Rotate", vBuf);
        break;
      case 3:
        tr.clockDivIdx = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.clockDivIdx) + (val > 0 ? 1 : -1), 0, 5)
                                                    : constrain((val * 6) / 128, 0, 5));
        showPopup("Clock Div", Sequencer::DIV_NAMES[tr.clockDivIdx]);
        return;
      case 4:
        ec.baseNote = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.baseNote) + (val > 0 ? 1 : -1), 24, 96)
                                                 : constrain(24 + (val * 72) / 127, 24, 96));
        music::formatNote(ec.baseNote, vBuf, sizeof(vBuf));
        showPopup("Euclid Note", vBuf);
        break;
      case 5:
        ec.accentVel = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.accentVel) + val * 2, 20, 127)
                                                  : constrain(val, 20, 127));
        snprintf(vBuf, sizeof(vBuf), "Vel %d", ec.accentVel);
        showPopup("Accent Vel", vBuf);
        break;
      case 6:
        ec.prob = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.prob) + val * 5, 0, 100)
                                             : constrain((val * 100) / 127, 0, 100));
        snprintf(vBuf, sizeof(vBuf), "%d%%", ec.prob);
        showPopup("Euclid Prob", vBuf);
        break;
      case 7:
        ec.seed = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(ec.seed) + (val > 0 ? 1 : -1), 1, 127)
                                             : constrain(1 + val, 1, 127));
        snprintf(vBuf, sizeof(vBuf), "Seed %d", ec.seed);
        showPopup("Euclid Seed", vBuf);
        break;
    }
    seq.applyEuclidean(activeTrack);
    padsDirty = true;
  }

  // --- Launchkey Mini MK4 RGB Pads (Delta-Cached) ---
  void sendPadIfChanged(uint8_t idx, uint8_t note, uint8_t r, uint8_t g, uint8_t b) {
    if (padCacheValid &&
        padRgbCache[idx][0] == r &&
        padRgbCache[idx][1] == g &&
        padRgbCache[idx][2] == b) {
      return;
    }
    padRgbCache[idx][0] = r;
    padRgbCache[idx][1] = g;
    padRgbCache[idx][2] = b;
    uint8_t buf[16];
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, note, r, g, b));
  }

  void sendBtnLedIfChanged(uint8_t slot, uint8_t status, uint8_t cc, uint8_t color) {
    if (btnCacheValid &&
        btnLedCache[slot][0] == status &&
        btnLedCache[slot][1] == color) {
      return;
    }
    btnLedCache[slot][0] = status;
    btnLedCache[slot][1] = color;
    const uint8_t msg[3] = {status, cc, color};
    usb.send(lk4::DAW_PORT, msg, sizeof(msg));
  }

  void sendDawButtonLeds() {
    // Play LED: bright green when playing, dim green when stopped
    sendBtnLedIfChanged(0, 0xB0, lk4::BTN_PLAY, seq.isPlaying() ? 21 : 23);
    // Record LED: pulsing red (0xB2) when armed, dim red when off
    sendBtnLedIfChanged(1, seq.isRecording() ? 0xB2 : 0xB0, lk4::BTN_RECORD,
                        seq.isRecording() ? 5 : 7);
    // '>' Workspace LED: Cyan=TrackMix, Green=Sequencer, Purple=Euclidean, Orange=DrumPads
    uint8_t wsCol = 37;
    if (workspace == Workspace::Sequencer) wsCol = 21;
    else if (workspace == Workspace::Euclidean) wsCol = 49;
    else if (workspace == Workspace::DrumPads) wsCol = 9;
    sendBtnLedIfChanged(2, 0xB0, lk4::BTN_SCENE_GT, wsCol);
    // Func LED: Red while Shift is held (Panic armed), dim white otherwise
    sendBtnLedIfChanged(3, 0xB0, lk4::BTN_FUNC, shiftHeld ? 5 : 1);
    btnCacheValid = true;
  }

  static void trackBaseColor(uint8_t tIdx, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (tIdx < 3) { r = 0x00; g = 0x18; b = 0x55; }      // SAM 1-3: Blue
    else if (tIdx == 3) { r = 0x55; g = 0x28; b = 0x00; } // SAM Drums: Amber
    else { r = 0x00; g = 0x40; b = 0x48; }                // Ext 1-4: Cyan
  }

  void sendPads() {
    sendDawButtonLeds();
    auto padNote = [](uint8_t idx) -> uint8_t {
      return (idx < 8) ? lk4::PAD_TOP_ROW[idx] : lk4::PAD_BOT_ROW[idx - 8];
    };

    if (workspace == Workspace::DrumPads) {
      for (uint8_t i = 0; i < 16; ++i) {
        bool hit = (heldPad == i);
        uint8_t r = hit ? 0x7F : ((i >= 8) ? 0x50 : 0x20);
        uint8_t g = hit ? 0x7F : ((i >= 8) ? 0x22 : 0x30);
        uint8_t b = hit ? 0x7F : ((i >= 8) ? 0x00 : 0x45);
        sendPadIfChanged(i, padNote(i), r, g, b);
      }
      padCacheValid = true;
      return;
    }

    if (workspace == Workspace::Sequencer || workspace == Workspace::Euclidean) {
      const Track& tr = seq.track(activeTrack);
      uint8_t br, bg, bb;
      trackBaseColor(activeTrack, br, bg, bb);
      for (uint8_t i = 0; i < 16; ++i) {
        uint8_t sIdx = static_cast<uint8_t>(stepBank * 16 + i);
        bool inLen = (sIdx < tr.length);
        bool playhead = seq.isPlaying() && (tr.curStep == sIdx);
        bool active = inLen && tr.steps[sIdx].active;
        bool locked = active && tr.steps[sIdx].hasLocks();

        uint8_t r = 0, g = 0, b = 0;
        if (heldPad == i) {
          r = 0x7F; g = 0x7F; b = 0x7F;
        } else if (playhead) {
          r = 0x70; g = 0x70; b = 0x70;
        } else if (locked) {
          r = 0x70; g = 0x40; b = 0x00; // Amber P-lock highlight
        } else if (active) {
          r = min<int>(0x7F, br + 0x20);
          g = min<int>(0x7F, bg + 0x28);
          b = min<int>(0x7F, bb + 0x20);
        } else if (inLen) {
          r = 0x06; g = 0x06; b = 0x0A; // Dim rest inside track length
        }
        sendPadIfChanged(i, padNote(i), r, g, b);
      }
      padCacheValid = true;
      return;
    }

    // Workspace 1: Track / Mix
    if (encMode == EncMode::Mixer) {
      for (uint8_t i = 0; i < 8; ++i) {
        bool isHeld = (heldPad == i);
        uint8_t lvl = (mixerBank == 0) ? router.l6Strip(i).level : seq.track(i).volume;
        uint8_t bright = static_cast<uint8_t>(0x08 + (lvl * 0x6F) / 127);
        if (isHeld) {
          sendPadIfChanged(i, padNote(i), 0x7F, 0x7F, 0x7F);
        } else if (mixerBank == 0) {
          sendPadIfChanged(i, padNote(i), bright, 0x00, bright); // L6max Magenta meters
        } else {
          sendPadIfChanged(i, padNote(i), 0x00, bright, bright / 2); // Track Green/Cyan meters
        }

        bool muted = (mixerBank == 0) ? router.l6EffectiveMuted(i) : seq.isTrackEffectivelyMuted(i);
        bool solo  = (mixerBank == 0) ? router.l6Strip(i).solo     : seq.track(i).solo;
        if (solo) {
          sendPadIfChanged(8 + i, padNote(8 + i), 0x7F, 0x65, 0x00); // Solo yellow
        } else if (muted) {
          sendPadIfChanged(8 + i, padNote(8 + i), 0x60, 0x00, 0x00); // Muted red
        } else {
          sendPadIfChanged(8 + i, padNote(8 + i), 0x08, 0x28, 0x08); // Active green
        }
      }
      padCacheValid = true;
      return;
    }

    // Track/Mix Home Base Pads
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
      sendPadIfChanged(i, padNote(i), r, g, b);
    }

    const Track& tr = seq.track(activeTrack);
    for (uint8_t i = 0; i < 4; ++i) {
      bool sel = (static_cast<uint8_t>(encMode) == i);
      sendPadIfChanged(8 + i, padNote(8 + i),
                       sel ? 0x50 : 0x10,
                       sel ? 0x20 : 0x05,
                       sel ? 0x7F : 0x20);
    }
    sendPadIfChanged(12, padNote(12), 0x00, 0x30, 0x40); // Next GM Family
    uint8_t aud = (auditionVoice.ch != 0) ? 0x7F : 0x25;
    sendPadIfChanged(13, padNote(13), aud, aud, aud);    // Audition
    sendPadIfChanged(14, padNote(14), tr.glideOn ? 0x60 : 0x10, 0x00, tr.glideOn ? 0x7F : 0x15); // Glide
    sendPadIfChanged(15, padNote(15), transpose.armed ? 0x65 : 0x14, 0x00, transpose.armed ? 0x7F : 0x20); // Transpose Arm

    padCacheValid = true;
  }

  // --- Launchkey Mini MK4 OLED (0x20 Stationary & 0x21 Popup with 0x7F Trigger) ---
  void sendStationaryOled() {
    uint8_t buf[44];
    char line0[22], line1[22], trStr[8];
    const Track& tr = seq.track(activeTrack);
    transpose.formatShort(trStr, sizeof(trStr));

    snprintf(line0, sizeof(line0), "T%d:%s [%s]", activeTrack + 1,
             busRouteShortName(tr.bus), encModeShortName());
    snprintf(line1, sizeof(line1), "%03d %.10s %s", tr.program,
             trackPatchName(activeTrack), trStr);

    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, lk4::DISP_STATIONARY, lk4::DISP_CFG_2LINE));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_STATIONARY, 0, line0));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_STATIONARY, 1, line1));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayTrigger(buf, lk4::DISP_STATIONARY));
  }

  void sendPopupOled() {
    uint8_t buf[44];
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, lk4::DISP_POPUP, lk4::DISP_CFG_2LINE));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_POPUP, 0, lastLabel));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_POPUP, 1, lastValue));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayTrigger(buf, lk4::DISP_POPUP));
  }
};
