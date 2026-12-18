#pragma once
#include <cstdint>

// The Guition ESP32-4848S040C_I: ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB octal PSRAM), a 4-inch
// 480 x 480 IPS panel (ST7701S, 16-bit RGB bus, set up over 3-wire SPI), a GT911 touch controller,
// microSD over SPI, an NS4168 I2S amplifier, an IP5306 battery charger, and a CH340C serial bridge on
// its USB-C (no native USB: GPIO 19 and 20 are touch SDA and a colour line).
// Pins from the vendor's schematic as the 4848S040 lab reads it
// (github.com/Figment-Sieve-Industries/esp32-4848s040-lab docs/02-pinout.md @ a5be6af) and ESPHome's
// device page; not yet run on hardware here.
namespace board {

static constexpr int W = 480, H = 480;

// panel: RGB bus
static constexpr int LCD_DE = 18, LCD_VSYNC = 17, LCD_HSYNC = 16, LCD_PCLK = 21;
static constexpr int LCD_R[5] = {11, 12, 13, 14, 0};
static constexpr int LCD_G[6] = {8, 20, 3, 46, 9, 10};
static constexpr int LCD_B[5] = {4, 5, 6, 7, 15};
// panel: 3-wire SPI for its set-up (SCK and SDA shared with the SD card)
static constexpr int LCD_CS = 39, LCD_SCK = 48, LCD_SDA = 47;
static constexpr int LCD_BACKLIGHT = 38;  // the LED driver's EN, active high

// touch: GT911 (INT and RST not wired to the S3: polled); GPIO45 is a strapping pin
static constexpr int TOUCH_SDA = 19, TOUCH_SCL = 45;

// I2S: to the NS4168 through R21-R23, or to header H1 through R25-R27 (the default fitting)
static constexpr int I2S_BCK = 1, I2S_WS = 2, I2S_DOUT = 40;

// microSD (SPI mode only)
static constexpr int SD_CS = 42, SD_SCK = 48, SD_MOSI = 47, SD_MISO = 41;

// UART0: the CH340C, header P1 and header H1 (pins 4 RXD, 6 TXD)
static constexpr int UART_TX = 43, UART_RX = 44;

static constexpr int BOOT_BUTTON = 0;  // also the panel's R4 line once the panel runs

}  // namespace board
