#pragma once
#include <cstdint>
#include "../voice/voices.h"

namespace mc {
namespace keys {

// Keys played live on voices. Each key's release goes where its press went, and a sustain (the
// pedal, or a pad held as one) lifts on the voice it went down on, so changing the target track
// mid-phrase never strands a note. Lifted from companion's controller.h (yggi/microcell f6fa047):
// its heldKeys, sustainVoice and padSustainVoice.
class LiveKeys {
public:
  explicit LiveKeys(voice::Voices& v) : voices(v) {}

  // Plays `key` on a route and channel; a key still sounding from an earlier press is released first.
  void play(uint8_t route, uint8_t ch, uint8_t key, uint8_t vel) {
    key &= 0x7F;
    if (held[key].ch != 0) voices.noteOff(held[key].route, held[key].ch, held[key].note, 0);
    held[key] = {route, ch, key};
    voices.noteOn(route, ch, key, vel);
  }

  // Sounds `key` and remembers where, without releasing an earlier press (step recording, a bass
  // following transposition: the earlier note keeps its own release).
  void sound(uint8_t route, uint8_t ch, uint8_t key, uint8_t vel) {
    key &= 0x7F;
    voices.noteOn(route, ch, key, vel);
    held[key] = {route, ch, key};
  }

  void release(uint8_t key, uint8_t vel) {
    key &= 0x7F;
    if (held[key].ch == 0) return;
    voices.noteOff(held[key].route, held[key].ch, held[key].note, vel);
    held[key].ch = 0;
  }

  // The sustain pedal (CC 64) for a route and channel: down sustains there (lifting one held
  // elsewhere), up lifts where it went down.
  void pedal(uint8_t route, uint8_t ch, uint8_t value) {
    if (value >= 64) {
      if (pedalOn.ch != 0 && (pedalOn.route != route || pedalOn.ch != ch)) voices.cc(pedalOn.route, pedalOn.ch, 64, 0);
      pedalOn = {route, ch, 0};
      voices.cc(route, ch, 64, value);
    } else if (pedalOn.ch != 0) {
      voices.cc(pedalOn.route, pedalOn.ch, 64, value);
      pedalOn.ch = 0;
    } else {
      voices.cc(route, ch, 64, value);
    }
  }

  // A second sustain (a pad held as a pedal): on sustains a route and channel fully, off lifts it.
  void padSustain(bool on, uint8_t route = 0, uint8_t ch = 0) {
    if (on) {
      padOn = {route, ch, 0};
      voices.cc(route, ch, 64, 127);
    } else if (padOn.ch != 0) {
      voices.cc(padOn.route, padOn.ch, 64, 0);
      padOn.ch = 0;
    }
  }
  bool padSustained() const { return padOn.ch != 0; }

  // Releases every held key and lifts the pedal and the pad sustain.
  void releaseAll() {
    for (uint8_t k = 0; k < 128; ++k) release(k, 0);
    if (pedalOn.ch != 0) {
      voices.cc(pedalOn.route, pedalOn.ch, 64, 0);
      pedalOn.ch = 0;
    }
    padSustain(false);
  }

private:
  struct Held {
    uint8_t route = 0;
    uint8_t ch = 0;  // 0: not sounding
    uint8_t note = 0;
  };
  voice::Voices& voices;
  Held held[128];
  Held pedalOn;
  Held padOn;
};

}  // namespace keys
}  // namespace mc
