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

// A track's name says what plays it: its route's word and its place among the tracks on that route ("SAM 2", "CELLS 1",
// "EXT D 1"), a drum channel on the SAM "DRUMS" and on the chip "CHP KIT". Named again whenever a route or channel
// changes, so a track moved to another engine no longer says the one it left; the defaults name themselves as before.
inline constexpr const char* TRACK_WORDS[routes::ALL] = {"SAM", "L6", "EXT", "SAM+C", "EXT D", "CELLS", "CHIP"};
inline void nameTracks(Sequencer& seq) {
  uint8_t count[routes::ALL] = {};
  for (uint8_t i = 0; i < Sequencer::NUM_TRACKS; ++i) {
    Track& t = seq.track(i);
    const uint8_t r = t.bus < routes::ALL ? t.bus : 0;
    const bool drums = t.midiCh == 10 && (r == routes::Sam || r == routes::SamAndExt || r == routes::Chip);
    if (drums) snprintf(t.label, sizeof(t.label), "%s", r == routes::Chip ? "CHP KIT" : "DRUMS");
    else snprintf(t.label, sizeof(t.label), "%s %u", TRACK_WORDS[r], static_cast<unsigned>(++count[r]));
  }
}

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
