#pragma once
// The chip as an engine on a stage (engine/stage.h): one Chip, its two engines over its four voices, played by MIDI as
// ChipCell plays it. Channel 10 is chip_rhythm's (a note a hit of its kit, a program its kit's preset); every other
// channel is chip_melody's (a note a note, a program its preset). Volume (CC 7) is the chip's, pitch bend the melody's,
// CC 120 and 123 as MIDI has them. Its rate is the build's (MC_CHIP_RATE, osc.h): begin() at another is refused, and the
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
    applyMelodyPreset(chip, 0);
    applyRhythmPreset(chip, 0);
  }
  bool running() const { return ok; }

  void midi(const MidiMsg& m) override {
    const uint8_t kind = m.status & 0xF0, ch = static_cast<uint8_t>((m.status & 0x0F) + 1);
    const bool rhythm = ch == RHYTHM_CHANNEL;
    if (m.isNoteOn()) return rhythm ? chip.hit(m.data1, m.data2) : chip.noteOn(m.data1, m.data2);
    if (m.isNoteOff()) return rhythm ? void() : chip.noteOff(m.data1);  // (a hit runs its script out)
    if (kind == 0xC0) return rhythm ? applyRhythmPreset(chip, m.data1) : applyMelodyPreset(chip, m.data1);
    if (m.isPitchBend() && !rhythm) return chip.bend(static_cast<int16_t>((m.data2 << 7 | m.data1) - 8192));
    if (!m.isCc()) return;
    if (m.data1 == 7) chip.setVolume(static_cast<float>(m.data2) / 127.0f);
    else if (m.data1 == 120) chip.allSoundOff();
    else if (m.data1 == 123) chip.allNotesOff();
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
  static constexpr size_t BLOCK = 64;
  int16_t block[BLOCK] = {};
  bool ok = false, quiet = true;
};

}  // namespace mc::chip
