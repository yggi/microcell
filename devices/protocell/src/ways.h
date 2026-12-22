#pragma once
// The console's `ways`: whether every pin can be read all three ways in turn (lib microcell/in/sense_round.h) within the
// 4 ms the pins have, no noisier than touch is read today (lib microcell/in/sense_pin.h). A reading for step 1 of the
// touch driver; nothing plays by it yet. It holds the pins' task off and blocks the loop for some 10 s.
#include <microcell/in/sense_pin.h>
#include <microcell/in/sense_round.h>
#include <microcell/rt/console.h>

#include "board.h"
#include "checks.h"
#include "sensing.h"

namespace protocell::ways {

static constexpr int READINGS = 250, WARM_UP = 30;                 // a second at 4 ms; the scan's own filter settles in the second
static constexpr uint32_t CHARGES[] = {500, 200, 100, 50};         // a touch reading's length; 500 is Arduino's, today's
static constexpr int LENGTHS = 4;

inline void measure(mc::rt::Console& console) {
  using mc::sig::Way;
  constexpr int N = board::PAD_COUNT;
  static mc::in::SensePin pin[N];
  static mc::in::SenseRound round;
  static checks::Wander today[N], own[LENGTHS][N];
  float before[2][N] = {}, after[LENGTHS][2][N] = {};  // charge and resistance, today's and in the rounds
  for (auto& w : today) w = {};
  for (auto& l : own)
    for (auto& w : l) w = {};

  console.printf("ways: hands off every pin and what is wired to it, for 10 s");
  delay(1000);
  const Way others[] = {Way::Charge, Way::Resistance};
  for (int k = 0; k < 2; ++k) {
    for (int i = 0; i < N; ++i) pin[i].begin(board::PADS[i], others[k]);
    delay(mc::in::SensePin::SETTLE_MS);
    for (int r = 0; r < 10; ++r)
      for (int i = 0; i < N; ++i) before[k][i] += pin[i].read() / 10;
  }
  for (int i = 0; i < N; ++i) pin[i].begin(board::PADS[i], Way::Touch);
  delay(500);
  TickType_t at = xTaskGetTickCount();
  for (int r = 0; r < READINGS; ++r, xTaskDelayUntil(&at, pdMS_TO_TICKS(sensing::PERIOD_MS)))
    for (int i = 0; i < N; ++i) today[i].add(pin[i].read());
  console.printf("today: touch alone, a new count every %.1f ms on pin %u", static_cast<double>(READINGS * sensing::PERIOD_MS) / today[0].fresh(), board::PADS[0]);

  bool any = false;
  for (int l = 0; l < LENGTHS; ++l) {
    if (!round.begin(board::PADS, N, CHARGES[l])) {
      round.end();
      console.printf("%lu charges: the chip's touch driver refused", static_cast<unsigned long>(CHARGES[l]));
      continue;
    }
    uint32_t sum[3] = {}, worst = 0;
    bool ended = true;
    for (int r = 0; r < WARM_UP && ended; ++r) ended = round.round();
    at = xTaskGetTickCount();
    for (int r = 0; r < READINGS && ended; ++r) {
      ended = round.round();
      const auto& c = round.cost();
      sum[0] += c.touch, sum[1] += c.charge, sum[2] += c.resistance;
      worst = std::max(worst, c.all());
      for (int i = 0; i < N; ++i) {
        own[l][i].add(round.read(i, Way::Touch));
        for (int k = 0; k < 2; ++k) after[l][k][i] += round.read(i, others[k]) / READINGS;
      }
      // (a round past its time is followed at once, but for a tick the loop's neighbours get)
      if (xTaskDelayUntil(&at, pdMS_TO_TICKS(sensing::PERIOD_MS)) == pdFALSE) vTaskDelay(1), at = xTaskGetTickCount();
    }
    round.end();
    if (!ended) {
      console.printf("%lu charges: a touch reading never ended", static_cast<unsigned long>(CHARGES[l]));
      continue;
    }
    const checks::Result v = checks::ways(worst, today, own[l], N);
    any = any || v.verdict == checks::Verdict::Pass;
    console.printf("%lu charges: touch %lu, charge %lu, resistance %lu us; %s: %s", static_cast<unsigned long>(CHARGES[l]), static_cast<unsigned long>(sum[0] / READINGS),
                   static_cast<unsigned long>(sum[1] / READINGS), static_cast<unsigned long>(sum[2] / READINGS), checks::word(v.verdict), v.detail);
  }
  console.printf("touch at rest, and how far it wanders: today; then in rounds of 500, 200, 100, 50 charges");
  for (int i = 0; i < N; ++i)
    console.printf("  pin %-2u %7.0f %.3f%%; %7.0f %.3f%%, %.0f %.3f%%, %.0f %.3f%%, %.0f %.3f%%", board::PADS[i], today[i].mean(), today[i].percent(), own[0][i].mean(),
                   own[0][i].percent(), own[1][i].mean(), own[1][i].percent(), own[2][i].mean(), own[2][i].percent(), own[3][i].mean(), own[3][i].percent());
  console.printf("charge in us, resistance in ohms (300000: open): today; then in rounds of 100 charges");
  for (int i = 0; i < N; ++i)
    console.printf("  pin %-2u %.3f %.0f; %.3f %.0f", board::PADS[i], static_cast<double>(before[0][i]), static_cast<double>(before[1][i]), static_cast<double>(after[2][0][i]),
                   static_cast<double>(after[2][1][i]));
  console.printf("ways: %s", any ? "all three fit, so the pins can be read by all of them together" : "none of these fits; the pins go on as they are");
}

}  // namespace protocell::ways
