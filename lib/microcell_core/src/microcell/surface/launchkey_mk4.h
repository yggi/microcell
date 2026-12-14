#pragma once
#include <Arduino.h>
#include <cstring>
#include <microcell/log.h>
#include <microcell/midi.h>
#include <microcell/usb_midi_link.h>

// The Novation Launchkey Mini MK4 as a surface, over a USB MIDI host: DAW mode, relative encoders,
// pads, buttons, its OLED and pad colours, turned into events for an Lk4Handler (Novation's MK4
// Programmer's Reference, read; run on hardware with companion). Lifted from companion's
// devices/launchkey_mk4_card.h (yggi/microcell f6fa047), names only changed.
namespace mc {
namespace surface {

namespace lk4 {

constexpr uint8_t DAW_PORT             = 1;
constexpr uint8_t MIDI_PORT            = 0;
constexpr uint8_t DAW_MODE_NOTE        = 0x0C; // 9F 0C 7F on Port 1

// Channel 7 (0xB6) Feature Controls & Mode Reporting (Novation MK4 Programmer's Reference)
constexpr uint8_t FEATURE_CC_STATUS    = 0xB6; // Channel 7 CC
constexpr uint8_t FEATURE_PAD_MODE_CC  = 0x1D; // CC 29: Pad mode
constexpr uint8_t FEATURE_ENC_MODE_CC  = 0x1E; // CC 30: Encoder mode
constexpr uint8_t FEATURE_SHIFT_CC     = 0x3F; // CC 63: Shift held (>0) / released (0)
constexpr uint8_t FEATURE_ENC_REL_CC   = 0x45; // CC 69: DAW Encoder Relative output (On/Off)

// Official MK4 Encoder Mode values on Ch 7 CC 30 (0x1E)
constexpr uint8_t ENC_MODE_MIXER       = 0x01;
constexpr uint8_t ENC_MODE_PLUGIN      = 0x02;
constexpr uint8_t ENC_MODE_SENDS       = 0x04;
constexpr uint8_t ENC_MODE_TRANSPORT   = 0x05;
constexpr uint8_t ENC_MODE_CUSTOM1     = 0x06; // 6..9 = Custom 1..4 (pass through on Port 0)

// Pad Mode values on Ch 7 CC 29 (0x1D), MK4 Programmer's Reference v2
constexpr uint8_t PAD_MODE_DRUM        = 0x01;
constexpr uint8_t PAD_MODE_DAW         = 0x02;

// Encoders 1..8 on Channel 16 (0xBF), Port 1
constexpr uint8_t ENCODER_ABS_CC_START = 21;   // 0x15..0x1C (Absolute mode)
constexpr uint8_t ENCODER_ABS_CC_END   = 28;
constexpr uint8_t ENCODER_REL_CC_START = 85;   // 0x55..0x5C (Relative mode, 64 +/- delta)
constexpr uint8_t ENCODER_REL_CC_END   = 92;

// Official MK4 DAW Control Button CCs (Port 1, Ch 1 0xB0)
constexpr uint8_t BTN_ENC_UP           = 51;   // Encoder ▲
constexpr uint8_t BTN_ENC_DOWN         = 52;   // Encoder ▼
constexpr uint8_t BTN_SCENE_GT         = 104;  // Top-Right '>' (hold = context layer)
constexpr uint8_t BTN_FUNC             = 105;  // Bottom-Right 'Func'
constexpr uint8_t BTN_PAD_UP           = 106;  // Pad ▲
constexpr uint8_t BTN_PAD_DOWN         = 107;  // Pad ▼
constexpr uint8_t BTN_PLAY             = 115;  // Play ▶
constexpr uint8_t BTN_RECORD           = 117;  // Record ●

// DAW Pad notes (Ch 1 on Port 1)
constexpr uint8_t PAD_TOP_ROW[8] = {96, 97, 98, 99, 100, 101, 102, 103};
constexpr uint8_t PAD_BOT_ROW[8] = {112, 113, 114, 115, 116, 117, 118, 119};

// OLED Display Targets & Config Special Values
constexpr uint8_t DISP_ENCODER_BASE = 0x15; // 0x15..0x1C encoder temp displays
constexpr uint8_t DISP_STATIONARY   = 0x20;
constexpr uint8_t DISP_POPUP        = 0x21;
constexpr uint8_t DISP_CFG_CANCEL   = 0x00;
constexpr uint8_t DISP_CFG_2LINE    = 0x01; // 2 lines: Name + Text Value (auto-trigger off)
constexpr uint8_t DISP_CFG_3LINE    = 0x02; // 3 lines: Title + Main Name + Value/Sub
constexpr uint8_t DISP_CFG_GRID2X4  = 0x03; // 1 Title + 2x4 (8-cell) label grid
constexpr uint8_t DISP_CFG_SHOW     = 0x7F; // Trigger/display current text contents

inline size_t buildPadRgb(uint8_t* out, uint8_t padNote, uint8_t r, uint8_t g, uint8_t b) {
  const uint8_t msg[13] = {
    0xF0, 0x00, 0x20, 0x29, 0x02, 0x13,
    0x01, 0x43,
    static_cast<uint8_t>(padNote & 0x7F),
    static_cast<uint8_t>(r & 0x7F), static_cast<uint8_t>(g & 0x7F), static_cast<uint8_t>(b & 0x7F),
    0xF7
  };
  std::memcpy(out, msg, sizeof(msg));
  return sizeof(msg);
}

inline size_t buildDisplayConfig(uint8_t* out, uint8_t target, uint8_t config = DISP_CFG_2LINE) {
  const uint8_t msg[10] = {
    0xF0, 0x00, 0x20, 0x29, 0x02, 0x13,
    0x04, static_cast<uint8_t>(target & 0x7F), static_cast<uint8_t>(config & 0x7F),
    0xF7
  };
  std::memcpy(out, msg, sizeof(msg));
  return sizeof(msg);
}

inline size_t buildDisplayTrigger(uint8_t* out, uint8_t target) {
  return buildDisplayConfig(out, target, DISP_CFG_SHOW);
}

inline size_t buildDisplayText(uint8_t* out, size_t maxOut, uint8_t target, uint8_t field, const char* text) {
  const uint8_t hdr[9] = {
    0xF0, 0x00, 0x20, 0x29, 0x02, 0x13,
    0x06, static_cast<uint8_t>(target & 0x7F), static_cast<uint8_t>(field & 0x7F)
  };
  if (maxOut < sizeof(hdr) + 1) return 0;
  std::memcpy(out, hdr, sizeof(hdr));
  size_t pos = sizeof(hdr);
  while (*text && pos + 1 < maxOut) {
    uint8_t c = static_cast<uint8_t>(*text++);
    if (c < 0x20 || c > 0x7E) c = ' ';
    out[pos++] = c;
  }
  out[pos++] = 0xF7;
  return pos;
}

inline uint8_t padNoteForIndex(uint8_t idx) {
  return (idx < 8) ? PAD_TOP_ROW[idx] : PAD_BOT_ROW[idx - 8];
}

inline int8_t padIndexFromNote(uint8_t note) {
  for (uint8_t i = 0; i < 8; ++i) {
    if (note == PAD_TOP_ROW[i]) return static_cast<int8_t>(i);
    if (note == PAD_BOT_ROW[i]) return static_cast<int8_t>(8 + i);
  }
  return -1;
}

} // namespace lk4

// Semantic event callback interface emitted by LaunchkeyMk4.
class Lk4Handler {
public:
  virtual ~Lk4Handler() = default;
  virtual void onLk4Connected() {}
  virtual void onLk4Disconnected() {}
  virtual void onLk4Activity(uint32_t nowMs) { (void)nowMs; }
  virtual void onLk4KeybedMsg(const mc::MidiMsg& ev) { (void)ev; }
  virtual void onLk4Shift(bool held) { (void)held; }
  virtual void onLk4EncModeReport(uint8_t hwMode) { (void)hwMode; }
  virtual void onLk4PadModeReport(uint8_t padMode) { (void)padMode; }
  virtual void onLk4PadPress(uint8_t padIdx, uint8_t vel) { (void)padIdx; (void)vel; }
  virtual void onLk4PadRelease(uint8_t padIdx) { (void)padIdx; }
  virtual void onLk4Encoder(uint8_t encIdx, int val, bool isRel) { (void)encIdx; (void)val; (void)isRel; }
  virtual void onLk4DawButton(uint8_t cc, bool pressed) { (void)cc; (void)pressed; }
};

// Reusable microcell hardware surface driver for the Novation Launchkey Mini MK4.
// Wraps an mc::UsbMidiLink (any host stack) and owns DAW handshake, relative encoder negotiation,
// delta-cached 2x8 RGB pads + DAW button LEDs, and 0x20/0x21 OLED rendering.
class LaunchkeyMk4 {
public:
  explicit LaunchkeyMk4(mc::UsbMidiLink& usbHost) : usb(usbHost) {}

