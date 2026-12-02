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

} // namespace mc
