#pragma once
// The band: one chip a track (six, one per app), the shared groove's clock stepping them, and
// their mix. The audio task calls render() for every block; the shell reads what it publishes
// (the step, each track's last hits and loudness) and edits the SIM it plays from. Pure (the chip
// is), so the desktop tools render the same groove the handset plays.
//
// Between the two cores: the shell writes single bytes of `sim` (a level, a mute, a step, the
// tempo), which the band reads at its next step or block; a whole SIM changes hands through
// load(), taken at the start of a block. Also from the shell: which apps are open (an app left
// alone fades out over seconds and closes: its chip stops), the touch sounds (a seventh chip, in
// the key, outside the groove), and the broken screen's effects on the mix (glitch.h).
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <microcell/chip/chip.h>
#include <microcell/chip/presets.h>
#include <microcell/groove/sim.h>
#include <microcell/groove/tracks.h>
#include <microcell/mix/sum.h>

#include "glitch.h"

namespace cellphone {

namespace groove = mc::groove;

class Band {
public:
  static constexpr int TRACKS = groove::ROLE_COUNT;
  static constexpr size_t BLOCK = 64;
  static constexpr uint32_t RATE = mc::chip::SAMPLE_RATE;

  static constexpr int32_t LIFE = 4096;        // an open app's gain
  static constexpr int32_t FADE_IN = 4096 / 100;  // per block: 0.2 s
  static constexpr int32_t FADE_OUT = 1;          // per block: 8 s

  groove::Sim sim = groove::freshSim();
  Glitch glitch;

  // An app open (it plays, fading in) or closed (it fades out, then stops). From the shell.
  void setOpen(int t, bool open) { open_[t] = open; }
  bool closed(int t) const { return !open_[t] && life_[t] == 0; }
  int life(int t) const { return life_[t]; }  // 0..LIFE

  // The touch sounds: a finger down, lifted, a crack, the screen fixed. `y` the height on the
  // screen (0 top .. 255 bottom): higher is higher in the scale.
  enum Touch : uint8_t { DOWN = 0, UP, CRACK, FIX };
  void touchSound(Touch kind, uint8_t y) {
    const uint8_t h = uiHead_.load(std::memory_order_relaxed);
    const uint8_t next = uint8_t((h + 1) % UI_QUEUE);
    if (next == uiTail_.load(std::memory_order_acquire)) return;  // full: drop it
    uiQueue_[h] = uint8_t(kind << 6 | (y >> 2));
    uiHead_.store(next, std::memory_order_release);
  }

  void begin() {
    for (int t = 0; t < TRACKS; ++t) {
      chip_[t].reset();
      chip_[t].setMelodyVoices(groove::ROLE_VOICES[t] < 1 ? 1 : groove::ROLE_VOICES[t]);
      chip_[t].setVolume(0.6f);
      applied_[t] = 0xFF;
      mutedSeen_[t] = false;
    }
    ui_.reset();
    ui_.setMelodyVoices(2);
    mc::chip::applyMelodyPreset(ui_, 9);   // Ring Bell: it rings out by itself
    mc::chip::applyRhythmPreset(ui_, 3);   // Sci-Fi: the crack, the fix
    ui_.setVolume(0.5f);
    glitch.clear();
    applySounds();
    clock_.set(sim.settings);
    clock_.restart();
    playStep(0);
  }

  // A whole SIM to play from the next block on (from the shell's core).
  void load(const groove::Sim& s) {
    pending_ = s;
    hasPending_.store(true, std::memory_order_release);
  }

  // `n` samples of the mix (n <= BLOCK), at full scale: the volume is the output's.
  void render(int16_t* out, size_t n) {
    if (hasPending_.load(std::memory_order_acquire)) {
      sim = pending_;
      hasPending_.store(false, std::memory_order_relaxed);
      for (auto& c : chip_) c.allNotesOff();
      clock_.restart();
      applySounds();
      clock_.set(sim.settings);
      playStep(0);
    }
    applySounds();
    clock_.set(sim.settings);
    touchSounds();
    for (int t = 0; t < TRACKS; ++t) {
      if (open_[t]) life_[t] = life_[t] + FADE_IN > LIFE ? LIFE : life_[t] + FADE_IN;
      else life_[t] = life_[t] > FADE_OUT ? life_[t] - FADE_OUT : 0;
    }
    int32_t bus[BLOCK];
    memset(bus, 0, sizeof bus);
    uint16_t peaks[TRACKS] = {};
    size_t done = 0;
    while (done < n) {
      const uint32_t left = uint32_t(n - done);
      const uint32_t k = clock_.untilStep() < left ? clock_.untilStep() : left;
      for (int t = 0; t < TRACKS; ++t) {
        if (closed(t)) continue;  // a closed app costs nothing
        int16_t* tmp = scratch_;
        chip_[t].render(tmp, k);
        const groove::Track& tr = sim.tracks[t];
        const uint16_t pk = mc::mix::peak(tmp, k);
        if (pk > peaks[t]) peaks[t] = pk;
        if (!tr.mute) mc::mix::add(bus + done, tmp, k, (tr.level * life_[t]) >> 12);
      }
      ui_.render(scratch_, k);
      mc::mix::add(bus + done, scratch_, k, 40);
      done += k;
      if (clock_.advance(k)) playStep(clock_.step());
    }
    mc::mix::finish(bus, out, n, 64);
    glitch.process(out, n, (clock_.length(0) + clock_.length(1)) / 2, RATE);
    for (int t = 0; t < TRACKS; ++t) peak_[t] = sim.tracks[t].mute || closed(t) ? 0 : peaks[t];
    mixPeak_ = mc::mix::peak(out, n);
    uint8_t v = 0;
    for (auto& c : chip_)
      for (uint8_t i = 0; i < mc::chip::VOICES; ++i) v += c.voiceAt(i).audible();
    voices_ = v;
  }

