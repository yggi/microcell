#pragma once
// The Tab5's clock, an Epson RX8130 at 0x32 on the internal I2C, as fifth uses it: the time a set is
// saved at, and the date its name starts with. The chip keeps the year as two BCD digits; after its
// backup ran down it holds whatever its registers hold, and a garbage year can still be valid BCD: the
// fourth hardware run (2026-12-14) read 2080, which M5Unified takes as a valid date. So a date before
// this firmware was built, or more than 20 years after, is no date: the clock is set to the build time
// (the best time a device without Wi-Fi knows) and the time-lost flag cleared.
// Writes go register by register: the second run saw M5Unified's 7-byte write refused while single
// writes to the same chip work.
#include <Arduino.h>
#include <M5Unified.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <microcell/log.h>

#include "board_tab5.h"

namespace fifth {
namespace rtc {

// __DATE__ ("Dec 14 2026") and __TIME__ ("15:04:05") as the RTC's date and time
inline m5::rtc_datetime_t buildTime() {
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  m5::rtc_datetime_t dt;
  const char* date = __DATE__;
  const char* time = __TIME__;
  dt.date.month = static_cast<int8_t>((std::strstr(months, std::string(date, 3).c_str()) - months) / 3 + 1);
  dt.date.date = static_cast<int8_t>(std::atoi(date + 4));
  dt.date.year = static_cast<int16_t>(std::atoi(date + 7));
  dt.time.hours = static_cast<int8_t>(std::atoi(time));
  dt.time.minutes = static_cast<int8_t>(std::atoi(time + 3));
  dt.time.seconds = static_cast<int8_t>(std::atoi(time + 6));
  // Zeller's rule, Sunday = 0, as the RX8130's weekday bit wants it
  int y = dt.date.year, m = dt.date.month;
  if (m < 3) {
    m += 12;
    --y;
  }
  const int h = (dt.date.date + 13 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400) % 7;
  dt.date.weekDay = static_cast<int8_t>((h + 6) % 7);
  return dt;
}

inline uint8_t toBcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

// RX8130 0x10-0x16: seconds, minutes, hours, weekday (one bit), day, month, year (BCD)
inline bool writeByRegister(const m5::rtc_datetime_t& dt) {
  const uint8_t v[7] = {toBcd(dt.time.seconds), toBcd(dt.time.minutes), toBcd(dt.time.hours),
                        static_cast<uint8_t>(1u << (dt.date.weekDay & 7)), toBcd(dt.date.date),
                        toBcd(dt.date.month), toBcd(dt.date.year % 100)};
  bool ok = true;
  for (uint8_t i = 0; i < 7; ++i) ok &= M5.In_I2C.writeRegister8(board::ADDR_RX8130, 0x10 + i, v[i], 400000);
  // the flag register (0x1D) is write-0-to-clear: 0xFD clears VLF (bit 1, "voltage was low, time
  // lost") alone (Epson RX8130CE application manual; read, not run)
  M5.In_I2C.writeRegister8(board::ADDR_RX8130, 0x1D, 0xFD, 400000);
  return ok;
}

// A date this firmware can believe: from its build year to 20 years on.
inline bool plausible(const m5::rtc_datetime_t& dt) {
  const int built = buildTime().date.year;
  return dt.date.year >= built && dt.date.year < built + 20;
}

// What the clock says, if it says something believable.
inline bool now(m5::rtc_datetime_t& dt) { return M5.Rtc.isEnabled() && M5.Rtc.getDateTime(&dt) && plausible(dt); }

// At boot: a clock with no believable date is set to the build time. True when it then has one.
inline bool ensure() {
  if (!M5.Rtc.isEnabled()) return false;
  m5::rtc_datetime_t dt;
  if (now(dt)) return true;
  uint8_t r[7] = {};
  M5.In_I2C.readRegister(board::ADDR_RX8130, 0x10, r, sizeof(r), 400000);
  mc::logPrintf("fifth clock: no believable date (10-16 %02x %02x %02x %02x %02x %02x %02x): set to the build time", r[0],
                r[1], r[2], r[3], r[4], r[5], r[6]);
  writeByRegister(buildTime());
  return now(dt);
}

// "2026-12-15T06:12:00", or empty when the clock has no believable date.
inline std::string iso() {
  m5::rtc_datetime_t dt;
  if (!now(dt)) return "";
  char b[24];
  std::snprintf(b, sizeof(b), "%04d-%02d-%02dT%02d:%02d:%02d", dt.date.year, dt.date.month, dt.date.date, dt.time.hours,
                dt.time.minutes, dt.time.seconds);
  return b;
}

}  // namespace rtc
}  // namespace fifth
