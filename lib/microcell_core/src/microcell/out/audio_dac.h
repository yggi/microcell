#pragma once
// The audio output on the classic ESP32's own 8-bit DAC: the mix streamed by DMA (ESP-IDF's continuous
// DAC driver, which runs the DAC from I2S0 on this chip) to one DAC pin. On the Cheap Yellow Display
// DAC channel 1 is GPIO26, wired to its SC8002B amplifier and speaker plug; channel 0 (GPIO25) is the
// touch controller's clock there, so only one channel is ever taken.
// Read from ESP-IDF 5.3's driver/dac_continuous.h; not yet run on hardware. The ESP32-S2 has the DAC
// too, at other pins; every other chip has none, and this header is empty there.
#ifdef ARDUINO
#include <Arduino.h>
#include <soc/soc_caps.h>
#if SOC_DAC_SUPPORTED
#include <driver/dac_continuous.h>
#include <driver/gpio.h>

namespace mc::out {

class AudioDac {
public:
  static constexpr size_t BLOCK = 64;  // samples a DMA buffer: 2 ms at 32 kHz

  // `channel` 0 or 1 (on the ESP32: GPIO25 or GPIO26).
  bool begin(uint32_t sampleRate, uint8_t channel) {
    dac_continuous_config_t cfg = {};
    cfg.chan_mask = channel ? DAC_CHANNEL_MASK_CH1 : DAC_CHANNEL_MASK_CH0;
    pin = channel ? 26 : 25;  // the ESP32's DAC pins
    cfg.desc_num = 4;
    cfg.buf_size = BLOCK;
    cfg.freq_hz = sampleRate;
    cfg.offset = 0;
    cfg.clk_src = DAC_DIGI_CLK_SRC_DEFAULT;
    cfg.chan_mode = DAC_CHANNEL_MODE_SIMUL;
    if (dac_continuous_new_channels(&cfg, &handle) != ESP_OK) return false;
    if (dac_continuous_enable(handle) != ESP_OK) return false;
    ok = true;
    return true;
  }

  // Signed 16-bit samples as the DAC's unsigned 8 bits (0x80 the middle), `gain` in 64ths first
  // (64 = as they are; the CYD's amplifier is loud enough to want 1/64). Blocks until DMA has room: this is what paces the audio task.
  void write(const int16_t* samples, size_t n, uint8_t gain = 64) {
    if (!ok) { vTaskDelay(1); return; }
    uint8_t buf[BLOCK];
    size_t done = 0;
    while (done < n) {
      const size_t k = n - done < BLOCK ? n - done : BLOCK;
      for (size_t i = 0; i < k; ++i) {
        int32_t v = static_cast<int32_t>(samples[done + i]) * gain / 64;
        v = v > 32767 ? 32767 : (v < -32768 ? -32768 : v);
        buf[i] = static_cast<uint8_t>((v >> 8) + 128);
      }
      size_t loaded = 0;
      dac_continuous_write(handle, buf, k, &loaded, -1);
      done += k;
    }
  }

  // The DAC off (its pin let go, pulled low) and back on: a DAC holding mid-scale still feeds an
  // amplifier its noise, so a device turns it off while it has nothing to play.
  void stop() {
    if (!ok || stopped) return;
    dac_continuous_disable(handle);
    gpio_pulldown_en(static_cast<gpio_num_t>(pin));
    stopped = true;
  }
  void start() {
    if (!ok || !stopped) return;
    gpio_pulldown_dis(static_cast<gpio_num_t>(pin));
    dac_continuous_enable(handle);
    stopped = false;
  }
  bool isStopped() const { return stopped; }

  bool running() const { return ok; }

private:
  dac_continuous_handle_t handle = nullptr;
  int pin = 25;
  bool ok = false, stopped = false;
};

}  // namespace mc::out
#endif  // SOC_DAC_SUPPORTED
#endif  // ARDUINO
