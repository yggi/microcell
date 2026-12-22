#pragma once
// Several pins read all three of sig/sense.h's ways, round after round: the chip's touch scan of every pin, a pin at a
// time, and in the pause after it each pin's fill timed and its resistance read. SensePin (in/sense_pin.h) reads one way
// a pin, and a way changed there takes the touch scan down for all of them.
//
// Over ESP-IDF's touch driver, which Arduino's touchRead uses too and of which there is one a chip: begin() takes the
// pins from Arduino, end() leaves them for it. The scan is started by software, a trigger a pin. IDF's own one-shot scan
// does the same, but looks for its end once a tick, a millisecond a pin at least; here its interrupt wakes the task.
//
// ESP32-S3 alone, GPIO 1 to 14 (11 to 14 on ADC2, which Wi-Fi takes). One task only may use it, and it sleeps while the
// chip scans. Run on protocell's board on 2026-12-22 (devices/protocell/runs): a pin let go by the touch hardware in the
// pause reads true all three ways, seven pins in 3.8 ms at 100 charges.
#ifdef ARDUINO
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/touch_sens.h>
#include <esp_cpu.h>
#include <esp_rom_gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <hal/touch_sensor_ll.h>
#include <soc/gpio_periph.h>
#include <soc/gpio_sig_map.h>
#include <soc/gpio_struct.h>
#include <soc/io_mux_reg.h>
#include <soc/rtc_io_struct.h>

#include "../sig/sense.h"

#if CONFIG_IDF_TARGET_ESP32S3
namespace mc::in {

class SenseRound {
public:
  static constexpr int MOST = 14;
  static constexpr int FILLS = 4;                                  // a pin's fills timed in a round
  static constexpr uint32_t EMPTY_US = 5, LONGEST_FILL_US = 300;   // a fill cut off there: about 6 nF
  static constexpr uint32_t POWER_ON_US = 10, LONGEST_CHARGE_US = 60;  // one charge of a touch reading: a pin slower than that reads as END
  static constexpr float END = TOUCH_LL_TIMEOUT_MAX;

  struct Cost {
    uint32_t touch = 0, charge = 0, resistance = 0;  // microseconds of the last round
    uint32_t all() const { return touch + charge + resistance; }
  };

  // The pins taken, each touch reading `charges` charges long (Arduino's: 500); false when the chip refuses
  bool begin(const uint8_t* gpios, int n, uint32_t charges) {
    end();
    if (n < 1 || n > MOST) return false;
    count = n;
    for (int i = 0; i < n; ++i) {
      pins[i] = gpios[i];
      analogReadMilliVolts(gpios[i]);  // (takes the pin from Arduino's touch driver, which goes with its last pin, and gives it to its ADC)
    }
    touch_sensor_sample_config_t sample = TOUCH_SENSOR_V2_DEFAULT_SAMPLE_CONFIG(charges, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_2V2);
    touch_sensor_config_t c = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(1, &sample);
    c.power_on_wait_us = POWER_ON_US;
    c.max_meas_time_us = longestUs = charges * LONGEST_CHARGE_US;
    if (touch_sensor_new_controller(&c, &sensor) != ESP_OK) return sensor = nullptr, false;
    touch_sensor_filter_config_t filter = TOUCH_SENSOR_DEFAULT_FILTER_CONFIG();  // (touchRead's own)
    touch_event_callbacks_t calls = {};
    calls.on_measure_done = measured;
    calls.on_timeout = tooLong;
    bool ok = touch_sensor_config_filter(sensor, &filter) == ESP_OK && touch_sensor_register_callbacks(sensor, &calls, this) == ESP_OK;
    for (int i = 0; i < n && ok; ++i) {
      touch_channel_config_t channel = {};
      channel.active_thresh[0] = TOUCH_LL_ACTIVE_THRESH_MAX;  // (its own touches aren't asked for)
      channel.charge_speed = TOUCH_CHARGE_SPEED_7;
      channel.init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT;
      ok = touch_sensor_new_channel(sensor, pins[i], &channel, &channels[i]) == ESP_OK;  // (GPIO n is channel n)
    }
    if (!ok || touch_sensor_enable(sensor) != ESP_OK) return end(), false;
    enabled = true;
    touch_ll_enable_fsm_timer(false);  // from here a trigger starts it
    for (int i = 0; i < n; ++i) {
      esp_rom_gpio_connect_out_signal(pins[i], SIG_GPIO_OUT_IDX, false, false);
      GPIO.out_w1tc = 1u << pins[i];
    }
    return true;
  }

  void end() {
    if (!sensor) return;
    pause(false);
    if (enabled) touch_sensor_disable(sensor), enabled = false;
    for (auto& ch : channels)
      if (ch) touch_sensor_del_channel(ch), ch = nullptr;
    touch_sensor_del_controller(sensor);
    sensor = nullptr;
  }

