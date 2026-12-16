#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#ifdef ARDUINO
#include <Arduino.h>
#include <Wire.h>
#endif

// A Goodix GT911 capacitive touch controller, polled over I2C: up to five fingers, each with the
// track id the chip keeps while it stays down. Read from the GT911 datasheet (registers 0x8140 product
// id, 0x814E status, 0x814F + 8 i points) and the Guition 4848S040 lab's notes
// (github.com/Figment-Sieve-Industries/esp32-4848s040-lab docs/05-touch-gt911.md @ a5be6af): a
// release comes as "ready" with zero points, and the status is written back to 0 after each read.
// Boards that leave INT and RST unwired (the 4848S040) can only poll, at the address the chip latched
// at power-up (0x5D, else 0x14). Not yet run on hardware here.
namespace mc::in {

struct TouchPoint {
  uint8_t id = 0;  // the chip's track id: the same finger keeps it until it lifts
  int16_t x = 0, y = 0;
  uint16_t size = 0;
};

namespace gt911 {
static constexpr uint16_t REG_PRODUCT_ID = 0x8140;
static constexpr uint16_t REG_STATUS = 0x814E;
static constexpr uint16_t REG_POINTS = 0x814F;
static constexpr uint8_t MAX_POINTS = 5;
static constexpr uint8_t POINT_BYTES = 8;

// The status byte: nothing new (-1), or how many points are down (0 = all lifted).
inline int pointsIn(uint8_t status) {
  if (!(status & 0x80)) return -1;
  const int n = status & 0x0F;
  return n > MAX_POINTS ? MAX_POINTS : n;
}

// One point's eight bytes, little-endian, as the chip lays them out.
inline TouchPoint parsePoint(const uint8_t* b) {
  TouchPoint p;
  p.id = b[0];
  p.x = static_cast<int16_t>(b[1] | (b[2] << 8));
  p.y = static_cast<int16_t>(b[3] | (b[4] << 8));
  p.size = static_cast<uint16_t>(b[5] | (b[6] << 8));
  return p;
}
}  // namespace gt911

#ifdef ARDUINO
class Gt911 {
public:
  // The bus started here; true once the chip answers with its product id ("911") at either address.
  bool begin(TwoWire& wire, int sda, int scl, uint32_t hz = 400000) {
    bus = &wire;
    bus->begin(sda, scl, hz);
    for (uint8_t a : {static_cast<uint8_t>(0x5D), static_cast<uint8_t>(0x14)}) {
      addr = a;
      uint8_t id[4] = {};
      if (readRegs(gt911::REG_PRODUCT_ID, id, sizeof(id)) && id[0] == '9' && id[1] == '1' && id[2] == '1') {
        std::memcpy(productId, id, 4);
        productId[4] = '\0';
        ok = true;
        return true;
      }
    }
    ok = false;
    return false;
  }

  // The fingers down now: -1 when the chip had nothing new (keep the last points), else how many
  // (0 = every finger lifted).
  int read(TouchPoint* out, int cap) {
    if (!ok) return -1;
    uint8_t status = 0;
    if (!readRegs(gt911::REG_STATUS, &status, 1)) return -1;
    int n = gt911::pointsIn(status);
    if (n < 0) return -1;
    if (n > cap) n = cap;
    if (n > 0) {
      uint8_t raw[gt911::MAX_POINTS * gt911::POINT_BYTES];
      if (!readRegs(gt911::REG_POINTS, raw, static_cast<size_t>(n) * gt911::POINT_BYTES)) n = 0;
      for (int i = 0; i < n; ++i) out[i] = gt911::parsePoint(raw + i * gt911::POINT_BYTES);
    }
    writeReg(gt911::REG_STATUS, 0);  // the chip fills the buffer again only once this is cleared
    return n;
  }

  bool found() const { return ok; }
  uint8_t address() const { return addr; }
  const char* product() const { return productId; }

private:
  bool readRegs(uint16_t reg, uint8_t* buf, size_t len) {
    bus->beginTransmission(addr);
    bus->write(static_cast<uint8_t>(reg >> 8));
    bus->write(static_cast<uint8_t>(reg & 0xFF));
    if (bus->endTransmission(false) != 0) return false;
    if (bus->requestFrom(addr, static_cast<uint8_t>(len)) != len) return false;
    for (size_t i = 0; i < len; ++i) buf[i] = static_cast<uint8_t>(bus->read());
    return true;
  }
  bool writeReg(uint16_t reg, uint8_t v) {
    bus->beginTransmission(addr);
    bus->write(static_cast<uint8_t>(reg >> 8));
    bus->write(static_cast<uint8_t>(reg & 0xFF));
    bus->write(v);
    return bus->endTransmission() == 0;
  }

  TwoWire* bus = nullptr;
  uint8_t addr = 0x5D;
  bool ok = false;
  char productId[5] = "";
};
#endif

}  // namespace mc::in
