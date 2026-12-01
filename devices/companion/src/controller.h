#pragma once
#include <Arduino.h>
#include <cstring>
#include "gm_names.h"
#include "launchkey_mk4.h"
#include "midi_router.h"
#include "remote_log.h"
#include "usb_midi_host.h"

class SynthController {
public:
  enum class Page : uint8_t { Sound = 0, Tone = 1, MasterFx = 2 };

  SynthController(MidiRouter& r, UsbMidiHost& u)
      : router(r), synth(r.synth()), usb(u) {}

  void onUsbConnected() {
    const uint8_t dawOn[3] = {0x9F, lk4::DAW_MODE_NOTE, 0x7F};
    usb.send(lk4::DAW_PORT, dawOn, sizeof(dawOn));
    // Give Launchkey a brief moment to enter DAW mode before Ch 7 feature controls & display config
    for (int i = 0; i < 25; ++i) {
      usb.task();
      delay(1);
    }
    const uint8_t relEnc[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x7F};
    usb.send(lk4::DAW_PORT, relEnc, sizeof(relEnc));

    // Disable raw numeric auto-popups on encoder targets 0x15..0x1C (Bit 6 = 0)
    // so our named string popups on DISP_POPUP (0x21) stay clean and readable.
    uint8_t buf[16];
    for (uint8_t i = 0; i < 8; ++i) {
      usb.send(lk4::DAW_PORT, buf,
               lk4::buildDisplayConfig(buf, lk4::DISP_ENCODER_BASE + i, lk4::DISP_CFG_2LINE));
    }

    dawActive = true;
    triedAltRel = false;
    padCacheValid = false;
    panicPadHeld = false;
    panicComboUsed = false;
    snprintf(lastLabel, sizeof(lastLabel), "DAW Connected");
    snprintf(lastValue, sizeof(lastValue), "CH %d [%s]", activeCh,
             busRouteShortName(router.route(activeCh)));
    padsDirty = statDirty = popupDirty = lcdDirty = true;
    logPrintf("USB MIDI connected -> DAW mode + RelEnc active");
  }

  void onUsbDisconnected() {
    dawActive = false;
    triedAltRel = false;
    padCacheValid = false;
    panicPadHeld = false;
    panicComboUsed = false;
    releaseAllTrackedNotes();
    snprintf(lastLabel, sizeof(lastLabel), "Waiting USB...");
    snprintf(lastValue, sizeof(lastValue), "Plug Launchkey");
    lcdDirty = true;
    logPrintf("USB MIDI disconnected");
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
    logPrintf("MIDI Panic triggered");
  }

  void notifyWifiState(bool enabled, const char* info) {
    showPopup(enabled ? "Wi-Fi ON" : "Wi-Fi OFF", info);
    statDirty = true;
  }

  void notifyRouteChanged() {
    statDirty = true;
    lcdDirty = true;
  }

  bool consumeWifiToggleRequest() {
    bool req = wifiToggleReq;
    wifiToggleReq = false;
    return req;
  }

