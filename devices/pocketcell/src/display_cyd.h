#pragma once
// The CYD's panel through LovyanGFX. Which controller a unit carries is a setting ("panel" in prefs),
// chosen in the Display check, because revisions differ and the wrong one shows a scrambled or
// inverted picture rather than failing:
//   0 ILI9341 (the original), 1 ILI9341 inverted, 2 ST7789 inverted (the two-USB revision, as
//   atomic14 and espboards.dev describe it), 3 ST7789.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "board_cyd.h"

namespace cyd {

static constexpr uint8_t PANEL_VARIANTS = 4;
static const char* const PANEL_NAMES[PANEL_VARIANTS] = {"ILI9341", "ILI9341 inv", "ST7789 inv", "ST7789"};

class Display : public lgfx::LGFX_Device {
public:
  explicit Display(uint8_t variant) : variant_(variant % PANEL_VARIANTS) {
    auto b = bus_.config();
    b.spi_host = HSPI_HOST;
    b.spi_mode = 0;
    b.freq_write = 40000000;
    b.freq_read = 16000000;
    b.spi_3wire = false;
    b.use_lock = true;
    b.dma_channel = SPI_DMA_CH_AUTO;
    b.pin_sclk = TFT_SCLK;
    b.pin_mosi = TFT_MOSI;
    b.pin_miso = TFT_MISO;
    b.pin_dc = TFT_DC;
    bus_.config(b);

    lgfx::Panel_Device* p = variant_ >= 2 ? static_cast<lgfx::Panel_Device*>(&st7789_) : &ili9341_;
    p->setBus(&bus_);
    auto c = p->config();
    c.pin_cs = TFT_CS;
    c.pin_rst = -1;
    c.pin_busy = -1;
    c.panel_width = 240;
    c.panel_height = 320;
    c.offset_rotation = 0;
    c.readable = true;
    c.invert = variant_ == 1 || variant_ == 2;
    c.rgb_order = false;
    c.dlen_16bit = false;
    c.bus_shared = false;
    p->config(c);

    auto l = light_.config();
    l.pin_bl = TFT_BL;
    l.invert = false;
    l.freq = 44100;
    l.pwm_channel = 7;
    light_.config(l);
    p->setLight(&light_);
    setPanel(p);
  }

  uint8_t variant() const { return variant_; }

private:
  uint8_t variant_;
  lgfx::Bus_SPI bus_;
  lgfx::Panel_ILI9341 ili9341_;
  lgfx::Panel_ST7789 st7789_;
  lgfx::Light_PWM light_;
};

}  // namespace cyd
