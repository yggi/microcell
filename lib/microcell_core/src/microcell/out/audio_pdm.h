#pragma once
// The audio output's driver: one GPIO carrying the mix as a 1-bit PDM stream (I2S PDM TX in DAC line mode,
// fed by DMA), for an RC low-pass to line level or a piezo through a resistor. A second GPIO can
// carry the same stream inverted (routed in the GPIO matrix, no extra peripheral) to drive a piezo
// bridged across the two pins, twice the swing.
// Read from ESP-IDF 5.3's driver/i2s_pdm.h (PDM TX and its DAC line mode on the S3 and C3), not
// yet run on hardware. Moved from devices/chipcell/src/audio_out.h; wiring in that device's README.
#ifdef ARDUINO
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/i2s_pdm.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>

namespace mc::out {

#if defined(CONFIG_IDF_TARGET_ESP32S3)
static constexpr uint32_t PDM_OUT_SIGNAL = I2S0O_SD_OUT_IDX;
#else
static constexpr uint32_t PDM_OUT_SIGNAL = I2SO_SD_OUT_IDX;
#endif

class AudioPdm {
public:
  static constexpr size_t BLOCK = 64; // samples a DMA buffer: 2 ms at 32 kHz

  bool begin(uint32_t sampleRate, int pinA, int pinB) {
    this->pinA = pinA;
    this->pinB = pinB;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = 4;
    cc.dma_frame_num = BLOCK;
    cc.auto_clear = true; // silence, not a stuck buffer, if the renderer ever falls behind
    if (i2s_new_channel(&cc, &tx, nullptr) != ESP_OK) return false;

    i2s_pdm_tx_config_t pc = {
      .clk_cfg = I2S_PDM_TX_CLK_DAC_DEFAULT_CONFIG(sampleRate),
      .slot_cfg = I2S_PDM_TX_SLOT_DAC_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
      .gpio_cfg = {
        .clk = I2S_GPIO_UNUSED,
        .dout = static_cast<gpio_num_t>(pinA),
#if SOC_I2S_PDM_MAX_TX_LINES > 1
        .dout2 = I2S_GPIO_UNUSED,
#endif
        .invert_flags = {.clk_inv = false},
      },
    };
    if (i2s_channel_init_pdm_tx_mode(tx, &pc) != ESP_OK) return false;
    if (i2s_channel_enable(tx) != ESP_OK) return false;
    ok = true;
    return true;
  }

  // Pin B as the inverse of pin A (bridged piezo), or released.
  void setBridged(bool on) {
    if (pinB < 0 || on == bridged) return;
    bridged = on;
    if (on) {
      gpio_set_direction(static_cast<gpio_num_t>(pinB), GPIO_MODE_OUTPUT);
      esp_rom_gpio_connect_out_signal(pinB, PDM_OUT_SIGNAL, true, false);
    } else {
      gpio_reset_pin(static_cast<gpio_num_t>(pinB));
    }
  }

  // Blocks until DMA has room: this is what paces the audio task.
  void write(const int16_t* samples, size_t n) {
    if (!ok) { vTaskDelay(1); return; }
    size_t written = 0;
    i2s_channel_write(tx, samples, n * sizeof(int16_t), &written, portMAX_DELAY);
  }

  bool running() const { return ok; }

private:
  i2s_chan_handle_t tx = nullptr;
  int pinA = -1, pinB = -1;
  bool bridged = false;
  bool ok = false;
};

}  // namespace mc::out
#endif  // ARDUINO
