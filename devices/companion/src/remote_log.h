#pragma once
#include <Arduino.h>
#include <WiFiUdp.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>

class RemoteLog {
public:
  static constexpr uint16_t UDP_PORT  = 5555;
  static constexpr size_t   MAX_LINES = 64;
  static constexpr size_t   LINE_LEN  = 96;

  void setNetworkActive(bool enabled) {
    if (enabled && !netActive) {
      netActive = udp.begin(0);
    } else if (!enabled && netActive) {
      udp.stop();
      netActive = false;
    }
  }

  void clear() {
    head = 0;
    count = 0;
  }

  void printf(const char* fmt, ...) {
    char msg[LINE_LEN - 14];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    uint32_t ms = millis();
    uint32_t secs = ms / 1000;
    uint32_t mins = (secs / 60) % 100;
    secs %= 60;
    uint32_t remMs = ms % 1000;

    char* slot = lines[head];
    int len = snprintf(slot, LINE_LEN, "[%02lu:%02lu.%03lu] %s",
                       static_cast<unsigned long>(mins),
                       static_cast<unsigned long>(secs),
                       static_cast<unsigned long>(remMs), msg);
    if (len < 0) len = 0;
    if (static_cast<size_t>(len) >= LINE_LEN) len = LINE_LEN - 1;

    head = (head + 1) % MAX_LINES;
    if (count < MAX_LINES) ++count;
    ++seq;

    if (netActive) {
      if (udp.beginPacket(IPAddress(255, 255, 255, 255), UDP_PORT)) {
        udp.write(reinterpret_cast<const uint8_t*>(slot), static_cast<size_t>(len));
        udp.write(static_cast<uint8_t>('\n'));
        udp.endPacket();
      }
    }
  }

  void dumpTo(String& out) const {
    out.reserve(count * 48 + 32);
    size_t start = (count < MAX_LINES) ? 0 : head;
    for (size_t i = 0; i < count; ++i) {
      size_t idx = (start + i) % MAX_LINES;
      out += lines[idx];
      out += '\n';
    }
  }

  uint32_t sequence() const { return seq; }

private:
  char lines[MAX_LINES][LINE_LEN] = {};
  size_t head = 0;
  size_t count = 0;
  uint32_t seq = 0;
  WiFiUDP udp;
  bool netActive = false;
};

inline RemoteLog remoteLog;

inline void logPrintf(const char* fmt, ...) {
  char buf[RemoteLog::LINE_LEN - 14];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  remoteLog.printf("%s", buf);
}