  // Every pin every way; false when a touch reading never ended
  bool round() {
    if (!enabled) return false;
    const uint32_t t0 = micros();
    const bool ok = scan();
    const uint32_t t1 = micros();
    pause(true);
    for (int i = 0; i < count; ++i) fills[i] = fill(pins[i]);
    for (int i = 0; i < count; ++i) PIN_INPUT_DISABLE(GPIO_PIN_MUX_REG[pins[i]]);
    const uint32_t t2 = micros();
    for (int i = 0; i < count; ++i) resistances[i] = sig::ohms(static_cast<float>(analogReadMilliVolts(pins[i])));
    const uint32_t t3 = micros();
    pause(false);
    took = {t1 - t0, t2 - t1, t3 - t2};
    return ok;
  }

  // Counts, microseconds or ohms, as SensePin's
  float read(int i, sig::Way w) const { return w == sig::Way::Touch ? counts[i] : w == sig::Way::Charge ? fills[i] : resistances[i]; }
  const Cost& cost() const { return took; }

private:
  touch_sensor_handle_t sensor = nullptr;
  touch_channel_handle_t channels[MOST] = {};
  uint8_t pins[MOST] = {};
  int count = 0;
  uint32_t longestUs = 0;
  bool enabled = false;
  float counts[MOST] = {}, fills[MOST] = {}, resistances[MOST] = {};
  Cost took;
  TaskHandle_t volatile waiting = nullptr;
  volatile uint32_t late = 0;  // the channels that ran out of time in this round, by their bit

  static bool wake(SenseRound* me) {
    BaseType_t higher = pdFALSE;
    if (me->waiting) vTaskNotifyGiveFromISR(me->waiting, &higher);
    return higher == pdTRUE;
  }
  static bool measured(touch_sensor_handle_t, const touch_meas_done_event_data_t*, void* me) { return wake(static_cast<SenseRound*>(me)); }
  // (the driver ends the measurement itself; its end wakes the task)
  static bool tooLong(touch_sensor_handle_t, const touch_timeout_event_data_t* e, void* me) {
    static_cast<SenseRound*>(me)->late |= 1u << (e->chan_id & 31);
    return wake(static_cast<SenseRound*>(me));
  }

  bool scan() {
    bool ok = true;
    late = 0;
    waiting = xTaskGetCurrentTaskHandle();
    for (int i = 0; i < count && ok; ++i) {
      ulTaskNotifyTake(pdTRUE, 0);
      touch_ll_trigger_oneshot_measurement();
      ok = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(longestUs / 1000 + 5)) != 0;
    }
    waiting = nullptr;
    for (int i = 0; i < count; ++i) {
      uint32_t v = 0;
      touch_channel_read_data(channels[i], TOUCH_CHAN_DATA_TYPE_SMOOTH, &v);
      counts[i] = late & (1u << pins[i]) ? END : static_cast<float>(v);
    }
    return ok;
  }

  // Into the pause: the touch hardware lets go of every pin, their pull-ups on and their inputs awake. Out of it: undone.
  void pause(bool on) {
    for (int i = 0; i < count; ++i) {
      const uint8_t p = pins[i];
      const uint32_t mux = GPIO_PIN_MUX_REG[p];
      if (on) {
        RTCIO.touch_pad[p].xpd = 0;
        PIN_PULLUP_EN(mux);
        PIN_INPUT_ENABLE(mux);
      } else {
        PIN_INPUT_DISABLE(mux);
        PIN_PULLUP_DIS(mux);
        RTCIO.touch_pad[p].xpd = 1;
      }
    }
  }

  // Emptied, let go, and timed until it reads high, as SensePin does; left to fill on for the ADC
  static float fill(uint8_t pin) {
    const uint32_t bit = 1u << pin, perUs = getCpuFrequencyMhz(), longest = LONGEST_FILL_US * perUs;
    uint32_t times[FILLS];
    for (int k = 0; k < FILLS; ++k) {
      GPIO.enable_w1ts = bit;
      delayMicroseconds(EMPTY_US);
      const uint32_t t0 = esp_cpu_get_cycle_count();
      GPIO.enable_w1tc = bit;
      while (!(GPIO.in & bit) && esp_cpu_get_cycle_count() - t0 < longest) {}
      times[k] = esp_cpu_get_cycle_count() - t0;
      if (times[k] >= longest) return LONGEST_FILL_US;
    }
    return sig::fillTime(times, FILLS) / static_cast<float>(perUs);
  }
};

}  // namespace mc::in
#endif
#endif  // ARDUINO
