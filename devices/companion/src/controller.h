#pragma once
#include <Arduino.h>
#include <cstring>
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
    padCacheValid = false;
    snprintf(lastLabel, sizeof(lastLabel), "DAW Connected");
    snprintf(lastValue, sizeof(lastValue), "CH %d Ready", activeCh);
    lastBarVal = -1;
    lastBarBipolar = false;
    padsDirty = statDirty = lcdDirty = true;
  }

  void onUsbDisconnected() {
    dawActive = false;
    triedAltRel = false;
    padCacheValid = false;
    releaseAllTrackedNotes();
    snprintf(lastLabel, sizeof(lastLabel), "Waiting USB...");
    snprintf(lastValue, sizeof(lastValue), "Plug Launchkey");
    lastBarVal = -1;
    lastBarBipolar = false;
    lcdDirty = true;
  }

  void cyclePage() {
    page = static_cast<Page>((static_cast<uint8_t>(page) + 1) % 3);
    showPopup("Page", pageName());
    padsDirty = statDirty = lcdDirty = true;
  }

  void triggerPanic() {
    releaseAllTrackedNotes();
    showPopup("MIDI Panic", "All Notes Off");
    padsDirty = true;
  }

  void handleMidi(const UsbMidiEvent& ev) {
    const uint8_t type = ev.status & 0xF0;

    // 1. Hot-path real-time voice routing (zero UI calls here!)
    if (ev.port == lk4::MIDI_PORT) {
      if (type == 0x90 && ev.data2 > 0) {
        uint8_t note = ev.data1 & 0x7F;
        if (heldNoteCh[note] != 0 && heldNoteCh[note] != activeCh) {
          synth.noteOff(heldNoteCh[note], note, 0);
        }
        heldNoteCh[note] = activeCh;
        synth.noteOn(activeCh, note, ev.data2);
      } else if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
        uint8_t note = ev.data1 & 0x7F;
        uint8_t ch = heldNoteCh[note] ? heldNoteCh[note] : activeCh;
        heldNoteCh[note] = 0;
        synth.noteOff(ch, note, ev.data2);
      } else if (type == 0xB0) {
        if (ev.data1 == 64) {
          // Track sustain pedal channel so switching channels mid-sustain never hangs notes
          if (ev.data2 >= 64) {
            if (sustainCh != 0 && sustainCh != activeCh) {
              synth.cc(sustainCh, 64, 0);
            }
            sustainCh = activeCh;
            synth.cc(activeCh, 64, ev.data2);
          } else {
            uint8_t ch = sustainCh ? sustainCh : activeCh;
            sustainCh = 0;
            synth.cc(ch, 64, ev.data2);
          }
        } else {
          synth.cc(activeCh, ev.data1, ev.data2);
        }
      } else if (type == 0xE0) {
        synth.pitchBend(activeCh, ev.data1, ev.data2);
      } else if (type == 0xD0) {
        synth.channelPressure(activeCh, ev.data1);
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
  int8_t lastParamBar() const { return lastBarVal; }
  bool isLastParamBipolar() const { return lastBarBipolar; }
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
  bool triedAltRel = false;

  uint8_t heldNoteCh[128] = {};
  uint8_t sustainCh = 0;
  uint8_t auditionCh = 0;
  uint8_t auditionNote = 0;

  uint8_t padRgbCache[16][3] = {};
  bool padCacheValid = false;

  bool padsDirty = false;
  bool statDirty = false;
  bool popupDirty = false;
  bool lcdDirty = true;
  uint32_t lastOledMs = 0;

  char lastLabel[24] = "Waiting USB...";
  char lastValue[24] = "Plug Launchkey";
  int8_t lastBarVal = -1;
  bool lastBarBipolar = false;

  static uint8_t clamp7(int v) { return static_cast<uint8_t>(constrain(v, 0, 127)); }

  static void formatPan(char* buf, size_t len, uint8_t pan) {
    int centered = static_cast<int>(pan) - 64;
    if (centered == 0) {
      snprintf(buf, len, "Center");
    } else if (centered < 0) {
      snprintf(buf, len, "L %d", -centered);
    } else {
      snprintf(buf, len, "R %d", centered);
    }
  }

  void releaseAllTrackedNotes() {
    synth.panic();
    std::memset(heldNoteCh, 0, sizeof(heldNoteCh));
    sustainCh = 0;
    auditionCh = 0;
    auditionNote = 0;
  }

  void showPopup(const char* label, const char* val, int8_t barVal = -1, bool bipolar = false) {
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", val);
    lastBarVal = barVal;
    lastBarBipolar = bipolar;
    popupDirty = true;
    lcdDirty = true;
  }

  void handleDawPadPress(uint8_t note) {
    // Top row: Channel select
    for (uint8_t i = 0; i < 8; ++i) {
      if (note == lk4::PAD_TOP_ROW[i]) {
        activeCh = PAD_CHANNELS[i];
        char chTitle[20];
        snprintf(chTitle, sizeof(chTitle), activeCh == 10 ? "CH 10 Drums" : "CH %d", activeCh);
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
      case 115: { // Next GM family (+8 aligned) or next GM drum kit on Ch 10
        if (activeCh == 10) {
          uint8_t nextIdx = (gm::drumKitIndex(st.program) + 1) % gm::DRUM_KIT_COUNT;
          synth.setProgram(activeCh, st.bank, gm::DRUM_KITS[nextIdx]);
          showPopup("Drum Kit", currentPatchName());
        } else {
          uint8_t nextFam = ((st.program / 8) + 1) % 16;
          synth.setProgram(activeCh, st.bank, static_cast<uint8_t>(nextFam * 8));
          showPopup(gm::FAMILY_NAMES[nextFam], currentPatchName());
        }
        statDirty = true;
        break;
      }
      case 116: // Mute toggle
        synth.setMute(activeCh, !st.muted);
        showPopup(st.muted ? "Channel Muted" : "Channel Active", currentPatchName());
        padsDirty = true;
        break;
      case 117: // Audition note on (remember channel + note so release never hangs)
        if (auditionCh != 0) {
          synth.noteOff(auditionCh, auditionNote, 0);
        }
        auditionCh = activeCh;
        auditionNote = (activeCh == 10) ? 36 : 60;
        synth.noteOn(auditionCh, auditionNote, 110);
        showPopup("Audition", currentPatchName());
        padsDirty = true;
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
    if (note == 117 && auditionCh != 0) {
      synth.noteOff(auditionCh, auditionNote, 0);
      auditionCh = 0;
      auditionNote = 0;
      padsDirty = true;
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
          if (activeCh == 10) {
            int maxIdx = static_cast<int>(gm::DRUM_KIT_COUNT) - 1;
            int idx = isRel ? constrain(static_cast<int>(gm::drumKitIndex(st.program)) + (val > 0 ? 1 : -1), 0, maxIdx)
                            : constrain((val * static_cast<int>(gm::DRUM_KIT_COUNT)) / 128, 0, maxIdx);
            synth.setProgram(activeCh, st.bank, gm::DRUM_KITS[idx]);
            showPopup("Drum Kit", currentPatchName());
          } else {
            int fam = isRel ? constrain((st.program / 8) + (val > 0 ? 1 : -1), 0, 15)
                            : constrain(val / 8, 0, 15);
            uint8_t p = static_cast<uint8_t>(fam * 8);
            synth.setProgram(activeCh, st.bank, p);
            showPopup(gm::FAMILY_NAMES[fam], currentPatchName());
          }
          statDirty = true;
          break;
        }
        case 2:
          st.volume = step(st.volume);
          if (!st.muted) synth.cc(activeCh, 7, st.volume);
          snprintf(valBuf, sizeof(valBuf), "%d", st.volume);
          showPopup("Volume", valBuf, st.volume);
          break;
        case 3:
          st.pan = step(st.pan);
          synth.cc(activeCh, 10, st.pan);
          formatPan(valBuf, sizeof(valBuf), st.pan);
          showPopup("Pan", valBuf, st.pan, true);
          break;
        case 4:
          st.reverb = step(st.reverb);
          synth.cc(activeCh, 91, st.reverb);
          snprintf(valBuf, sizeof(valBuf), "%d", st.reverb);
          showPopup("Reverb Send", valBuf, st.reverb);
          break;
        case 5:
          st.chorus = step(st.chorus);
          synth.cc(activeCh, 93, st.chorus);
          snprintf(valBuf, sizeof(valBuf), "%d", st.chorus);
          showPopup("Chorus Send", valBuf, st.chorus);
          break;
        case 6:
          st.cutoff = step(st.cutoff);
          synth.cc(activeCh, 74, st.cutoff);
          snprintf(valBuf, sizeof(valBuf), "%d", st.cutoff);
          showPopup("Cutoff", valBuf, st.cutoff);
          break;
        case 7:
          st.resonance = step(st.resonance);
          synth.cc(activeCh, 71, st.resonance);
          snprintf(valBuf, sizeof(valBuf), "%d", st.resonance);
          showPopup("Resonance", valBuf, st.resonance);
          break;
      }
    } else if (page == Page::Tone) {
      switch (enc) {
        case 0:
          st.attack = step(st.attack);
          synth.cc(activeCh, 73, st.attack);
          snprintf(valBuf, sizeof(valBuf), "%d", st.attack);
          showPopup("Attack", valBuf, st.attack);
          break;
        case 1:
          st.decay = step(st.decay);
          synth.cc(activeCh, 75, st.decay);
          snprintf(valBuf, sizeof(valBuf), "%d", st.decay);
          showPopup("Decay", valBuf, st.decay);
          break;
        case 2:
          st.release = step(st.release);
          synth.cc(activeCh, 72, st.release);
          snprintf(valBuf, sizeof(valBuf), "%d", st.release);
          showPopup("Release", valBuf, st.release);
          break;
        case 3:
          st.glideTime = step(st.glideTime);
          synth.cc(activeCh, 5, st.glideTime);
          snprintf(valBuf, sizeof(valBuf), "%d", st.glideTime);
          showPopup("Glide Time", valBuf, st.glideTime);
          break;
        case 4:
          st.vibRate = step(st.vibRate);
          synth.cc(activeCh, 76, st.vibRate);
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibRate);
          showPopup("Vib Rate", valBuf, st.vibRate);
          break;
        case 5:
          st.vibDepth = step(st.vibDepth);
          synth.cc(activeCh, 77, st.vibDepth);
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibDepth);
          showPopup("Vib Depth", valBuf, st.vibDepth);
          break;
        case 6:
          st.vibDelay = step(st.vibDelay);
          synth.cc(activeCh, 78, st.vibDelay);
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibDelay);
          showPopup("Vib Delay", valBuf, st.vibDelay);
          break;
        case 7:
          st.expr = step(st.expr);
          synth.cc(activeCh, 11, st.expr);
          snprintf(valBuf, sizeof(valBuf), "%d", st.expr);
          showPopup("Expression", valBuf, st.expr);
          break;
      }
    } else if (page == Page::MasterFx) {
      switch (enc) {
        case 0:
          synth.sendMasterVolume(step(gl.masterVol));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.masterVol);
          showPopup("Master Vol", valBuf, gl.masterVol);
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
          showPopup("Reverb Level", valBuf, gl.reverbLevel);
          break;
        case 3:
          gl.reverbTime = step(gl.reverbTime);
          synth.sendGsParam(0x34, gl.reverbTime);
          snprintf(valBuf, sizeof(valBuf), "%d", gl.reverbTime);
          showPopup("Reverb Time", valBuf, gl.reverbTime);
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
          showPopup("Chorus Level", valBuf, gl.chorusLevel);
          break;
        case 6:
          gl.chorusDepth = step(gl.chorusDepth);
          synth.sendGsParam(0x3C, gl.chorusDepth);
          snprintf(valBuf, sizeof(valBuf), "%d", gl.chorusDepth);
          showPopup("Chorus Depth", valBuf, gl.chorusDepth);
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

  void sendPads() {
    // Top row (0..7): Channel select (Ch 1-7 blue/green, Ch 10 amber)
    for (uint8_t i = 0; i < 8; ++i) {
      uint8_t ch = PAD_CHANNELS[i];
      bool sel = (ch == activeCh);
      uint8_t r = (ch == 10) ? (sel ? 0x7F : 0x24) : 0x00;
      uint8_t g = sel ? 0x7F : ((ch == 10) ? 0x10 : 0x0C);
      uint8_t b = (ch == 10) ? 0x00 : (sel ? 0x20 : 0x38);
      sendPadIfChanged(i, lk4::PAD_TOP_ROW[i], r, g, b);
    }

    // Bottom row (8..15): Pages (0..2) + Family / Mute / Audition / Glide / Panic
    const auto& st = synth.channel(activeCh);
    for (uint8_t i = 0; i < 3; ++i) {
      bool sel = (static_cast<uint8_t>(page) == i);
      sendPadIfChanged(8 + i, lk4::PAD_BOT_ROW[i],
                       sel ? 0x50 : 0x10,
                       sel ? 0x20 : 0x05,
                       sel ? 0x7F : 0x20);
    }
    // Pad 4: Family / Drum Kit jump (cyan)
    sendPadIfChanged(11, lk4::PAD_BOT_ROW[3], 0x00, 0x30, 0x40);
    // Pad 5: Mute (bright red when muted)
    sendPadIfChanged(12, lk4::PAD_BOT_ROW[4],
                     st.muted ? 0x7F : 0x10,
                     st.muted ? 0x00 : 0x20, 0x00);
    // Pad 6: Audition (bright white while held, dim otherwise)
    uint8_t aud = (auditionCh != 0) ? 0x7F : 0x25;
    sendPadIfChanged(13, lk4::PAD_BOT_ROW[5], aud, aud, aud);
    // Pad 7: Glide (purple when active)
    sendPadIfChanged(14, lk4::PAD_BOT_ROW[6],
                     st.glideOn ? 0x60 : 0x10, 0x00,
                     st.glideOn ? 0x7F : 0x15);
    // Pad 8: Panic (dim red)
    sendPadIfChanged(15, lk4::PAD_BOT_ROW[7], 0x35, 0x00, 0x00);

    padCacheValid = true;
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
