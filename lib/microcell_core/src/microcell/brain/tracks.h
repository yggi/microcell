#pragma once
#include <Arduino.h>
#include <microcell/gear/gm.h>
#include <microcell/seq/sequencer.h>
#include "routes.h"

namespace mc {
namespace brain {

// Companion's eight tracks: the library's sequencer (mc::seq), started as the suitcase is wired.
using Sequencer = mc::seq::Sequencer;
using Track = mc::seq::Track;
using Step = mc::seq::Step;
using StepClipboard = mc::seq::StepClipboard;
using EuclidRig = mc::seq::EuclidRig;

inline constexpr mc::seq::TrackDefault TRACK_DEFAULTS[Sequencer::NUM_TRACKS] = {
  {"SAM 1", routes::Sam, 1,  33, 48, true,  true},  // Finger Bass
  {"SAM 2", routes::Sam, 2,  4,  60, true,  true},  // E.Piano 1
  {"SAM 3", routes::Sam, 3,  81, 60, true,  true},  // Saw Lead
  {"DRUMS", routes::Sam, 10, 0,  36, false, false}, // Standard Kit
  {"EXT 1", routes::Ext, 1,  0,  48, true,  true},  // Circuit Synth 1
  {"EXT 2", routes::Ext, 2,  0,  60, true,  true},  // Circuit Synth 2
  {"EXT 3", routes::Ext, 4,  0,  60, true,  true},  // NTS-1 mk2
  {"EXT 4", routes::Ext, 5,  0,  60, false, false}, // FM-1 / EP-133
};

// At boot, the SAM2695's parts get the programs, volume, expression and pan of the tracks on it
// (the drum part a kit the ROM has); external gear keeps what it has.
inline void applySamVoices(Sequencer& seq, mc::voice::Voices& voices) {
  for (uint8_t i = 0; i < Sequencer::NUM_TRACKS; ++i) {
    Track& t = seq.track(i);
    if (t.bus == routes::Sam || t.bus == routes::SamAndExt) {
      if (t.midiCh == 10) {
        t.bank = 0;
        t.program = mc::gm::sanitizeDrumKit(t.program);
      }
      voices.program(routes::Sam, t.midiCh, t.bank, t.program);
      voices.cc(routes::Sam, t.midiCh, 7, t.volume);
      voices.cc(routes::Sam, t.midiCh, 11, t.expr);
      voices.cc(routes::Sam, t.midiCh, 10, t.pan);
      delay(2);
    }
  }
}

}  // namespace brain
}  // namespace mc