  void handleMidi(const UsbMidiEvent& ev) {
    router.markUsbActivity(millis());
    const uint8_t type = ev.status & 0xF0;

    // 1. Hot-path real-time voice routing (zero UI calls here!)
    if (ev.port == lk4::MIDI_PORT) {
      if (type == 0x90 && ev.data2 > 0) {
        uint8_t note = ev.data1 & 0x7F;
        if (heldNoteCh[note] != 0 && heldNoteCh[note] != activeCh) {
          router.noteOff(heldNoteCh[note], note, 0);
        }
        heldNoteCh[note] = activeCh;
        router.noteOn(activeCh, note, ev.data2);
      } else if (type == 0x80 || (type == 0x90 && ev.data2 == 0)) {
        uint8_t note = ev.data1 & 0x7F;
        uint8_t ch = heldNoteCh[note] ? heldNoteCh[note] : activeCh;
        heldNoteCh[note] = 0;
        router.noteOff(ch, note, ev.data2);
      } else if (type == 0xB0) {
        if (ev.data1 == 64) {
          if (ev.data2 >= 64) {
            if (sustainCh != 0 && sustainCh != activeCh) {
              router.cc(sustainCh, 64, 0);
            }
            sustainCh = activeCh;
            router.cc(activeCh, 64, ev.data2);
          } else {
            uint8_t ch = sustainCh ? sustainCh : activeCh;
            sustainCh = 0;
            router.cc(ch, 64, ev.data2);
          }
        } else {
          router.cc(activeCh, ev.data1, ev.data2);
        }
      } else if (type == 0xE0) {
        router.pitchBend(activeCh, ev.data1, ev.data2);
      } else if (type == 0xD0) {
        router.channelPressure(activeCh, ev.data1);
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
          logPrintf("Abs encoder CC seen; retried B6 45 01");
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
  BusRoute activeRoute() const { return router.route(activeCh); }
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
  MidiRouter& router;
  Sam2695& synth;
  UsbMidiHost& usb;

  // Pads 1-7 -> Ch 1-7; Pad 8 -> Ch 10 (GM Drums)
  static constexpr uint8_t PAD_CHANNELS[8] = {1, 2, 3, 4, 5, 6, 7, 10};

  uint8_t activeCh = 1;
  Page page = Page::Sound;
  bool dawActive = false;
  bool triedAltRel = false;
  bool wifiToggleReq = false;
  bool panicPadHeld = false;
  bool panicComboUsed = false;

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
    router.panic();
    std::memset(heldNoteCh, 0, sizeof(heldNoteCh));
    sustainCh = 0;
    auditionCh = 0;
    auditionNote = 0;
  }

  void showPopup(const char* label, const char* val) {
    snprintf(lastLabel, sizeof(lastLabel), "%s", label);
    snprintf(lastValue, sizeof(lastValue), "%s", val);
    popupDirty = true;
    lcdDirty = true;
  }

  void handleDawPadPress(uint8_t note) {
    // Combo while holding Bottom Pad 8 (Panic, note 119):
    //   + Top Pad 1 (96): Toggle Wi-Fi/OTA mode
    //   + Top Pad 2 (97): Cycle MIDI Bus route for active channel
    if (panicPadHeld) {
      if (note == lk4::PAD_TOP_ROW[0]) {
        panicComboUsed = true;
        wifiToggleReq = true;
        return;
      }
      if (note == lk4::PAD_TOP_ROW[1]) {
        panicComboUsed = true;
        BusRoute r = router.cycleRoute(activeCh);
        char title[24];
        snprintf(title, sizeof(title), "CH%02d Route", activeCh);
        showPopup(title, busRouteLongName(r));
        statDirty = true;
        return;
      }
    }

    // Top row: Channel select
    for (uint8_t i = 0; i < 8; ++i) {
      if (note == lk4::PAD_TOP_ROW[i]) {
        activeCh = PAD_CHANNELS[i];
        char chTitle[24];
        snprintf(chTitle, sizeof(chTitle), "CH%02d [%s]", activeCh,
                 busRouteShortName(router.route(activeCh)));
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
          router.setProgram(activeCh, st.bank, gm::DRUM_KITS[nextIdx]);
          showPopup("Drum Kit", currentPatchName());
        } else {
          uint8_t nextFam = ((st.program / 8) + 1) % 16;
          router.setProgram(activeCh, st.bank, static_cast<uint8_t>(nextFam * 8));
          showPopup(gm::FAMILY_NAMES[nextFam], currentPatchName());
        }
        statDirty = true;
        break;
      }
      case 116: // Mute toggle
        router.setMute(activeCh, !st.muted);
        showPopup(st.muted ? "Channel Muted" : "Channel Active", currentPatchName());
        padsDirty = true;
        break;
      case 117: // Audition note on
        if (auditionCh != 0) {
          router.noteOff(auditionCh, auditionNote, 0);
        }
        auditionCh = activeCh;
        auditionNote = (activeCh == 10) ? 36 : 60;
        router.noteOn(auditionCh, auditionNote, 110);
        showPopup("Audition", currentPatchName());
        padsDirty = true;
        break;
      case 118: // Glide toggle
        router.setGlide(activeCh, !st.glideOn);
        showPopup("Glide", st.glideOn ? "ON" : "OFF");
        padsDirty = true;
        break;
      case 119: // Panic (fires on release unless used as combo modifier)
        panicPadHeld = true;
        panicComboUsed = false;
        break;
    }
  }

  void handleDawPadRelease(uint8_t note) {
    if (note == 117 && auditionCh != 0) {
      router.noteOff(auditionCh, auditionNote, 0);
      auditionCh = 0;
      auditionNote = 0;
      padsDirty = true;
    } else if (note == 119) {
      if (panicPadHeld && !panicComboUsed) {
        triggerPanic();
      }
      panicPadHeld = false;
      panicComboUsed = false;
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
          router.setProgram(activeCh, st.bank, p);
          snprintf(valBuf, sizeof(valBuf), "%03d %s", p, currentPatchName());
          showPopup("Program", valBuf);
          statDirty = true;
          break;
        }
        case 1: {
          if (activeCh == 10) {
            int maxIdx = static_cast<int>(gm::DRUM_KIT_COUNT) - 1;
            int idx = isRel
                          ? constrain(static_cast<int>(gm::drumKitIndex(st.program)) + (val > 0 ? 1 : -1), 0, maxIdx)
                          : constrain((val * static_cast<int>(gm::DRUM_KIT_COUNT)) / 128, 0, maxIdx);
            router.setProgram(activeCh, st.bank, gm::DRUM_KITS[idx]);
            showPopup("Drum Kit", currentPatchName());
          } else {
            int fam = isRel ? constrain((st.program / 8) + (val > 0 ? 1 : -1), 0, 15)
                            : constrain(val / 8, 0, 15);
            uint8_t p = static_cast<uint8_t>(fam * 8);
            router.setProgram(activeCh, st.bank, p);
            showPopup(gm::FAMILY_NAMES[fam], currentPatchName());
          }
          statDirty = true;
          break;
        }
        case 2:
          st.volume = step(st.volume);
          if (!st.muted) router.cc(activeCh, 7, st.volume);
          snprintf(valBuf, sizeof(valBuf), "%d", st.volume);
          showPopup("Volume", valBuf);
          break;
        case 3:
          st.pan = step(st.pan);
          router.cc(activeCh, 10, st.pan);
          formatPan(valBuf, sizeof(valBuf), st.pan);
          showPopup("Pan", valBuf);
          break;
        case 4:
          st.reverb = step(st.reverb);
          router.cc(activeCh, 91, st.reverb);
          snprintf(valBuf, sizeof(valBuf), "%d", st.reverb);
          showPopup("Reverb Send", valBuf);
          break;
        case 5:
          st.chorus = step(st.chorus);
          router.cc(activeCh, 93, st.chorus);
          snprintf(valBuf, sizeof(valBuf), "%d", st.chorus);
          showPopup("Chorus Send", valBuf);
          break;
        case 6:
          router.setFilterCutoff(activeCh, step(st.cutoff));
          snprintf(valBuf, sizeof(valBuf), "%d", st.cutoff);
          showPopup("Cutoff", valBuf);
          break;
        case 7:
          router.setFilterResonance(activeCh, step(st.resonance));
          snprintf(valBuf, sizeof(valBuf), "%d", st.resonance);
          showPopup("Resonance", valBuf);
          break;
      }
    } else if (page == Page::Tone) {
      switch (enc) {
        case 0:
          router.setAttack(activeCh, step(st.attack));
          snprintf(valBuf, sizeof(valBuf), "%d", st.attack);
          showPopup("Attack", valBuf);
          break;
        case 1:
          router.setDecay(activeCh, step(st.decay));
          snprintf(valBuf, sizeof(valBuf), "%d", st.decay);
          showPopup("Decay", valBuf);
          break;
        case 2:
          router.setRelease(activeCh, step(st.release));
          snprintf(valBuf, sizeof(valBuf), "%d", st.release);
          showPopup("Release", valBuf);
          break;
        case 3:
          st.glideTime = step(st.glideTime);
          router.cc(activeCh, 5, st.glideTime);
          snprintf(valBuf, sizeof(valBuf), "%d", st.glideTime);
          showPopup("Glide Time", valBuf);
          break;
        case 4:
          router.setVibRate(activeCh, step(st.vibRate));
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibRate);
          showPopup("Vib Rate", valBuf);
          break;
        case 5:
          router.setVibDepth(activeCh, step(st.vibDepth));
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibDepth);
          showPopup("Vib Depth", valBuf);
          break;
        case 6:
          router.setVibDelay(activeCh, step(st.vibDelay));
          snprintf(valBuf, sizeof(valBuf), "%d", st.vibDelay);
          showPopup("Vib Delay", valBuf);
          break;
        case 7:
          st.expr = step(st.expr);
          router.cc(activeCh, 11, st.expr);
          snprintf(valBuf, sizeof(valBuf), "%d", st.expr);
          showPopup("Expression", valBuf);
          break;
      }
    } else if (page == Page::MasterFx) {
      switch (enc) {
        case 0:
          router.setMasterVolume(step(gl.masterVol));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.masterVol);
          showPopup("Master Vol", valBuf);
          break;
        case 1: {
          uint8_t rt = static_cast<uint8_t>(
              isRel ? constrain(gl.reverbType + (val > 0 ? 1 : -1), 0, 7)
                    : constrain(val / 16, 0, 7));
          router.setReverbType(rt);
          showPopup("Reverb Type", gm::REVERB_TYPES[gl.reverbType]);
          break;
        }
        case 2:
          router.setReverbLevel(step(gl.reverbLevel));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.reverbLevel);
          showPopup("Reverb Level", valBuf);
          break;
        case 3:
          router.setReverbTime(step(gl.reverbTime));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.reverbTime);
          showPopup("Reverb Time", valBuf);
          break;
        case 4: {
          uint8_t ct = static_cast<uint8_t>(
              isRel ? constrain(gl.chorusType + (val > 0 ? 1 : -1), 0, 7)
                    : constrain(val / 16, 0, 7));
          router.setChorusType(ct);
          showPopup("Chorus Type", gm::CHORUS_TYPES[gl.chorusType]);
          break;
        }
        case 5:
          router.setChorusLevel(step(gl.chorusLevel));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.chorusLevel);
          showPopup("Chorus Level", valBuf);
          break;
        case 6:
          router.setChorusDepth(step(gl.chorusDepth));
          snprintf(valBuf, sizeof(valBuf), "%d", gl.chorusDepth);
          showPopup("Chorus Depth", valBuf);
          break;
        case 7: {
          uint8_t nextBank = isRel ? clamp7(st.bank + (val > 0 ? 1 : -1)) : clamp7(val);
          router.setProgram(activeCh, nextBank, st.program);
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
    sendPadIfChanged(11, lk4::PAD_BOT_ROW[3], 0x00, 0x30, 0x40);
    sendPadIfChanged(12, lk4::PAD_BOT_ROW[4],
                     st.muted ? 0x7F : 0x10,
                     st.muted ? 0x00 : 0x20, 0x00);
    uint8_t aud = (auditionCh != 0) ? 0x7F : 0x25;
    sendPadIfChanged(13, lk4::PAD_BOT_ROW[5], aud, aud, aud);
    sendPadIfChanged(14, lk4::PAD_BOT_ROW[6],
                     st.glideOn ? 0x60 : 0x10, 0x00,
                     st.glideOn ? 0x7F : 0x15);
    sendPadIfChanged(15, lk4::PAD_BOT_ROW[7], 0x35, 0x00, 0x00);

    padCacheValid = true;
  }

  void sendStationaryOled() {
    uint8_t buf[44];
    char line0[20], line1[20];
    snprintf(line0, sizeof(line0), "CH%02d %s %s", activeCh, pageName(),
             busRouteShortName(router.route(activeCh)));
    snprintf(line1, sizeof(line1), "%03d %s", synth.channel(activeCh).program, currentPatchName());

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