  bool isConnected() const { return wasConnected; }
  bool isDawActive() const { return dawActive; }

  // Non-blocking poll: handles USB hot-plug transitions and drains all pending MIDI events.
  void task(Lk4Handler& handler) {
    usb.task();

    bool nowConnected = usb.isConnected();
    if (nowConnected && !wasConnected) {
      delay(150);
      enterDawMode();
      handler.onLk4Connected();
    } else if (!nowConnected && wasConnected) {
      dawActive = false;
      triedAltRel = false;
      padCacheValid = false;
      btnCacheValid = false;
      mc::logPrintf("USB MIDI disconnected");
      handler.onLk4Disconnected();
    }
    wasConnected = nowConnected;

    mc::MidiMsg ev;
    while (usb.popEvent(ev)) {
      dispatchRaw(ev, handler);
    }
  }

  // Our own mode writes come back as CC 30 reports; those echoes are swallowed (see dispatchRaw).
  void setEncoderMode(uint8_t hwMode) {
    const uint8_t msg[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_MODE_CC, hwMode};
    usb.send(lk4::DAW_PORT, msg, sizeof(msg));
    sentEncMode   = hwMode;
    sentEncModeMs = millis();
    onEncoderModeChanged();
  }

  // Delta-cached 2x8 RGB pad write (call commitPads() after writing all 16 pads).
  void setPadRgb(uint8_t idx, uint8_t r, uint8_t g, uint8_t b) {
    if (idx >= 16) return;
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
    usb.send(lk4::DAW_PORT, buf, lk4::buildPadRgb(buf, lk4::padNoteForIndex(idx), r, g, b));
  }

