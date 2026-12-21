#pragma once
#include <Arduino.h>
// 0 in a device without a network: the ring buffer alone, and none of Wi-Fi linked for it.
#ifndef MC_LOG_UDP
#define MC_LOG_UDP 1
#endif
#if MC_LOG_UDP
#include <WiFiUdp.h>
#endif
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace mc {

// Thread-safe ring-buffer logger with optional non-blocking UDP broadcast (port 5555).
// Never prints to UART0/Serial so UART0 remains free for dedicated hardware MIDI output.
class RemoteLog {
public:
  static constexpr uint16_t UDP_PORT  = 5555;
  static constexpr size_t   MAX_LINES = 64;
  static constexpr size_t   LINE_LEN  = 96;

#if MC_LOG_UDP
  void setNetworkActive(bool enabled) {
    ensureUdpMutex();
    if (udpMutex) xSemaphoreTake(udpMutex, portMAX_DELAY);
    if (enabled && !netActive) {
      netActive = udp.begin(0);
    } else if (!enabled && netActive) {
      udp.stop();
      netActive = false;
    }
    if (udpMutex) xSemaphoreGive(udpMutex);
  }
#endif

  void clear() {
    portENTER_CRITICAL(&ringMux);
    head = 0;
    count = 0;
    portEXIT_CRITICAL(&ringMux);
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

    char formatted[LINE_LEN];
    int len = snprintf(formatted, LINE_LEN, "[%02lu:%02lu.%03lu] %s",
                       static_cast<unsigned long>(mins),
                       static_cast<unsigned long>(secs),
                       static_cast<unsigned long>(remMs), msg);
    if (len < 0) len = 0;
    if (static_cast<size_t>(len) >= LINE_LEN) len = LINE_LEN - 1;

    portENTER_CRITICAL(&ringMux);
    std::memcpy(lines[head], formatted, static_cast<size_t>(len) + 1);
    head = (head + 1) % MAX_LINES;
    if (count < MAX_LINES) ++count;
    ++seq;
#if MC_LOG_UDP
    bool doUdp = netActive;
#endif
    portEXIT_CRITICAL(&ringMux);

#if MC_LOG_UDP
    // Non-blocking try-lock for UDP broadcast so RT MIDI/clock tasks never stall on LwIP
    if (doUdp && udpMutex && xSemaphoreTake(udpMutex, 0) == pdTRUE) {
      if (netActive && udp.beginPacket(IPAddress(255, 255, 255, 255), UDP_PORT)) {
        udp.write(reinterpret_cast<const uint8_t*>(formatted), static_cast<size_t>(len));
        udp.write(static_cast<uint8_t>('\n'));
        udp.endPacket();
      }
      xSemaphoreGive(udpMutex);
    }
#endif
  }

  void dumpTo(String& out) const {
    char snap[MAX_LINES][LINE_LEN];
    size_t n = 0;
    portENTER_CRITICAL(&ringMux);
    n = count;
    size_t start = (count < MAX_LINES) ? 0 : head;
    for (size_t i = 0; i < n; ++i) {
      size_t idx = (start + i) % MAX_LINES;
      std::memcpy(snap[i], lines[idx], LINE_LEN);
    }
    portEXIT_CRITICAL(&ringMux);

    out.reserve(n * 48 + 32);
    for (size_t i = 0; i < n; ++i) {
      out += snap[i];
      out += '\n';
    }
  }

  uint32_t sequence() const { return seq; }

private:
  char lines[MAX_LINES][LINE_LEN] = {};
  size_t head = 0;
  size_t count = 0;
  volatile uint32_t seq = 0;
  mutable portMUX_TYPE ringMux = portMUX_INITIALIZER_UNLOCKED;
#if MC_LOG_UDP
  WiFiUDP udp;
  volatile bool netActive = false;
  SemaphoreHandle_t udpMutex = nullptr;

  void ensureUdpMutex() {
    if (!udpMutex) udpMutex = xSemaphoreCreateMutex();
  }
#endif
};

inline RemoteLog log;

inline void logPrintf(const char* fmt, ...) {
  char buf[RemoteLog::LINE_LEN - 14];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  log.printf("%s", buf);
}

} // namespace mc
