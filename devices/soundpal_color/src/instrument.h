#pragma once
// The synth side of SoundPal Color: MIDI to the chip. Two ways in:
//   handle()       MIDI from USB, by channel: the melody channel plays chip_melody, the rhythm
//                  channel chip_rhythm (as on ChipCell).
//   handleLocal()  what the routes send while local play is on, by kind: notes and poly pressure
//                  play the engine the pads play, pitch bend and pressure go to chip_melody. So the
//                  pads keep playing the synth whatever channels the routes and settings name.
// Pressure (poly or channel) adds to the Tone macro: tone = the Tone control + pressureTone x
// pressure, back to the control's value when no note is held. CCs and program changes are the
// device's: they go through its controls. Pure.
#include <cstdint>

#include <microcell/chip/chip.h>
#include <microcell/midi.h>

namespace soundpal {

class Instrument {
public:
  uint8_t melodyChannel = 1, rhythmChannel = 10;
  float pressureTone = 0.5f;  // -1..1: what full pressure adds to Tone

  explicit Instrument(mc::chip::Chip& c) : chip(c) {}

  // The Tone control's own value; pressure moves around it.
  void setTone(float v) { toneBase = v; apply(); }
  float tone() const { return toneBase; }
  float pressure() const { return press; }

  // True when the message was the synth's (a note, bend, pressure, all-notes-off).
  bool handle(const mc::MidiMsg& m) {
    const uint8_t ch = m.channel();
    if (ch == melodyChannel) return melody(m);
    if (ch == rhythmChannel) return rhythm(m);
    return false;
  }

  bool handleLocal(const mc::MidiMsg& m, bool rhythmPads) {
    const bool note = m.isNoteOn() || m.isNoteOff() || (m.status & 0xF0) == 0xA0;
    if (note && rhythmPads) return rhythm(m);
    return melody(m);
  }

  void allOff() {
    chip.allNotesOff();
    for (auto& w : heldBits) w = 0;
    held = 0;
    press = 0;
    apply();
  }

private:
  bool melody(const mc::MidiMsg& m) {
    if (m.isNoteOn()) { chip.noteOn(m.data1, m.data2); hold(m.data1, true); return true; }
    if (m.isNoteOff()) { chip.noteOff(m.data1); hold(m.data1, false); return true; }
    if (m.isPitchBend()) { chip.bend(static_cast<int16_t>(((m.data2 << 7) | m.data1) - 8192)); return true; }
    const uint8_t type = m.status & 0xF0;
    if (type == 0xA0) { if (isHeld(m.data1)) { press = m.data2 / 127.0f; apply(); } return true; }
    if (type == 0xD0) { press = held ? m.data1 / 127.0f : 0.0f; apply(); return true; }
    if (m.isCc() && m.data1 == 120) { chip.allSoundOff(); return true; }
    if (m.isCc() && m.data1 == 123) { allOff(); return true; }
    return false;
  }

  bool rhythm(const mc::MidiMsg& m) {
    if (m.isNoteOn()) { chip.hit(m.data1, m.data2); return true; }
    if (m.isNoteOff() || (m.status & 0xF0) == 0xA0) return true;  // hits play out; no pressure
    if (m.isCc() && m.data1 == 120) { chip.allSoundOff(); return true; }
    return false;
  }

  void hold(uint8_t note, bool on) {
    note &= 0x7F;
    const uint32_t bit = 1u << (note & 31);
    uint32_t& w = heldBits[note >> 5];
    if (on && !(w & bit)) { w |= bit; ++held; }
    if (!on && (w & bit)) { w &= ~bit; --held; }
    if (held == 0 && press != 0) { press = 0; apply(); }
  }
  bool isHeld(uint8_t note) const { return heldBits[(note & 0x7F) >> 5] & (1u << (note & 31)); }

  void apply() {
    float t = toneBase + pressureTone * press;
    chip.setTone(t < -1 ? -1 : (t > 1 ? 1 : t));
  }

  mc::chip::Chip& chip;
  float toneBase = 0, press = 0;
  uint32_t heldBits[4] = {};
  uint8_t held = 0;
};

}  // namespace soundpal
