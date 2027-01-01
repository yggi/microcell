#pragma once
#include <cstdint>

// The M5Stack Tab5 as fifth uses it. Every pin and address here is from M5Stack's Tab5 page
// (docs.m5stack.com/en/core/Tab5, read 2026-12-14) or M5Unified 0.3.1's Tab5 tables, read, not yet
// run on hardware; the hardware test (this device's first firmware) is what confirms them.
namespace fifth::board {

// Internal I2C (G31 SDA, G32 SCL): what should answer there.
struct I2cPart {
  uint8_t addr;
  const char* name;
};
static constexpr I2cPart I2C_PARTS[] = {
    {0x10, "ES8388 codec"},   {0x40, "ES7210 mic ADC"}, {0x32, "RX8130 RTC"},
    {0x41, "INA226 power"},   {0x43, "PI4IO-1"},        {0x44, "PI4IO-2"},
    {0x68, "BMI270 IMU"},
};
// The touch controller answers at one of these, by panel revision (GT911, or the ST7123/ST7121's own).
static constexpr uint8_t ADDR_ES8388 = 0x10;
static constexpr uint8_t ADDR_PI4IO_1 = 0x43;
static constexpr uint8_t ADDR_RX8130 = 0x32;
static constexpr uint8_t TOUCH_ADDR_GT911 = 0x14;
static constexpr uint8_t TOUCH_ADDR_ST712X = 0x55;

// IO expander 1 (0x43) pins fifth uses itself.
static constexpr uint8_t IOE1_SPK_EN = 1;     // the speaker's amplifier (M5Unified switches it on as the speaker begins)
static constexpr uint8_t IOE1_HP_DETECT = 7;  // high with a plug in the headphone jack (M5Tab5-UserDemo's bsp_headphone_detect @ 4b9964a, read)

// MIDI on the Tab5's ports, as companion's buses map onto them:
//   Bus A: Port A (Grove), M5Stack's Unit MIDI as on companion. M5Unified calls G54 the port's SCL
//          and G53 its SDA; companion's Atom reads RX on SCL's pin and sends on SDA's, so the same
//          cable lands RX on G54 and TX on G53. The check can swap them.
//   Bus B: M5-Bus Port C TX (G6), a TRS out (L6max on companion).
//   Bus C: M5-Bus Port B out (G52), a TRS out (external gear).
//   Bus D: M5-Bus Port B in (G17, free here), a TRS out (more external gear).
//   In:    M5-Bus Port C RX (G7), a DIN or TRS MIDI in through an opto.
static constexpr int BUS_A_RX = 54;
static constexpr int BUS_A_TX = 53;
static constexpr int BUS_B_TX = 6;
static constexpr int BUS_C_TX = 52;
static constexpr int BUS_D_TX = 17;
static constexpr int MIDI_IN_RX = 7;

// A clock pulse out for a scope or analogue gear: M5-Bus pin 2.
static constexpr int SYNC_OUT = 16;

// The radio's link (SDIO to the ESP32-C6), set by M5Unified before Wi-Fi starts.
static constexpr int C6_SDIO_CLK = 12;

}  // namespace fifth::board
