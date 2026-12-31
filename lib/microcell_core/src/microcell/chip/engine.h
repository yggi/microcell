#pragma once
// The chip as an engine on a stage (engine/stage.h): one Chip, its two engines over its four voices, played by MIDI as
// ChipCell plays it. Channel 10 is chip_rhythm's (a note a hit of its kit, a program its kit's preset); every other
// channel is chip_melody's (a note a note, a program its preset). Volume (CC 7) is the chip's, pitch bend the melody's,
// CC 120 and 123 as MIDI has them. The GM sound controllers move chip_melody's sound as they move the SAM2695's: 64 is the
// preset's own value, 0 and 127 the ends of its range (cutoff 74, resonance 71, attack 73, decay 75, release 72,
// vibrato rate 76, depth 77, delay 78), and portamento (CC 65, its time CC 5) its glide; so fifth's Sound and Tone pages
// play the chip as they play the SAM. Its rate is the build's (MC_CHIP_RATE, osc.h): begin() at another is refused, and the
// engine stays silent, rather than play at the wrong pitch. Pure: the native tests include it.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 3.
#include <cstddef>
#include <cstdint>

#include "../engine/engine.h"
#include "chip.h"
#include "presets.h"

namespace mc::chip {

class Engine : public mc::engine::Engine {
public:
  static constexpr uint8_t RHYTHM_CHANNEL = 10;
  static constexpr float SCALE = 1.0f / 32768.0f;

  const char* id() const override { return "chip"; }
  void begin(uint32_t rate) override {
    ok = rate == SAMPLE_RATE;
    chip.reset();
    melody(0);
    applyRhythmPreset(chip, 0);
  }
  bool running() const { return ok; }

  void midi(const MidiMsg& m) override {
    const uint8_t kind = m.status & 0xF0, ch = static_cast<uint8_t>((m.status & 0x0F) + 1);
    const bool rhythm = ch == RHYTHM_CHANNEL;
    if (m.isNoteOn()) return rhythm ? chip.hit(m.data1, m.data2) : chip.noteOn(m.data1, m.data2);
    if (m.isNoteOff()) return rhythm ? void() : chip.noteOff(m.data1);  // (a hit runs its script out)
    if (kind == 0xC0) return rhythm ? applyRhythmPreset(chip, m.data1) : melody(m.data1);
    if (m.isPitchBend() && !rhythm) return chip.bend(static_cast<int16_t>((m.data2 << 7 | m.data1) - 8192));
    if (!m.isCc()) return;
    if (m.data1 == 7) chip.setVolume(static_cast<float>(m.data2) / 127.0f);
    else if (m.data1 == 120) chip.allSoundOff();
    else if (m.data1 == 123) chip.allNotesOff();
    else if (rhythm) return;
    else if (m.data1 == 5) glideTime = m.data2, glide();
    else if (m.data1 == 65) glideOn = m.data2 >= 64, glide();
    else
      for (const Tone& t : TONES)
        if (t.cc == m.data1) chip.setMelodyParam(t.param, around(t.param, m.data2));
  }

  void render(float* left, float* right, size_t n) override {
    if (!ok) {
      for (size_t k = 0; k < n; ++k) left[k] = right[k] = 0;
      return void(quiet = true);
    }
    for (size_t done = 0; done < n;) {
      const size_t k = n - done < BLOCK ? n - done : BLOCK;
      chip.render(block, k);
      for (size_t i = 0; i < k; ++i) left[done + i] = right[done + i] = static_cast<float>(block[i]) * SCALE;
      done += k;
    }
    quiet = true;
    for (uint8_t v = 0; v < VOICES; ++v) quiet = quiet && !chip.voiceAt(v).audible();
  }
  bool silent() const override { return quiet; }

  Chip chip;

private:
  struct Tone {
    uint8_t cc, param;
  };
  static constexpr Tone TONES[] = {{74, MP_CUTOFF}, {71, MP_RESONANCE}, {73, MP_ATTACK}, {75, MP_DECAY},
                                   {72, MP_RELEASE}, {76, MP_VIB_RATE}, {77, MP_VIB_DEPTH}, {78, MP_VIB_DELAY}};
  float base[MP_COUNT] = {};  // the preset's values, what 64 stands for
  uint8_t glideTime = 0;
  bool glideOn = false;

  void melody(uint8_t slot) {
    applyMelodyPreset(chip, slot);
    for (uint8_t i = 0; i < MP_COUNT; ++i) base[i] = chip.melodyParam(i);
    glideOn = false;
  }
  // `v` (0 to 127) about the preset's value: 64 it, 0 the range's bottom, 127 its top
  float around(uint8_t p, uint8_t v) const {
    const ParamRange& r = MELODY_RANGES[p];
    if (v <= 64) return base[p] + (r.lo - base[p]) * static_cast<float>(64 - v) / 64.0f;
    return base[p] + (r.hi - base[p]) * static_cast<float>(v - 64) / 63.0f;
  }
  void glide() {
    const ParamRange& r = MELODY_RANGES[MP_GLIDE];
    chip.setMelodyParam(MP_GLIDE, glideOn ? r.lo + (r.hi - r.lo) * static_cast<float>(glideTime) / 127.0f : base[MP_GLIDE]);
  }

  static constexpr size_t BLOCK = 64;
  int16_t block[BLOCK] = {};
  bool ok = false, quiet = true;
};

}  // namespace mc::chip
