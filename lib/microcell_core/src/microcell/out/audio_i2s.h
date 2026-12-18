#pragma once
// The audio output's driver for an I2S DAC or amplifier: stereo, 16 bits, Philips format, the chip as
// master (bit clock, word select, data; no master clock, which a PCM5102A makes for itself and an
// NS4168 doesn't take). DMA paces the audio task; an underrun (the task late, DMA sending silence)
// is counted, so a device's test can say whether its sound stayed whole.
// Read from ESP-IDF 5.3's driver/i2s_std.h (standard mode, the TX event callbacks). A failed begin
// says which call failed and its error (`error()`), frees what it made, and may be called again.
#ifdef ARDUINO
#include <Arduino.h>
#include <driver/i2s_std.h>

#include <cstdio>
#include <cstring>

namespace mc::out {

class AudioI2s {
public:
  // frames a DMA buffer: 64 at 48 kHz is 1.3 ms; `buffers` of them queued is the latency
  bool begin(uint32_t sampleRate, int bck, int ws, int dout, size_t frames = 64, uint8_t buffers = 8) {
    rate = sampleRate;
    block = frames;
    if (ok) return true;
    // (any free I2S port: one taken by something else is not ours to fail on)
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    cc.dma_desc_num = buffers;
    cc.dma_frame_num = frames;
    cc.auto_clear = true;  // silence, not a stuck buffer, if the renderer ever falls behind
    if (!step("new channel", i2s_new_channel(&cc, &tx, nullptr))) return false;
    // field by field: the IDF's helper macros skip fields C++ wants in order
    i2s_std_config_t sc;
    std::memset(&sc, 0, sizeof(sc));
    sc.clk_cfg.sample_rate_hz = sampleRate;
    sc.clk_cfg.clk_src = I2S_CLK_SRC_DEFAULT;
    sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    sc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    sc.gpio_cfg.bclk = static_cast<gpio_num_t>(bck);
    sc.gpio_cfg.ws = static_cast<gpio_num_t>(ws);
    sc.gpio_cfg.dout = static_cast<gpio_num_t>(dout);
    sc.gpio_cfg.din = I2S_GPIO_UNUSED;
    if (!step("std mode", i2s_channel_init_std_mode(tx, &sc))) return false;
    i2s_event_callbacks_t cbs = {};
    cbs.on_send_q_ovf = onUnderrun;
    if (!step("callbacks", i2s_channel_register_event_callback(tx, &cbs, this))) return false;
    if (!step("enable", i2s_channel_enable(tx))) return false;
    ok = true;
    return true;
  }

  // Why the last begin() failed: the call and its error, "" after a good one.
  const char* error() const { return why; }

  // Interleaved left/right frames; blocks until DMA has room, which paces the audio task.
  void write(const int16_t* frames, size_t n) {
    if (!ok) {
      vTaskDelay(1);
      return;
    }
    size_t written = 0;
    i2s_channel_write(tx, frames, n * 2 * sizeof(int16_t), &written, portMAX_DELAY);
  }

  bool running() const { return ok; }
  uint32_t sampleRate() const { return rate; }
  size_t frames() const { return block; }
  // DMA buffers sent as silence because nothing new was queued in time, since begin()
  uint32_t underruns() const { return late; }

private:
  bool step(const char* what, esp_err_t e) {
    if (e == ESP_OK) return true;
    std::snprintf(why, sizeof(why), "%s: %s", what, esp_err_to_name(e));
    if (tx) i2s_del_channel(tx), tx = nullptr;
    return false;
  }

  static bool IRAM_ATTR onUnderrun(i2s_chan_handle_t, i2s_event_data_t*, void* self) {
    ++static_cast<AudioI2s*>(self)->late;
    return false;
  }

  i2s_chan_handle_t tx = nullptr;
  uint32_t rate = 48000;
  size_t block = 64;
  volatile uint32_t late = 0;
  bool ok = false;
  char why[48] = "";
};

}  // namespace mc::out
#endif  // ARDUINO
