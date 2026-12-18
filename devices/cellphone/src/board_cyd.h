#pragma once
// The classic Cheap Yellow Display, ESP32-2432S028R: an ESP32-WROOM-32 (4 MB flash, no PSRAM), a
// 2.8" 320 x 240 SPI panel (ILI9341, ST7789 on some revisions), an XPT2046 resistive touch panel, a
// CH340 USB serial bridge, a speaker plug behind an SC8002B amplifier, a microSD slot, an RGB LED and
// a light sensor. Pins from cheapyellowdisplay.co.uk and espboards.dev's CYD page (read 2026-12-14,
// not yet confirmed on a unit here); they "can vary slightly by manufacturer and revision".
#include <cstdint>

namespace cyd {

// The panel, on HSPI
static constexpr int TFT_SCLK = 14, TFT_MOSI = 13, TFT_MISO = 12, TFT_CS = 15, TFT_DC = 2, TFT_BL = 21;
// The touch controller, on pins of its own (bit-banged: both SPI hosts are taken)
static constexpr int TOUCH_CLK = 25, TOUCH_MOSI = 32, TOUCH_MISO = 39, TOUCH_CS = 33, TOUCH_IRQ = 36;
// The microSD slot, on VSPI
static constexpr int SD_SCLK = 18, SD_MISO = 19, SD_MOSI = 23, SD_CS = 5;
// The speaker plug: the DAC's channel 1 into the amplifier
static constexpr int AUDIO_DAC_PIN = 26;
static constexpr uint8_t AUDIO_DAC_CHANNEL = 1;
// The RGB LED, each colour lit low
static constexpr int LED_R = 4, LED_G = 16, LED_B = 17;
// The light sensor (an LDR divider on ADC1)
static constexpr int LDR = 34;
// The BOOT button, free once running
static constexpr int BOOT_BUTTON = 0;
// CN1 (GND, 22, 27, 3V3): free pins, for a jumper between 22 and 27 in the test
static constexpr int CN1_A = 22, CN1_B = 27;
// The antenna: a wire (or foil, a metal part) on CN1's GPIO 27, the board's one free touch pin (T7)
static constexpr int ANTENNA = CN1_B;

static constexpr int W = 320, H = 240;  // landscape

}  // namespace cyd
