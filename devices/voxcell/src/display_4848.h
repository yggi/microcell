#pragma once
// The 4848S040's panel as a LovyanGFX display: the ST7701S set up over 3-wire SPI, then fed by the
// S3's RGB peripheral (esp_lcd) from one 480 x 480 frame in PSRAM through two bounce buffers in
// internal RAM, the way the 4848S040 lab found the picture stays still while the CPU draws (without
// them the whole screen flickered: docs/04-display-st7701.md @ a5be6af). LovyanGFX draws straight into
// that frame (a Panel_FrameBufferBase over its lines); the RGB bus's data lines are given in byte-
// swapped order, so the frame holds LovyanGFX's own byte-swapped RGB565.
//
// The ST7701S set-up list lifted from LovyanGFX 1.2.7 src/lgfx/v1/platforms/esp32s3/Panel_RGB.cpp
// (Panel_ST7701_guition_esp32_4848S040, FreeBSD licence), which matches the 4848S040 lab's list (itself
// Arduino_GFX's st7701 type 9); the timings and 12 MHz pixel clock from the lab's Board4848S040.cpp.
// Not yet run on hardware here.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lgfx/v1/panel/Panel_FrameBufferBase.hpp>

#include "board_4848.h"

namespace board {

// The ST7701S set-up: command, count, data...; count 0xFE is a delay in ms; 0xFF ends it.
static constexpr uint8_t ST7701_INIT[] = {
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x10,  // command 2, bank 0
    0xC0, 2, 0x3B, 0x00,
    0xC1, 2, 0x0D, 0x02,
    0xC2, 2, 0x31, 0x05,
    0xCD, 1, 0x00,
    0xB0, 16, 0x00, 0x11, 0x18, 0x0E, 0x11, 0x06, 0x07, 0x08, 0x07, 0x22, 0x04, 0x12, 0x0F, 0xAA, 0x31, 0x18,
    0xB1, 16, 0x00, 0x11, 0x19, 0x0E, 0x12, 0x07, 0x08, 0x08, 0x08, 0x22, 0x04, 0x11, 0x11, 0xA9, 0x32, 0x18,
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x11,  // bank 1
    0xB0, 1, 0x60,
    0xB1, 1, 0x32,
    0xB2, 1, 0x07,
    0xB3, 1, 0x80,
    0xB5, 1, 0x49,
    0xB7, 1, 0x85,
    0xB8, 1, 0x21,
    0xC1, 1, 0x78,
    0xC2, 1, 0x78,
    0xE0, 3, 0x00, 0x1B, 0x02,
    0xE1, 11, 0x08, 0xA0, 0x00, 0x00, 0x07, 0xA0, 0x00, 0x00, 0x00, 0x44, 0x44,
    0xE2, 12, 0x11, 0x11, 0x44, 0x44, 0xED, 0xA0, 0x00, 0x00, 0xEC, 0xA0, 0x00, 0x00,
    0xE3, 4, 0x00, 0x00, 0x11, 0x11,
    0xE4, 2, 0x44, 0x44,
    0xE5, 16, 0x0A, 0xE9, 0xD8, 0xA0, 0x0C, 0xEB, 0xD8, 0xA0, 0x0E, 0xED, 0xD8, 0xA0, 0x10, 0xEF, 0xD8, 0xA0,
    0xE6, 4, 0x00, 0x00, 0x11, 0x11,
    0xE7, 2, 0x44, 0x44,
    0xE8, 16, 0x09, 0xE8, 0xD8, 0xA0, 0x0B, 0xEA, 0xD8, 0xA0, 0x0D, 0xEC, 0xD8, 0xA0, 0x0F, 0xEE, 0xD8, 0xA0,
    0xEB, 7, 0x02, 0x00, 0xE4, 0xE4, 0x88, 0x00, 0x40,
    0xEC, 2, 0x3C, 0x00,
    0xED, 16, 0xAB, 0x89, 0x76, 0x54, 0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x20, 0x45, 0x67, 0x98, 0xBA,
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x13,  // bank 3
    0xE5, 1, 0xE4,
    0xFF, 5, 0x77, 0x01, 0x00, 0x00, 0x00,  // back to the user commands
    0x3A, 1, 0x60,                          // 18 bits a pixel on the panel side (RGB666)
    0x00, 0xFE, 10,
    0x11, 0,  // sleep out
    0x00, 0xFE, 120,
    0x29, 0,  // display on
    0x00, 0xFF,
};

// The panel's RGB bus and frame, with LovyanGFX drawing into the frame.
class Panel4848 : public lgfx::Panel_FrameBufferBase {
public:
  Panel4848() {
    _write_depth = lgfx::color_depth_t::rgb565_2Byte;
    _read_depth = lgfx::color_depth_t::rgb565_2Byte;
    auto c = config();
    c.panel_width = c.memory_width = W;
    c.panel_height = c.memory_height = H;
    c.readable = true;
    config(c);
  }

