#pragma once
#include <Arduino.h>
#include <vector>

namespace lk4 {

// Launchkey Mini MK4 SysEx header (Mini SKU = 0x13; full-size MK4 = 0x14)
constexpr uint8_t SYSEX_HEADER[6] = { 0xF0, 0x00, 0x20, 0x29, 0x02, 0x13 };

// DAW mode handshake (sent on DAW In/Out USB port, Ch 16, Note 12)
constexpr uint8_t DAW_MODE_CHANNEL = 16;
constexpr uint8_t DAW_MODE_NOTE    = 0x0C;

// Launchkey DAW mode top-row & bottom-row pad notes (Ch 1 in DAW pad mode)
constexpr uint8_t PAD_TOP_ROW[8] = { 96, 97, 98, 99, 100, 101, 102, 103 };
constexpr uint8_t PAD_BOT_ROW[8] = { 112, 113, 114, 115, 116, 117, 118, 119 };

// Encoders 1..8 in DAW Plugin mode (CC 21..28, Ch 16)
constexpr uint8_t ENCODER_CC_START = 21;
constexpr uint8_t ENCODER_CC_END   = 28;

// Build RGB Pad Color SysEx: F0 00 20 29 02 13 01 43 <pad> <r> <g> <b> F7
inline std::vector<uint8_t> buildPadRgbSysEx(uint8_t padNote, uint8_t r, uint8_t g, uint8_t b) {
  std::vector<uint8_t> msg(SYSEX_HEADER, SYSEX_HEADER + 6);
  msg.push_back(0x01);
  msg.push_back(0x43);
  msg.push_back(padNote & 0x7F);
  msg.push_back(r & 0x7F);
  msg.push_back(g & 0x7F);
  msg.push_back(b & 0x7F);
  msg.push_back(0xF7);
  return msg;
}

// Configure Stationary Display (Target 0x20, 2-line arrangement 0x01)
inline std::vector<uint8_t> buildDisplayConfigSysEx(uint8_t target = 0x20, uint8_t config = 0x01) {
  std::vector<uint8_t> msg(SYSEX_HEADER, SYSEX_HEADER + 6);
  msg.push_back(0x04);
  msg.push_back(target & 0x7F);
  msg.push_back(config & 0x7F);
  msg.push_back(0xF7);
  return msg;
}

// Set Display Text: F0 00 20 29 02 13 06 <target> <field> <ascii...> F7
inline std::vector<uint8_t> buildDisplayTextSysEx(uint8_t target, uint8_t field, const char* text) {
  std::vector<uint8_t> msg(SYSEX_HEADER, SYSEX_HEADER + 6);
  msg.push_back(0x06);
  msg.push_back(target & 0x7F);
  msg.push_back(field & 0x7F);
  while (*text) {
    msg.push_back(static_cast<uint8_t>(*text++) & 0x7F);
  }
  msg.push_back(0xF7);
  return msg;
}

} // namespace lk4
