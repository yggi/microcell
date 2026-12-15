#pragma once
// The CYD's panel through LovyanGFX. Which controller a unit carries is a setting ("panel" in prefs),
// chosen in the Display check, with BOOT on the calibration screen, or by "panel N" on the serial
// port, because revisions differ and the wrong one shows a scrambled, mirrored or inverted picture
// rather than failing:
//   0 ILI9341 (the original), 1 ILI9341 inverted, 2 ST7789 inverted, 3 ST7789,
//   4 ILI9342 (a 320 x 240 panel natively: the USB-C revision, as openHASP issue 544 and ESPHome
//   users found it; a unit run as ILI9341 shows a mirrored portrait picture with noise along its
//   bottom, Sebastian's first run 2026-12-15), 5 ILI9342 inverted.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "board_cyd.h"

namespace cyd {

static constexpr uint8_t PANEL_VARIANTS = 6;
static const char* const PANEL_NAMES[PANEL_VARIANTS] = {"ILI9341", "ILI9341 inv", "ST7789 inv", "ST7789", "ILI9342", "ILI9342 inv"};

class Display : public lgfx::LGFX_Device {
public:
  // `spiMHz`: the write clock; 40 is safe, 55 and 80 faster where the wiring allows (prefs "spi").
  Display(uint8_t variant, uint32_t spiMHz) : variant_(variant % PANEL_VARIANTS) {
    auto b = bus_.config();
    b.spi_host = HSPI_HOST;
    b.spi_mode = 0;
    b.freq_write = spiMHz * 1000000;
    b.freq_read = 16000000;
    b.spi_3wire = false;
    b.use_lock = true;
    b.dma_channel = SPI_DMA_CH_AUTO;
    b.pin_sclk = TFT_SCLK;
    b.pin_mosi = TFT_MOSI;
    b.pin_miso = TFT_MISO;
    b.pin_dc = TFT_DC;
    bus_.config(b);

    const bool landscape = variant_ >= 4;  // the ILI9342 is 320 x 240 to begin with
    lgfx::Panel_Device* p = landscape      ? static_cast<lgfx::Panel_Device*>(&ili9342_)
                            : variant_ >= 2 ? static_cast<lgfx::Panel_Device*>(&st7789_)
                                            : &ili9341_;
    p->setBus(&bus_);
    auto c = p->config();
    c.pin_cs = TFT_CS;
    c.pin_rst = -1;
    c.pin_busy = -1;
    c.memory_width = c.panel_width = landscape ? 320 : 240;
    c.memory_height = c.panel_height = landscape ? 240 : 320;
    // every variant landscape at setRotation(1): a native landscape panel turned back by three
    c.offset_rotation = landscape ? 3 : 0;
    c.readable = true;
    c.invert = variant_ == 1 || variant_ == 2 || variant_ == 5;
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
  lgfx::Panel_ILI9342 ili9342_;
  lgfx::Light_PWM light_;
};

}  // namespace cyd
