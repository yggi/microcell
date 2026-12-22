#pragma once
// protocell's pins: a Waveshare ESP32-S3-Zero, the MAX98357A on its left edge. The pinout is the board's
// schematic's, the wiring its owner's (2026-12-21). Pure.
#include <cstdint>

namespace protocell::board {

// The amplifier. Its SD pin is on the board's 3V3, so it plays the left slot and has no shutdown but a stopped clock.
static constexpr int AMP_GAIN = 1, I2S_DATA = 2, I2S_BIT_CLOCK = 3, I2S_WORD_CLOCK = 4;

// MIDI out and in, later. A jumper joins them now, which the hardware test plays through: 5 drives, 6 only ever listens.
static constexpr int MIDI_TX = 5, MIDI_RX = 6;

// The other edge, free for touch and voltage: all seven are touch channels; 7 to 10 on ADC1, 11 to 13 on ADC2.
static constexpr uint8_t PADS[] = {7, 8, 9, 10, 11, 12, 13};
static constexpr uint8_t PAD_COUNT = sizeof(PADS);

static constexpr int LED = 21;    // one WS2812, its bytes red, green, blue (arduino-esp32's variant of the board says so)
static constexpr int BUTTON = 0;  // BOOT, to ground

static constexpr uint32_t FLASH_BYTES = 4u << 20, PSRAM_BYTES = 2u << 20;  // ESP32-S3FH4R2

}  // namespace protocell::board
