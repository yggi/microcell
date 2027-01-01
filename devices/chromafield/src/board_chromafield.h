#pragma once
// ChromaField's board beyond what device.microcell says of it (declared_board.h): the LEDs' supply, and its DIN MIDI in on
// pins that NVS may move.
#include <microcell/uart_midi.h>

#include "declared.h"
#include "declared_board.h"

namespace board::chromafield {

constexpr uint8_t  LED_MAX_VOLTS       = 5;
constexpr uint32_t LED_MAX_MA          = 3000; // Hardware safety power limit

inline mc::UartMidiInConfig makeMidiInConfig(int rxPin = MIDI_RX_PIN, int txPin = MIDI_TX_PIN) {
  return {&Serial1, rxPin, txPin, 256, 31250, 0, "UART1-MIDI-IN"};
}

} // namespace board::chromafield
