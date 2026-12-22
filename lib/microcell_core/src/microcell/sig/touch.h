#pragma once
#include <cmath>
#include <cstdint>

#include "calibrate.h"
#include "smooth.h"

namespace mc::sig {

// ============================================================================
// A capacitive pad: raw touch counts to a gate, a strike velocity and a continuous pressure.
//
// The baseline is the reading with nothing on the pad. It is measured at start (the first
// `settleScans` readings, the pad untouched), then follows slow drift (temperature, humidity,
// USB versus battery ground) while the pad is free, falls fast when the reading drops below it,
// and is frozen while touched. The amount is the rise over the baseline as a fraction of a full
// contact's rise, which is learned: it starts at `fullRatio` of the baseline and grows to the
// largest rise a finger has made. The ESP32-S3's counts rise with touch; set `falling` for chips
// whose counts drop (the original ESP32).
//
// On touch the pad waits `strikeMs` and takes the peak amount in that window as the velocity
// (a firmer, faster thumb covers more of the pad sooner), then reports TOUCH_ON. Pressure is the
// amount smoothed while touched. Pure: the device reads the counts and passes the time.
// ============================================================================

enum TouchEvent : uint8_t { TOUCH_ON = 1 << 0, TOUCH_OFF = 1 << 1 };

struct TouchConfig {
  float on = 0.15f;          // amount that opens the gate
  float off = 0.08f;         // amount that closes it
  float fullRatio = 0.25f;   // first guess of a full contact's rise, as a fraction of the baseline
  float noiseK = 6.0f;       // the rise must also exceed this many times the free pad's noise
  uint16_t strikeMs = 6;     // velocity window after the gate opens
  float velocityFull = 0.6f; // peak amount in the window that reads as full velocity
  float pressureS = 0.015f;  // pressure smoothing time constant
  float driftS = 4.0f;       // baseline time constant while free (upward drift)
  float dropS = 0.25f;       // baseline time constant when the reading falls below it
  uint16_t settleScans = 16; // readings averaged into the first baseline
  bool falling = false;
  float fullRise = 0;        // a full contact's rise as a number, where it is known (0: from fullRatio)
  bool learnFull = true;     // a firmer contact than any yet widens the range; false: it stays, and reads as full
};

class TouchSignal {
public:
  TouchConfig cfg;

  void recalibrate() { settled = 0; sum = 0; gate = false; striking = false; full = 0; amt = 0; above = 0; }

  bool ready() const { return settled >= cfg.settleScans && cfg.settleScans > 0; }
  bool touched() const { return gate && !striking; }
  float amount() const { return amt; }
  float pressure() const { return touched() ? press.y : 0.0f; }
  float velocity() const { return vel; }
  float baseline() const { return base; }
  float noise() const { return noiseLevel; }
  float rise() const { return above; }  // the last reading over the baseline, in its own unit
  bool open() const { return gate; }    // over the threshold, its strike being measured or done

  // Returns a mask of TouchEvent.
  uint8_t update(float raw, uint32_t nowMs) {
    float dt = primedTime ? static_cast<float>(static_cast<uint32_t>(nowMs - lastMs)) * 0.001f : 0.0f;
    lastMs = nowMs;
    primedTime = true;

    if (!ready()) {
      sum += raw;
      if (++settled >= cfg.settleScans) {
        base = sum / (cfg.settleScans ? cfg.settleScans : 1);
        full = firstFull();
        noiseLevel = 0;
      }
      amt = 0;
      return 0;
    }

    const float rise = above = cfg.falling ? base - raw : raw - base;
    float floorFull = firstFull() * 0.25f;
    if (full < floorFull) full = floorFull;
    if (!cfg.learnFull) full = firstFull();  // (told, and it may be told anew)
    if (full <= 0) full = 1;
    if (cfg.learnFull && gate && rise > full) full = rise;  // learn a full contact from the firmest one yet
    amt = clamp01(rise / full);

    uint8_t ev = 0;
    if (!gate) {
      // Free: track drift and noise.
      if (rise < 0) base += towards(raw - base, dt, cfg.dropS);
      else if (amt < cfg.off) base += towards(raw - base, dt, cfg.driftS);
      // (no more of a rise than opens the gate: the strikes of a fast player would count as noise, and hide a soft one)
      noiseLevel += towards(std::fmin(std::fabs(rise), cfg.on * full) - noiseLevel, dt, 0.5f);
      if (amt >= cfg.on && rise > cfg.noiseK * noiseLevel) {
        gate = true;
        striking = true;
        strikeAt = nowMs;
        peak = amt;
      }
    } else if (amt <= cfg.off) {
      bool was = !striking;
      gate = false;
      striking = false;
      if (was) ev |= TOUCH_OFF;
      // A touch too short to finish its strike never reported an on, so it reports no off.
    }

    if (gate && striking) {
      if (amt > peak) peak = amt;
      if (static_cast<uint32_t>(nowMs - strikeAt) >= cfg.strikeMs) {
        striking = false;
        vel = clamp01(peak / (cfg.velocityFull > 0 ? cfg.velocityFull : 1.0f));
        if (vel < 0.01f) vel = 0.01f;
        press.reset(amt);
        ev |= TOUCH_ON;
      }
    } else if (gate) {
      press.tau = cfg.pressureS;
      press.step(amt, dt);
    }
    return ev;
  }

private:
  float firstFull() const { return cfg.fullRise > 0 ? cfg.fullRise : std::fabs(base) * cfg.fullRatio; }
  static float towards(float diff, float dt, float tau) {
    if (tau <= 0 || dt <= 0) return diff;
    return diff * (1.0f - std::exp(-dt / tau));
  }

  uint16_t settled = 0;
  float sum = 0, base = 0, full = 0, amt = 0, vel = 0, peak = 0, noiseLevel = 0, above = 0;
  bool gate = false, striking = false, primedTime = false;
  uint32_t strikeAt = 0, lastMs = 0;
  OnePole press;
};

}  // namespace mc::sig
