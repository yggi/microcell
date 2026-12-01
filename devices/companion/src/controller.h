#pragma once
#include <Arduino.h>
#include "gm_names.h"
#include "launchkey_mk4.h"
#include "sam2695.h"
#include "usb_midi_host.h"

class SynthController {
public:
  enum class Page : uint8_t { Sound = 0, Tone = 1, MasterFx = 2 };

  SynthController(Sam2695& s, UsbMidiHost& u) : synth(s), usb(u) {}

  void onUsbConnected() {
    const uint8_t dawOn[3] = {0x9F, lk4::DAW_MODE_NOTE, 0x7F};
    usb.send(lk4::DAW_PORT, dawOn, sizeof(dawOn));
    // Give Launchkey a brief moment to enter DAW mode before sending Ch 7 feature control
    for (int i = 0; i < 20; ++i) {
      usb.task();
      delay(1);
    }
    const uint8_t relEnc[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x7F};
    usb.send(lk4::DAW_PORT, relEnc, sizeof(relEnc));

    dawActive = true;
    triedAltRel = false;
    snprintf(lastLabel, sizeof(lastLabel), "DAW Connected");
    snprintf(lastValue, sizeof(lastValue), "CH %d Ready", activeCh);
    padsDirty = statDirty = lcdDirty = true;
  }

  void onUsbDisconnected() {
    dawActive = false;
    auditionActive = false;
    triedAltRel = false;
    snprintf(lastLabel, sizeof(lastLabel), "Waiting USB...");
    snprintf(lastValue, sizeof(lastValue), "Plug Launchkey");
    lcdDirty = true;
  }

  void cyclePage() {
    page = static_cast<Page>((static_cast<uint8_t>(page) + 1) % 3);
    showPopup("Page", pageName());
    padsDirty = statDirty = lcdDirty = true;
  }

  void triggerPanic() {
    synth.panic();
    auditionActive = false;
    showPopup("MIDI Panic", "All Notes Off");
    lcdDirty = true;
  }

  void handleMidi(const UsbMidiEvent& ev) {
    const uint8_t type = ev.status & 0xF0;

    // 1. Hot-path real-time voice routing (zero UI calls here!)
    if (ev.port == lk4::MIDI_PORT) {
      if (type == 0x90 && ev.data2 > 0) {
        synth.noteOn(activeCh, ev.data1, ev.data2);
      } else if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
        synth.noteOff(activeCh, ev.data1, ev.data2);
      } else if (type == 0xB0) {
        synth.cc(activeCh, ev.data1, ev.data2);
      } else if (type == 0xE0) {
        synth.pitchBend(activeCh, ev.data1, ev.data2);
      }
      return;
    }

