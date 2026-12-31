#pragma once
// What a finger on a touch surface can set (TOUCH_AXES, touch_rows.h), laid over the gear's own values:
// `send` says a value to the gear and keeps nothing, `own` is the value kept, to go back to. A track's
// sound is by track, an L6max send by its channel, the SAM2695's reverb time and chorus depth are one
// each for all its tracks. The roll is the sequencer's (touch_shape.h).
#include <cstdint>
#include <microcell/voice/voices.h>
#include "routes.h"
#include "touch_rows.h"
#include "tracks.h"

namespace mc {
namespace brain {

class TouchGear {
public:
  TouchGear(Sequencer& s, Outputs& o) : seq(s), out(o) {}

  static bool perTrack(TouchAxis a) { return isValue(a) && !perChannel(a) && a != TouchAxis::ReverbTime && a != TouchAxis::ChorusDepth && a != TouchAxis::Roll; }
  static bool perChannel(TouchAxis a) { return a == TouchAxis::Aux1 || a == TouchAxis::Aux2; }

  // Whether it does anything there: CC 80 and 81 are an external track's macros (the SAM2695 reads them
  // as its effects' types), and a muted track's volume stays down.
  bool reaches(TouchAxis a, uint8_t i) const {
    if (!isValue(a)) return false;
    if (a == TouchAxis::Macro1 || a == TouchAxis::Macro2) return seq.track(i).bus != routes::Sam;
    if (a == TouchAxis::Volume) return !seq.isTrackEffectivelyMuted(i);
    return true;
  }
  uint8_t own(TouchAxis a, uint8_t i) const {
    if (a == TouchAxis::ReverbTime) return out.sam.globals().reverbTime;
    if (a == TouchAxis::ChorusDepth) return out.sam.globals().chorusDepth;
    if (a == TouchAxis::Aux1) return out.l6.strip(i).aux1;
    if (a == TouchAxis::Aux2) return out.l6.strip(i).aux2;
    if (!perTrack(a)) return 0;
    const Track& t = seq.track(i);
    switch (a) {
      case TouchAxis::Cutoff: return t.cutoff;
      case TouchAxis::Resonance: return t.resonance;
      case TouchAxis::Reverb: return t.reverb;
      case TouchAxis::Chorus: return t.chorus;
      case TouchAxis::VibRate: return t.vibRate;
      case TouchAxis::VibDepth: return t.vibDepth;
      case TouchAxis::Attack: return t.attack;
      case TouchAxis::Decay: return t.decay;
      case TouchAxis::Release: return t.release;
      case TouchAxis::Pan: return t.pan;
      case TouchAxis::Expression: return t.expr;
      case TouchAxis::Volume: return t.volume;
      case TouchAxis::Macro1: return t.macro1;
      case TouchAxis::Macro2: return t.macro2;
      default: return 0;
    }
  }
  void send(TouchAxis a, uint8_t i, uint8_t v) {
    if (!reaches(a, i)) return;
    if (a == TouchAxis::ReverbTime) return out.sam.layReverbTime(v);
    if (a == TouchAxis::ChorusDepth) return out.sam.layChorusDepth(v);
    if (a == TouchAxis::Aux1) return out.l6.layAux1(i, v);
    if (a == TouchAxis::Aux2) return out.l6.layAux2(i, v);
    if (!perTrack(a)) return;
    using mc::voice::Tone;
    const Track& t = seq.track(i);
    auto& voices = out.voices;
    switch (a) {
      case TouchAxis::Cutoff: voices.tone(t.bus, t.midiCh, Tone::Cutoff, v); break;
      case TouchAxis::Resonance: voices.tone(t.bus, t.midiCh, Tone::Resonance, v); break;
      case TouchAxis::Reverb: voices.cc(t.bus, t.midiCh, 91, v); break;
      case TouchAxis::Chorus: voices.cc(t.bus, t.midiCh, 93, v); break;
      case TouchAxis::VibRate: voices.tone(t.bus, t.midiCh, Tone::VibRate, v); break;
      case TouchAxis::VibDepth: voices.tone(t.bus, t.midiCh, Tone::VibDepth, v); break;
      case TouchAxis::Attack: voices.tone(t.bus, t.midiCh, Tone::Attack, v); break;
      case TouchAxis::Decay: voices.tone(t.bus, t.midiCh, Tone::Decay, v); break;
      case TouchAxis::Release: voices.tone(t.bus, t.midiCh, Tone::Release, v); break;
      case TouchAxis::Pan: voices.cc(t.bus, t.midiCh, 10, v); break;
      case TouchAxis::Expression: voices.cc(t.bus, t.midiCh, 11, v); break;
      case TouchAxis::Volume: voices.cc(t.bus, t.midiCh, 7, v); break;
      case TouchAxis::Macro1: voices.cc(outside(t.bus), t.midiCh, 80, v); break;
      case TouchAxis::Macro2: voices.cc(outside(t.bus), t.midiCh, 81, v); break;
      default: break;
    }
  }
  // The route it goes out by, and the bytes it takes there at most (a tone the SAM2695 takes as an NRPN, a GS message).
  uint8_t route(TouchAxis a, uint8_t i) const {
    return perTrack(a) ? seq.track(i).bus : perChannel(a) ? static_cast<uint8_t>(routes::Mixer) : static_cast<uint8_t>(routes::Sam);
  }
  uint8_t bytes(TouchAxis a, uint8_t i) const {
    switch (a) {
      case TouchAxis::Off: case TouchAxis::Roll: case TouchAxis::Notes: case TouchAxis::Chords: return 0;
      case TouchAxis::ReverbTime: case TouchAxis::ChorusDepth: return 11;
      case TouchAxis::Cutoff: case TouchAxis::Resonance: case TouchAxis::VibRate: case TouchAxis::VibDepth:
      case TouchAxis::Attack: case TouchAxis::Decay: case TouchAxis::Release: return isExtRoute(seq.track(i).bus) ? 3 : 9;
      default: return 3;
    }
  }

private:
  static uint8_t outside(uint8_t bus) { return bus == routes::SamAndExt ? static_cast<uint8_t>(routes::Ext) : bus; }  // as host.h's sendMacro

  Sequencer& seq;
  Outputs& out;
};

}  // namespace brain
}  // namespace mc
