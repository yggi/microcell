#pragma once
#include <Arduino.h>
class WiFiUDP {
public:
  bool begin(uint16_t) { return false; }
  void stop() {}
  bool beginPacket(IPAddress, uint16_t) { return false; }
  size_t write(const uint8_t*, size_t n) { return n; }
  size_t write(uint8_t) { return 1; }
  bool endPacket() { return true; }
};