  // pclkHz: 12 MHz by default (about 41 frames a second over the porches); the lab ran 8-16 MHz safely
  bool init(bool) override {
    st7701Setup();
    esp_lcd_rgb_panel_config_t pc;
    std::memset(&pc, 0, sizeof(pc));
    pc.clk_src = LCD_CLK_SRC_DEFAULT;
    pc.timings.pclk_hz = pclkHz;
    pc.timings.h_res = W;
    pc.timings.v_res = H;
    pc.timings.hsync_pulse_width = 8;
    pc.timings.hsync_back_porch = 50;
    pc.timings.hsync_front_porch = 10;
    pc.timings.vsync_pulse_width = 8;
    pc.timings.vsync_back_porch = 20;
    pc.timings.vsync_front_porch = 10;
    pc.timings.flags.pclk_active_neg = 0;
    pc.data_width = 16;
    pc.bits_per_pixel = 16;
    pc.num_fbs = 1;
    pc.bounce_buffer_size_px = bounceLines * W;
    pc.psram_trans_align = 64;
    pc.hsync_gpio_num = LCD_HSYNC;
    pc.vsync_gpio_num = LCD_VSYNC;
    pc.de_gpio_num = LCD_DE;
    pc.pclk_gpio_num = LCD_PCLK;
    pc.disp_gpio_num = -1;
    // LovyanGFX keeps RGB565 byte-swapped (GGGBBBBB RRRRRGGG in memory): the bus's 16 lines take it
    // in that order, so data bit 0 is G3 and bit 15 is G2
    const int order[16] = {LCD_G[3], LCD_G[4], LCD_G[5], LCD_R[0], LCD_R[1], LCD_R[2], LCD_R[3], LCD_R[4],
                           LCD_B[0], LCD_B[1], LCD_B[2], LCD_B[3], LCD_B[4], LCD_G[0], LCD_G[1], LCD_G[2]};
    for (int i = 0; i < 16; ++i) pc.data_gpio_nums[i] = order[i];
    pc.flags.fb_in_psram = 1;
    if (esp_lcd_new_rgb_panel(&pc, &handle) != ESP_OK) return false;
    if (esp_lcd_panel_reset(handle) != ESP_OK || esp_lcd_panel_init(handle) != ESP_OK) return false;
    void* fb = nullptr;
    if (esp_lcd_rgb_panel_get_frame_buffer(handle, 1, &fb) != ESP_OK || !fb) return false;
    frame = static_cast<uint8_t*>(fb);
    lines = static_cast<uint8_t**>(heap_caps_malloc(H * sizeof(uint8_t*), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!lines) return false;
    for (int y = 0; y < H; ++y) lines[y] = frame + y * W * 2;
    _lines_buffer = lines;
    setRotation(_rotation);
    return true;
  }

  // The pixel clock changed while it runs (from the next frame): a slower scan reads the frame from PSRAM less often
  bool setPclk(uint32_t hz) {
    if (!handle || esp_lcd_rgb_panel_set_pclk(handle, hz) != ESP_OK) return false;
    pclkHz = hz;
    return true;
  }

  void writeCommand(uint32_t, uint_fast8_t) override {}
  void writeData(uint32_t, uint_fast8_t) override {}

  uint32_t pclkHz = 12000000;
  uint8_t bounceLines = 10;
  esp_lcd_panel_handle_t handle = nullptr;
  uint8_t* frame = nullptr;

private:
  // 9 bits a word, MSB first: D/C (0 command, 1 data) then the byte; CS low for the whole list
  static void spi9(bool data, uint8_t v) {
    const uint16_t w = (data ? 0x100 : 0) | v;
    for (int b = 8; b >= 0; --b) {
      digitalWrite(LCD_SCK, LOW);
      digitalWrite(LCD_SDA, (w >> b) & 1);
      delayMicroseconds(1);
      digitalWrite(LCD_SCK, HIGH);
      delayMicroseconds(1);
    }
  }
  static void st7701Setup() {
    pinMode(LCD_CS, OUTPUT);
    pinMode(LCD_SCK, OUTPUT);
    pinMode(LCD_SDA, OUTPUT);
    digitalWrite(LCD_CS, HIGH);
    digitalWrite(LCD_SCK, HIGH);
    delay(5);
    digitalWrite(LCD_CS, LOW);
    const uint8_t* p = ST7701_INIT;
    for (;;) {
      const uint8_t cmd = *p++, n = *p++;
      if (n == 0xFF) break;
      if (n == 0xFE) {
        delay(*p++);
        continue;
      }
      spi9(false, cmd);
      for (uint8_t i = 0; i < n; ++i) spi9(true, *p++);
    }
    digitalWrite(LCD_CS, HIGH);
    // SCK and SDA go on to the SD card; let them go
    pinMode(LCD_SCK, INPUT);
    pinMode(LCD_SDA, INPUT);
  }

  uint8_t** lines = nullptr;
};

class Display : public lgfx::LGFX_Device {
public:
  Display() { setPanel(&panel); }
  Panel4848 panel;
};

// The backlight's LED driver (U5) dimmed through its EN pin, 10 bits. Its boost needs time to start
// on each EN pulse, so a fast PWM leaves only the top of the duty range lit: on Sebastian's unit
// (2026-12-18/19, run on hardware) 20 kHz cut out below 838 of 1023; 1 kHz, 500 and 250 Hz dim
// evenly, 1 kHz going dark at about 160-166. 1 kHz is the default; the Backlight check can choose
// another (prefs "blhz"). Dimming never goes below BL_FLOOR at the default frequency.
static constexpr uint32_t BL_HZ = 1000;
static constexpr uint16_t BL_FLOOR = 200;  // of 1023: 166 measured as the last lit, plus a margin
inline void backlightBegin(uint32_t hz) { ledcAttach(LCD_BACKLIGHT, hz, 10); }
inline void backlightFrequency(uint32_t hz) { ledcChangeFrequency(LCD_BACKLIGHT, hz, 10); }
inline void backlight(uint16_t level1023) { ledcWrite(LCD_BACKLIGHT, level1023); }

}  // namespace board
