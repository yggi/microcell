#pragma once
// A rotary encoder (EC11 and the like, A and B to ground, pull-ups on). On chips with a pulse
// counter (the S3) the PCNT peripheral decodes quadrature in hardware, with a glitch filter, so
// no step is lost however busy the CPU; elsewhere (the C3) a pin-change interrupt decodes it.
// Counts become detent steps with acceleration (sig/encoder.h); the push is an in::Button.
#ifdef ARDUINO
#include <Arduino.h>
#include <soc/soc_caps.h>

#include "../sig/encoder.h"

#if SOC_PCNT_SUPPORTED
#include <driver/pulse_cnt.h>
#endif

namespace mc::in {

class Encoder {
public:
  sig::Detents detents;
  sig::Acceleration accel;

  bool begin(uint8_t pinA, uint8_t pinB) {
#if SOC_PCNT_SUPPORTED
    pcnt_unit_config_t ucfg = {};
    ucfg.low_limit = -LIMIT;
    ucfg.high_limit = LIMIT;
    ucfg.flags.accum_count = 1;  // the count carries on past the limits
    if (pcnt_new_unit(&ucfg, &unit) != ESP_OK) return false;
    pcnt_glitch_filter_config_t filter = {};
    filter.max_glitch_ns = 1000;
    pcnt_unit_set_glitch_filter(unit, &filter);
    pcnt_chan_config_t a = {};
    a.edge_gpio_num = pinA;
    a.level_gpio_num = pinB;
    pcnt_chan_config_t b = {};
    b.edge_gpio_num = pinB;
    b.level_gpio_num = pinA;
    pcnt_channel_handle_t chA = nullptr, chB = nullptr;
    if (pcnt_new_channel(unit, &a, &chA) != ESP_OK || pcnt_new_channel(unit, &b, &chB) != ESP_OK) return false;
    // Full quadrature: four counts a cycle, the sign the direction.
    pcnt_channel_set_edge_action(chA, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    pcnt_channel_set_level_action(chA, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    pcnt_channel_set_edge_action(chB, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(chB, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    pcnt_unit_add_watch_point(unit, LIMIT);
    pcnt_unit_add_watch_point(unit, -LIMIT);
    pcnt_unit_enable(unit);
    pcnt_unit_clear_count(unit);
    pcnt_unit_start(unit);
#else
    a = pinA;
    b = pinB;
    pinMode(a, INPUT_PULLUP);
    pinMode(b, INPUT_PULLUP);
    attachInterruptArg(digitalPinToInterrupt(a), isr, this, CHANGE);
    attachInterruptArg(digitalPinToInterrupt(b), isr, this, CHANGE);
#endif
    last = counts();
    return true;
  }

  // Raw quadrature counts since begin().
  int32_t counts() const {
#if SOC_PCNT_SUPPORTED
    int c = 0;
    if (unit) pcnt_unit_get_count(unit, &c);
    return c;
#else
    return count;
#endif
  }

  // Detent steps since the last call, accelerated: + clockwise (swap A and B, or set
  // detents.reverse, if yours turns the other way).
  int update(uint32_t nowMs) {
    int32_t c = counts();
    int32_t d = c - last;
    last = c;
    return accel.apply(detents.step(d), nowMs);
  }

private:
  int32_t last = 0;
#if SOC_PCNT_SUPPORTED
  static constexpr int LIMIT = 10000;
  pcnt_unit_handle_t unit = nullptr;
#else
  static void ARDUINO_ISR_ATTR isr(void* arg) {
    auto* e = static_cast<Encoder*>(arg);
    e->count += e->quad.update(digitalRead(e->a) == HIGH, digitalRead(e->b) == HIGH);
  }
  sig::Quadrature quad;
  volatile int32_t count = 0;
  uint8_t a = 0, b = 0;
#endif
};

}  // namespace mc::in
#endif  // ARDUINO
