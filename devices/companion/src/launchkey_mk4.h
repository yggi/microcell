#pragma once
#include <Arduino.h>
#include <cstring>

namespace lk4 {

constexpr uint8_t DAW_PORT             = 1;
constexpr uint8_t MIDI_PORT            = 0;
constexpr uint8_t DAW_MODE_NOTE        = 0x0C; // 9F 0C 7F on Port 1
constexpr uint8_t FEATURE_CC_STATUS    = 0xB6; // Channel 7 CC (Feature Controls)
constexpr uint8_t FEATURE_ENC_REL_CC   = 0x45; // CC 69: DAW Encoder Relative output (On/Off)
constexpr uint8_t ENCODER_ABS_CC_START = 21;   // 0x15..0x1C (Absolute mode, Ch 16)
constexpr uint8_t ENCODER_ABS_CC_END   = 28;
constexpr uint8_t ENCODER_REL_CC_START = 85;   // 0x55..0x5C (Relative mode, Ch 16)
constexpr uint8_t ENCODER_REL_CC_END   = 92;

// DAW Pad notes (Ch 1 on Port 1)
constexpr uint8_t PAD_TOP_ROW[8] = {96, 97, 98, 99, 100, 101, 102, 103};
constexpr uint8_t PAD_BOT_ROW[8] = {112, 113, 114, 115, 116, 117, 118, 119};

// OLED Display Targets & Config Special Values
constexpr uint8_t DISP_ENCODER_BASE = 0x15; // 0x15..0x1C encoder temp displays
constexpr uint8_t DISP_STATIONARY   = 0x20;
constexpr uint8_t DISP_POPUP        = 0x21;
constexpr uint8_t DISP_CFG_CANCEL   = 0x00;
constexpr uint8_t DISP_CFG_2LINE    = 0x01; // 2 lines: Name + Text Value (auto-trigger off)
constexpr uint8_t DISP_CFG_SHOW     = 0x7F; // Trigger/display current text contents

inline size_t buildPadRgb(uint8_t* out, uint8_t padNote, uint8_t r, uint8_t g, uint8_t b) {
  const uint8_t msg[13] = {
    0xF0, 0x00, 0x20, 0x29, 0x02, 0x13,
    0x01, 0x43,
    uint8_t(padNote & 0x7F),
    uint8_t(r & 0x7F), uint8_t(g & 0x7F), uint8_t(b & 0x7F),
    0xF7
  };
  std::memcpy(out, msg, sizeof(msg));
  return sizeof(msg);
}

inline size_t buildDisplayConfig(uint8_t* out, uint8_t target, uint8_t config = DISP_CFG_2LINE) {
  const uint8_t msg[10] = {
    0xF0, 0x00, 0x20, 0x29, 0x02, 0x13,
    0x04, uint8_t(target & 0x7F), uint8_t(config & 0x7F),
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
    0x06, uint8_t(target & 0x7F), uint8_t(field & 0x7F)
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

} // namespace lk4
