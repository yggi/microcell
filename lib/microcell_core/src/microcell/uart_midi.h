#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "midi.h"

namespace mc {

struct UartMidiConfig {
  HardwareSerial* uart      = nullptr;
  int             txPin     = -1;
  int             rxPin     = -1;
  size_t          txBufSize = 256;
  uint32_t        baud      = 31250;
  const char*     name      = "UART-MIDI";
};

// Config-driven hardware UART MIDI output port with per-port mutex and TX activity tracking.
class UartMidiPort : public MidiOut {
public:
  explicit UartMidiPort(const UartMidiConfig& cfg) : cfg(cfg) {}

  void begin() {
    if (!txMutex) txMutex = xSemaphoreCreateRecursiveMutex();
    if (!cfg.uart) return;
    if (cfg.txBufSize > 0) cfg.uart->setTxBufferSize(cfg.txBufSize);
    cfg.uart->begin(cfg.baud, SERIAL_8N1, cfg.rxPin, cfg.txPin);
  }

  void writeRaw(const uint8_t* data, size_t len, bool markActivity = true) override {
    if (!cfg.uart || !data || len == 0) return;
    if (txMutex) xSemaphoreTakeRecursive(txMutex, portMAX_DELAY);
    cfg.uart->write(data, len);
    if (markActivity) {
      lastTxMs = millis();
      seenTx = true;
    }
    if (txMutex) xSemaphoreGiveRecursive(txMutex);
  }

  bool isActive(uint32_t nowMs, uint32_t winMs = 120) const override {
    return seenTx && (nowMs - lastTxMs < winMs);
  }

  const UartMidiConfig& config() const { return cfg; }
  const char* name() const { return cfg.name; }

private:
  UartMidiConfig cfg;
  SemaphoreHandle_t txMutex = nullptr;
  volatile uint32_t lastTxMs = 0;
  volatile bool seenTx = false;
};

struct UartMidiInConfig {
  HardwareSerial* uart      = nullptr;
  int             rxPin     = -1;
  int             txPin     = -1;
  size_t          rxBufSize = 256;
  uint32_t        baud      = 31250;
  uint8_t         portId    = 0;
  const char*     name      = "UART-MIDI-IN";
};

// Config-driven hardware UART MIDI input parser implementing mc::MidiIn.
// Supports Running Status, interleaved System Realtime (0xF8..0xFF) without corrupting
// running status, System Common skipping, and safe SysEx skipping.
class UartMidiIn : public MidiIn {
public:
  UartMidiIn() = default;
  explicit UartMidiIn(const UartMidiInConfig& c) : cfg(c) {}

  void begin() {
    begin(cfg);
  }

  void begin(const UartMidiInConfig& c) {
    cfg = c;
    resetParser();
    if (!cfg.uart) return;
    if (cfg.rxBufSize > 0) cfg.uart->setRxBufferSize(cfg.rxBufSize);
    cfg.uart->begin(cfg.baud, SERIAL_8N1, cfg.rxPin, cfg.txPin);
  }

  void begin(HardwareSerial& serial, int rxPin, int txPin = -1, size_t rxBufSize = 256) {
    UartMidiInConfig c = cfg;
    c.uart = &serial;
    c.rxPin = rxPin;
    c.txPin = txPin;
    c.rxBufSize = rxBufSize;
    begin(c);
  }

  bool poll(MidiMsg& out) override {
    if (!cfg.uart) return false;
    while (cfg.uart->available() > 0) {
      uint8_t b = static_cast<uint8_t>(cfg.uart->read());

      // 1. System Real-Time (0xF8..0xFF): may interleave anywhere without disturbing running status
      if (b >= 0xF8) {
        out = MidiMsg::realtime(b, cfg.portId);
        return true;
      }

      // 2. System Common & SysEx boundaries (0xF0..0xF7)
      if (b >= 0xF0) {
        runningStatus = 0;
        dataIdx = 0;
        if (b == 0xF0) {
          inSysEx = true;
          skipCommonBytes = 0;
        } else if (b == 0xF7) {
          inSysEx = false;
          skipCommonBytes = 0;
        } else {
          inSysEx = false;
          // 0xF1 (MTC) & 0xF3 (Song Select) take 1 data byte; 0xF2 (SPP) takes 2; 0xF6 (Tune) takes 0
          skipCommonBytes = (b == 0xF2) ? 2 : ((b == 0xF1 || b == 0xF3) ? 1 : 0);
        }
        continue;
      }

      // 3. Channel Voice Status (0x80..0xEF)
      if (b & 0x80) {
        inSysEx = false;
        skipCommonBytes = 0;
        runningStatus = b;
        dataIdx = 0;
        uint8_t cmd = b & 0xF0;
        expectedBytes = (cmd == 0xC0 || cmd == 0xD0) ? 1 : 2;
        continue;
      }

      // 4. Data byte (0x00..0x7F)
      if (inSysEx) continue;
      if (skipCommonBytes > 0) {
        --skipCommonBytes;
        continue;
      }
      if (runningStatus == 0) continue;

      dataBuf[dataIdx++] = b;
      if (dataIdx >= expectedBytes) {
        out.port   = cfg.portId;
        out.status = runningStatus;
        out.data1  = dataBuf[0];
        out.data2  = (expectedBytes > 1) ? dataBuf[1] : 0;
        dataIdx = 0;
        lastRxMs = millis();
        seenRx = true;
        return true;
      }
    }
    return false;
  }

  bool isActive(uint32_t nowMs, uint32_t winMs = 120) const override {
    return seenRx && (nowMs - lastRxMs < winMs);
  }

  const UartMidiInConfig& config() const { return cfg; }
  const char* name() const { return cfg.name; }

private:
  UartMidiInConfig cfg;
  uint8_t runningStatus = 0;
  uint8_t expectedBytes = 2;
  uint8_t dataBuf[2] = {0, 0};
  uint8_t dataIdx = 0;
  uint8_t skipCommonBytes = 0;
  bool inSysEx = false;
  volatile uint32_t lastRxMs = 0;
  volatile bool seenRx = false;

  void resetParser() {
    runningStatus = 0;
    expectedBytes = 2;
    dataIdx = 0;
    skipCommonBytes = 0;
    inSysEx = false;
  }
};

} // namespace mc