  void commitPads() { padCacheValid = true; }

  // Force a full LED repaint (e.g. after the device drew its own pad mode over our DAW pads).
  void invalidateLeds() {
    padCacheValid = false;
    btnCacheValid = false;
  }

  // Delta-cached DAW button LED write (slots 0..7; call commitButtons() after writing).
  void setButtonLed(uint8_t slot, uint8_t status, uint8_t cc, uint8_t paletteColor) {
    if (slot >= 8) return;
    if (btnCacheValid &&
        btnLedCache[slot][0] == status &&
        btnLedCache[slot][1] == paletteColor) {
      return;
    }
    btnLedCache[slot][0] = status;
    btnLedCache[slot][1] = paletteColor;
    const uint8_t msg[3] = {status, cc, paletteColor};
    usb.send(lk4::DAW_PORT, msg, sizeof(msg));
  }

  void commitButtons() { btnCacheValid = true; }

  void showStationaryOled(const char* line0, const char* line1) {
    sendOledTarget2(lk4::DISP_STATIONARY, line0, line1);
  }

  void showStationaryOled3(const char* title, const char* mainLine, const char* subLine) {
    sendOledTarget3(lk4::DISP_STATIONARY, title, mainLine, subLine);
  }

  void showPopupOled(const char* line0, const char* line1) {
    sendOledTarget2(lk4::DISP_POPUP, line0, line1);
  }

  void showPopupOled3(const char* title, const char* mainLine, const char* subLine) {
    sendOledTarget3(lk4::DISP_POPUP, title, mainLine, subLine);
  }

  // Native Launchkey MK4 Arrangement 0x03: 1 title + 2x4 (8-cell) encoder/pad map popup.
  void showPopupGrid2x4(const char* title, const char* const cells[8]) {
    uint8_t buf[44];
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, lk4::DISP_POPUP, lk4::DISP_CFG_GRID2X4));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_POPUP, 0, title ? title : ""));
    for (uint8_t i = 0; i < 8; ++i) {
      usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), lk4::DISP_POPUP, i + 1,
                                                         (cells && cells[i]) ? cells[i] : "-"));
    }
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayTrigger(buf, lk4::DISP_POPUP));
  }