    // 2. DAW Port (Port 1) controls
    if (type == 0x90 && ev.data2 > 0) {
      handleDawPadPress(ev.data1);
    } else if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
      handleDawPadRelease(ev.data1);
    } else if (ev.status == 0xBF) {
      if (ev.data1 >= lk4::ENCODER_REL_CC_START && ev.data1 <= lk4::ENCODER_REL_CC_END) {
        uint8_t encIdx = ev.data1 - lk4::ENCODER_REL_CC_START; // 0..7
        int delta = static_cast<int>(ev.data2) - 64;
        if (delta != 0) applyEncoder(encIdx, delta, true);
      } else if (ev.data1 >= lk4::ENCODER_ABS_CC_START && ev.data1 <= lk4::ENCODER_ABS_CC_END) {
        if (!triedAltRel) {
          triedAltRel = true;
          const uint8_t relEncAlt[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x01};
          usb.send(lk4::DAW_PORT, relEncAlt, sizeof(relEncAlt));
        }
        uint8_t encIdx = ev.data1 - lk4::ENCODER_ABS_CC_START; // 0..7
        applyEncoder(encIdx, ev.data2, false);
      }
    }
  }

  void updateUi(uint32_t nowMs) {
    if (dawActive && (nowMs - lastOledMs >= 35)) {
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
  }

  // Accessors for AtomS3R LCD
  bool isDawActive() const { return dawActive; }
  uint8_t activeChannel() const { return activeCh; }
  const char* pageName() const {
    switch (page) {
      case Page::Sound:    return "SND";
      case Page::Tone:     return "TONE";
      case Page::MasterFx: return "MFX";
    }
    return "SND";
  }
  const char* currentPatchName() const {
    uint8_t prog = synth.channel(activeCh).program;
    return (activeCh == 10) ? gm::drumKitName(prog) : gm::PATCH_NAMES[prog];
  }
  const char* lastParamLabel() const { return lastLabel; }
  const char* lastParamValue() const { return lastValue; }
  bool consumeLcdDirty() {
    bool d = lcdDirty;
    lcdDirty = false;
    return d;
  }

private:
  Sam2695& synth;
  UsbMidiHost& usb;

  // Pads 1-7 -> Ch 1-7; Pad 8 -> Ch 10 (GM Drums)
  static constexpr uint8_t PAD_CHANNELS[8] = {1, 2, 3, 4, 5, 6, 7, 10};

  uint8_t activeCh = 1;
  Page page = Page::Sound;
  bool dawActive = false;
  bool auditionActive = false;
  bool triedAltRel = false;

  bool padsDirty = false;
  bool statDirty = false;
  bool popupDirty = false;
  bool lcdDirty = true;
  uint32_t lastOledMs = 0;

  char lastLabel[24] = "Booting...";
  char lastValue[24] = "";

  static uint8_t clamp7(int v) { return static_cast<uint8_t>(constrain(v, 0, 127)); }

  void showPopup(const char* label, const char* val) {
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", val);
    popupDirty = true;
    lcdDirty = true;
  }

  void handleDawPadPress(uint8_t note) {
    // Top row: Channel select
    for (uint8_t i = 0; i < 8; ++i) {
      if (note == lk4::PAD_TOP_ROW[i]) {
        activeCh = PAD_CHANNELS[i];
        char chTitle[20];
        snprintf(chTitle, sizeof(chTitle), "CH %d", activeCh);
        showPopup(chTitle, currentPatchName());
        padsDirty = statDirty = true;
        return;
      }
    }

    // Bottom row: Page select & performance actions
    auto& st = synth.channel(activeCh);
    switch (note) {
      case 112: page = Page::Sound;    showPopup("Page 1", "Sound & Mix"); padsDirty = statDirty = true; break;
      case 113: page = Page::Tone;     showPopup("Page 2", "Tone & Env");  padsDirty = statDirty = true; break;
      case 114: page = Page::MasterFx; showPopup("Page 3", "Master DSP");  padsDirty = statDirty = true; break;
      case 115: { // Next GM family (+8 programs)
        uint8_t nextProg = (st.program + 8) & 0x7F;
        synth.setProgram(activeCh, st.bank, nextProg);
        showPopup(gm::FAMILY_NAMES[nextProg / 8], currentPatchName());
        statDirty = true;
        break;
      }
      case 116: // Mute toggle
        synth.setMute(activeCh, !st.muted);
        showPopup(st.muted ? "Channel Muted" : "Channel Active", currentPatchName());
        padsDirty = true;
        break;
      case 117: // Audition note on
        auditionActive = true;
        synth.noteOn(activeCh, (activeCh == 10) ? 36 : 60, 110);
        showPopup("Audition", currentPatchName());
        break;
      case 118: // Glide toggle
        synth.setGlide(activeCh, !st.glideOn);
        showPopup("Glide", st.glideOn ? "ON" : "OFF");
        padsDirty = true;
        break;
      case 119: // MIDI Panic
        triggerPanic();
        break;
    }
  }

  void handleDawPadRelease(uint8_t note) {
    if (note == 117 && auditionActive) {
      auditionActive = false;
      synth.noteOff(activeCh, (activeCh == 10) ? 36 : 60, 0);
    }
  }

  void applyEncoder(uint8_t enc, int val, bool isRel) {
    auto& st = synth.channel(activeCh);
    auto& gl = synth.globals();
    auto step = [isRel, val](uint8_t cur) -> uint8_t {
      return isRel ? clamp7(static_cast<int>(cur) + val) : clamp7(val);
    };
    char valBuf[24];

    if (page == Page::Sound) {
      switch (enc) {
        case 0: {
          uint8_t p = step(st.program);
          synth.setProgram(activeCh, st.bank, p);
          snprintf(valBuf, sizeof(valBuf), "%03d %s", p, currentPatchName());
          showPopup("Program", valBuf);
          statDirty = true;
          break;
        }
        case 1: {
          int fam = isRel ? constrain((st.program / 8) + (val > 0 ? 1 : -1), 0, 15)
                          : constrain(val / 8, 0, 15);
          uint8_t p = static_cast<uint8_t>(fam * 8);
          synth.setProgram(activeCh, st.bank, p);
          showPopup(gm::FAMILY_NAMES[fam], currentPatchName());
          statDirty = true;
          break;
        }
        case 2:
          st.volume = step(st.volume);
          if (!st.muted) synth.cc(activeCh, 7, st.volume);
          snprintf(valBuf, sizeof(valBuf), "%d", st.volume);
          showPopup("Volume", valBuf);
          break;
        case 3:
          st.pan = step(st.pan);
          synth.cc(activeCh, 10, st.pan);
          snprintf(valBuf, sizeof(valBuf), "%d", static_cast<int>(st.pan) - 64);
          showPopup("Pan", valBuf);
          break;
        case 4:
          st.reverb = step(st.reverb);
          synth.cc(activeCh, 91, st.reverb);
          snprintf(valBuf, sizeof(valBuf), "%d", st.reverb);
          showPopup("Reverb Send", valBuf);
          break;
        case 5:
          st.chorus = step(st.chorus);
          synth.cc(activeCh, 93, st.chorus);
          snprintf(valBuf, sizeof(valBuf), "%d", st.chorus);
          showPopup("Chorus Send", valBuf);
          break;
        case 6:
          st.cutoff = step(st.cutoff);
          synth.cc(activeCh, 74, st.cutoff);
          snprintf(valBuf, sizeof(valBuf), "%d", st.cutoff);
          showPopup("Cutoff", valBuf);
          break;
        case 7:
          st.resonance = step(st.resonance);
          synth.cc(activeCh, 71, st.resonance);
          snprintf(valBuf, sizeof(valBuf), "%d", st.resonance);
          showPopup("Resonance", valBuf);
          break;
      }
    } else if (page == Page::Tone) {
      switch (enc) {
        case 0:
          st.attack = step(st.attack);
          synth.cc(activeCh, 73, st.attack);
          snprintf(valBuf, sizeof(valBuf), "%d", st.attack);
          showPopup("Attack", valBuf);
          break;
        case 1:
          st.decay = step(st.decay);
          synth.cc(activeCh, 75, st.decay);
          snprintf(valBuf, sizeof(valBuf), "%d", st.decay);
          showPopup("Decay", valBuf);
          break;
        case 2:
          st.release = step(st.release);
          synth.cc(activeCh, 72, st.release);
          snprintf(valBuf, sizeof(valBuf), "%d", st.release);
          showPopup("Release", valBuf);
          break;
        case 3:
          st.glideTime = step(st.glideTime);
          synth.cc(activeCh, 5, st.glideTime);
          snprintf(valBuf, sizeof(valBuf), "%d", st.glideTime);
          showPopup("Glide Time", valBuf);
          break;
        case 4:
          st.vibRate = step(st.vibRate);
          synth.cc(activeCh, 76, st.vibRate);
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibRate);
          showPopup("Vib Rate", valBuf);
          break;
        case 5:
          st.vibDepth = step(st.vibDepth);
          synth.cc(activeCh, 77, st.vibDepth);
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibDepth);
          showPopup("Vib Depth", valBuf);
          break;
        case 6:
          st.vibDelay = step(st.vibDelay);
          synth.cc(activeCh, 78, st.vibDelay);
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibDelay);
          showPopup("Vib Delay", valBuf);
          break;
        case 7:
          st.expr = step(st.expr);
          synth.cc(activeCh, 11, st.expr);
          snprintf(valBuf, sizeof(valBuf), "%d", st.expr);
          showPopup("Expression", valBuf);
          break;
      }
    } else if (page == Page::MasterFx) {
      switch (enc) {
        case 0:
          synth.sendMasterVolume(step(gl.masterVol));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.masterVol);
          showPopup("Master Vol", valBuf);
          break;
        case 1:
          gl.reverbType = static_cast<uint8_t>(
              isRel ? constrain(gl.reverbType + (val > 0 ? 1 : -1), 0, 7)
                    : constrain(val / 16, 0, 7));
          synth.sendGsParam(0x30, gl.reverbType);
          showPopup("Reverb Type", gm::REVERB_TYPES[gl.reverbType]);
          break;
        case 2:
          gl.reverbLevel = step(gl.reverbLevel);
          synth.sendGsParam(0x33, gl.reverbLevel);
          snprintf(valBuf, sizeof(valBuf), "%d", gl.reverbLevel);
          showPopup("Reverb Level", valBuf);
          break;
        case 3:
          gl.reverbTime = step(gl.reverbTime);
          synth.sendGsParam(0x34, gl.reverbTime);
          snprintf(valBuf, sizeof(valBuf), "%d", gl.reverbTime);
          showPopup("Reverb Time", valBuf);
          break;
        case 4:
          gl.chorusType = static_cast<uint8_t>(
              isRel ? constrain(gl.chorusType + (val > 0 ? 1 : -1), 0, 7)
                    : constrain(val / 16, 0, 7));
          synth.sendGsParam(0x38, gl.chorusType);
          showPopup("Chorus Type", gm::CHORUS_TYPES[gl.chorusType]);
          break;
        case 5:
          gl.chorusLevel = step(gl.chorusLevel);
          synth.sendGsParam(0x3A, gl.chorusLevel);
          snprintf(valBuf, sizeof(valBuf), "%d", gl.chorusLevel);
          showPopup("Chorus Level", valBuf);
          break;
        case 6:
          gl.chorusDepth = step(gl.chorusDepth);
          synth.sendGsParam(0x3C, gl.chorusDepth);
          snprintf(valBuf, sizeof(valBuf), "%d", gl.chorusDepth);
          showPopup("Chorus Depth", valBuf);
          break;
        case 7: {
          uint8_t nextBank = isRel ? clamp7(st.bank + (val > 0 ? 1 : -1)) : clamp7(val);
          synth.setProgram(activeCh, nextBank, st.program);
          snprintf(valBuf, sizeof(valBuf), "Bank %d", st.bank);
          showPopup("Bank MSB", valBuf);
          break;
        }
      }
    }
  }

  void sendPads() {
    uint8_t buf[16];
    // Top row: Channel select (Ch 1-7 blue/green, Ch 10 amber)
    for (uint8_t i = 0; i < 8; ++i) {
      uint8_t ch = PAD_CHANNELS[i];
      bool sel = (ch == activeCh);
      uint8_t r = (ch == 10) ? (sel ? 0x7F : 0x24) : 0x00;
      uint8_t g = sel ? 0x7F : ((ch == 10) ? 0x10 : 0x0C);
      uint8_t b = (ch == 10) ? 0x00 : (sel ? 0x20 : 0x38);
      size_t n = lk4::buildPadRgb(buf, lk4::PAD_TOP_ROW[i], r, g, b);
      usb.send(lk4::DAW_PORT, buf, n);
    }

    // Bottom row: Pages (pads 0..2) + Mute/Glide/Panic indicators
    const auto& st = synth.channel(activeCh);
    for (uint8_t i = 0; i < 3; ++i) {
      bool sel = (static_cast<uint8_t>(page) == i);
      size_t n = lk4::buildPadRgb(buf, lk4::PAD_BOT_ROW[i],
                                  sel ? 0x50 : 0x10,
                                  sel ? 0x20 : 0x05,
                                  sel ? 0x7F : 0x20);
      usb.send(lk4::DAW_PORT, buf, n);
    }
    // Pad 4: Family jump (cyan)
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, lk4::PAD_BOT_ROW[3], 0x00, 0x30, 0x40));
    // Pad 5: Mute (red when muted)
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, lk4::PAD_BOT_ROW[4],
                                                  st.muted ? 0x7F : 0x10,
                                                  st.muted ? 0x00 : 0x20, 0x00));
    // Pad 6: Audition (white/dim)
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, lk4::PAD_BOT_ROW[5], 0x25, 0x25, 0x25));
    // Pad 7: Glide (purple when active)
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, lk4::PAD_BOT_ROW[6],
                                                  st.glideOn ? 0x60 : 0x10, 0x00,
                                                  st.glideOn ? 0x7F : 0x15));
    // Pad 8: Panic (dim red)
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, lk4::PAD_BOT_ROW[7], 0x35, 0x00, 0x00));
  }

  void sendStationaryOled() {
    uint8_t buf[44];
    char line0[20], line1[20];
    snprintf(line0, sizeof(line0), "CH%02d [%s]", activeCh, pageName());
    snprintf(line1, sizeof(line1), "%03d %s", synth.channel(activeCh).program, currentPatchName());

    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, lk4::DISP_STATIONARY, 0x01));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_STATIONARY, 0, line0));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_STATIONARY, 1, line1));
  }

  void sendPopupOled() {
    uint8_t buf[44];
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, lk4::DISP_POPUP, 0x01));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_POPUP, 0, lastLabel));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_POPUP, 1, lastValue));
  }
};