  // --- what the shell reads ---
  uint32_t step() const { return step_; }
  // Counts up each time a step of track `t` played something (the icon's pulse).
  uint8_t hits(int t) const { return hits_[t]; }
  // The loudness of track `t` in the last block, 0..32767, before its level.
  uint16_t peak(int t) const { return peak_[t]; }
  uint16_t mixPeak() const { return mixPeak_; }
  // Voices sounding at the end of the last block, over every chip.
  uint8_t voices() const { return voices_; }

private:
  // A chip that counts what it was asked to play.
  struct Counted {
    mc::chip::Chip& c;
    bool any = false;
    void noteOn(uint8_t n, uint8_t v) { c.noteOn(n, v), any = true; }
    void noteOff(uint8_t n) { c.noteOff(n); }
    void hit(uint8_t n, uint8_t v) { c.hit(n, v), any = true; }
    void allNotesOff() { c.allNotesOff(); }
  };

  void playStep(uint32_t step) {
    step_ = step;
    for (int t = 0; t < TRACKS; ++t) {
      const groove::Track& tr = sim.tracks[t];
      if (tr.mute || tr.level == 0 || closed(t)) {
        if (!mutedSeen_[t]) chip_[t].allNotesOff(), mutedSeen_[t] = true;
        continue;
      }
      mutedSeen_[t] = false;
      Counted out{chip_[t]};
      groove::play(groove::Role(t), tr, sim.settings, step, out);
      if (out.any) ++hits_[t];
    }
  }

  // A track's sound, when it changed: its chip preset.
  void applySounds() {
    for (int t = 0; t < TRACKS; ++t) {
      const uint8_t s = sim.tracks[t].sound % 3;
      if (s == applied_[t]) continue;
      applied_[t] = s;
      const uint8_t preset = groove::soundPreset(groove::Role(t), s);
      if (t == groove::DRUMS) mc::chip::applyRhythmPreset(chip_[t], preset);
      else mc::chip::applyMelodyPreset(chip_[t], preset);
    }
  }

  void touchSounds() {
    for (;;) {
      const uint8_t t = uiTail_.load(std::memory_order_relaxed);
      if (t == uiHead_.load(std::memory_order_acquire)) return;
      const uint8_t e = uiQueue_[t];
      uiTail_.store(uint8_t((t + 1) % UI_QUEUE), std::memory_order_release);
      const int degree = 13 - ((e & 63) * 14) / 64;  // the top of the screen two octaves up
      switch (e >> 6) {
        case DOWN: ui_.noteOn(uint8_t(groove::note(sim.settings, degree, 5)), 90); break;
        case UP: ui_.noteOn(uint8_t(groove::note(sim.settings, degree - 2, 5)), 60); break;
        case CRACK: ui_.hit(38, 127), ui_.hit(60, 110); break;
        default: ui_.hit(42, 100), ui_.noteOn(uint8_t(groove::note(sim.settings, 7, 5)), 80); break;
      }
      ui_.allNotesOff();  // the bell rings out on its own
    }
  }

  static constexpr uint8_t UI_QUEUE = 16;
  mc::chip::Chip ui_;
  uint8_t uiQueue_[UI_QUEUE] = {};
  std::atomic<uint8_t> uiHead_{0}, uiTail_{0};
  volatile bool open_[TRACKS] = {true, true, true, true, true, true};
  volatile int32_t life_[TRACKS] = {LIFE, LIFE, LIFE, LIFE, LIFE, LIFE};

  mc::chip::Chip chip_[TRACKS];
  groove::Clock clock_{RATE};
  groove::Sim pending_;
  std::atomic<bool> hasPending_{false};
  uint8_t applied_[TRACKS] = {};
  bool mutedSeen_[TRACKS] = {};
  int16_t scratch_[BLOCK];
  volatile uint32_t step_ = 0;
  volatile uint8_t hits_[TRACKS] = {};
  volatile uint16_t peak_[TRACKS] = {};
  volatile uint16_t mixPeak_ = 0;
  volatile uint8_t voices_ = 0;
};

}  // namespace cellphone