private:
  mc::UsbMidiLink& usb;
  bool wasConnected  = false;
  bool dawActive     = false;
  bool triedAltRel   = false;
  static constexpr uint8_t  ABS_UNKNOWN    = 0xFF;
  static constexpr uint32_t ECHO_WINDOW_MS = 400;
  uint8_t  absPos[8]     = {ABS_UNKNOWN, ABS_UNKNOWN, ABS_UNKNOWN, ABS_UNKNOWN,
                            ABS_UNKNOWN, ABS_UNKNOWN, ABS_UNKNOWN, ABS_UNKNOWN};
  uint8_t  sentEncMode   = 0;
  uint32_t sentEncModeMs = 0;

  // An encoder-mode switch can drop the Launchkey back to absolute output: re-request relative
  // encoders and forget absolute positions (they belong to the previous mode).
  void onEncoderModeChanged() {
    const uint8_t relEnc[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x7F};
    usb.send(lk4::DAW_PORT, relEnc, sizeof(relEnc));
    for (auto& p : absPos) p = ABS_UNKNOWN;
  }
  uint8_t padRgbCache[16][3] = {};
  bool    padCacheValid      = false;
  uint8_t btnLedCache[8][2]  = {};
  bool    btnCacheValid      = false;

  void enterDawMode() {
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
    mc::logPrintf("USB MIDI connected -> DAW mode + RelEnc active");
  }

  void sendOledTarget2(uint8_t target, const char* line0, const char* line1) {
    uint8_t buf[44];
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, target, lk4::DISP_CFG_2LINE));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), target, 0, line0 ? line0 : ""));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), target, 1, line1 ? line1 : ""));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayTrigger(buf, target));
  }

  void sendOledTarget3(uint8_t target, const char* line0, const char* line1, const char* line2) {
    uint8_t buf[44];
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayConfig(buf, target, lk4::DISP_CFG_3LINE));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), target, 0, line0 ? line0 : ""));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), target, 1, line1 ? line1 : ""));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayText(buf, sizeof(buf), target, 2, line2 ? line2 : ""));
    usb.send(lk4::DAW_PORT, buf, lk4::buildDisplayTrigger(buf, target));
  }

  void dispatchRaw(const mc::MidiMsg& ev, Lk4Handler& handler) {
    handler.onLk4Activity(millis());

    // 1. Port 0: Standard keybed, pitch, mod, sustain, custom modes
    if (ev.port == lk4::MIDI_PORT) {
      handler.onLk4KeybedMsg(ev);
      return;
    }

    // 2. Port 1 Ch 7: Feature Reports (Shift / Encoder Mode)
    if (ev.status == lk4::FEATURE_CC_STATUS) {
      if (ev.data1 == lk4::FEATURE_SHIFT_CC) {
        handler.onLk4Shift(ev.data2 > 0);
      } else if (ev.data1 == lk4::FEATURE_ENC_MODE_CC) {
        bool echo = (ev.data2 == sentEncMode) && (millis() - sentEncModeMs < ECHO_WINDOW_MS);
        sentEncMode = 0;
        onEncoderModeChanged();
        if (!echo) handler.onLk4EncModeReport(ev.data2);
      } else if (ev.data1 == lk4::FEATURE_PAD_MODE_CC) {
        mc::logPrintf("LK4 pad mode report: 0x%02X", ev.data2);
        handler.onLk4PadModeReport(ev.data2);
      }
      return;
    }

    // 3. Port 1: 2x8 DAW Pads
    if (ev.isNoteOn()) {
      int8_t idx = lk4::padIndexFromNote(ev.data1);
      if (idx >= 0) handler.onLk4PadPress(static_cast<uint8_t>(idx), ev.data2);
      return;
    }
    if (ev.isNoteOff()) {
      int8_t idx = lk4::padIndexFromNote(ev.data1);
      if (idx >= 0) handler.onLk4PadRelease(static_cast<uint8_t>(idx));
      return;
    }

    // 4. Port 1 Ch 16: Relative/Absolute Encoders
    if (ev.status == 0xBF) {
      if (ev.data1 >= lk4::ENCODER_REL_CC_START && ev.data1 <= lk4::ENCODER_REL_CC_END) {
        uint8_t encIdx = ev.data1 - lk4::ENCODER_REL_CC_START;
        int delta = static_cast<int>(ev.data2) - 64;
        if (delta != 0) handler.onLk4Encoder(encIdx, delta, true);
        return;
      }
      if (ev.data1 >= lk4::ENCODER_ABS_CC_START && ev.data1 <= lk4::ENCODER_ABS_CC_END) {
        if (!triedAltRel) {
          triedAltRel = true;
          const uint8_t relEncAlt[3] = {lk4::FEATURE_CC_STATUS, lk4::FEATURE_ENC_REL_CC, 0x01};
          usb.send(lk4::DAW_PORT, relEncAlt, sizeof(relEncAlt));
          mc::logPrintf("Abs encoder CC seen; retried B6 45 01");
        }
        // Absolute fallback: turn positions into deltas per encoder, so values never jump to the
        // hardware position and each parameter stays decoupled. The first message only syncs.
        uint8_t encIdx = ev.data1 - lk4::ENCODER_ABS_CC_START;
        uint8_t last = absPos[encIdx];
        absPos[encIdx] = ev.data2;
        int delta = static_cast<int>(ev.data2) - static_cast<int>(last);
        if (last != ABS_UNKNOWN && delta != 0) handler.onLk4Encoder(encIdx, delta, true);
        return;
      }
    }

    // 5. Port 1 Ch 1/16: DAW Control Buttons
    if (ev.status == 0xB0 || ev.status == 0xBF) {
      handler.onLk4DawButton(ev.data1, ev.data2 > 0);
    }
  }
};

}  // namespace surface
}  // namespace mc
