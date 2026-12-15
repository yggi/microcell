#pragma once
// The band: one chip a track (six, one per app), the shared groove's clock stepping them, and
// their mix. The audio task calls render() for every block; the shell reads what it publishes
// (the step, each track's last hits and loudness) and edits the SIM it plays from. Pure (the chip
// is), so the desktop tools render the same groove the handset plays.
//
// Between the two cores: the shell writes single bytes of `sim` (a level, a mute, a step, the
// tempo), which the band reads at its next step or block; a whole SIM changes hands through
// load(), taken at the start of a block.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <microcell/chip/chip.h>
#include <microcell/chip/presets.h>
#include <microcell/groove/sim.h>
#include <microcell/groove/tracks.h>
#include <microcell/mix/sum.h>

namespace cellphone {

namespace groove = mc::groove;

class Band {
public:
  static constexpr int TRACKS = groove::ROLE_COUNT;
  static constexpr size_t BLOCK = 64;
  static constexpr uint32_t RATE = mc::chip::SAMPLE_RATE;

  groove::Sim sim = groove::freshSim();

  void begin() {
    for (int t = 0; t < TRACKS; ++t) {
      chip_[t].reset();
      chip_[t].setMelodyVoices(groove::ROLE_VOICES[t] < 1 ? 1 : groove::ROLE_VOICES[t]);
      chip_[t].setVolume(0.6f);
      applied_[t] = 0xFF;
      mutedSeen_[t] = false;
    }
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
    int32_t bus[BLOCK];
    memset(bus, 0, sizeof bus);
    uint16_t peaks[TRACKS] = {};
    size_t done = 0;
    while (done < n) {
      const uint32_t left = uint32_t(n - done);
      const uint32_t k = clock_.untilStep() < left ? clock_.untilStep() : left;
      for (int t = 0; t < TRACKS; ++t) {
        int16_t* tmp = scratch_;
        chip_[t].render(tmp, k);
        const groove::Track& tr = sim.tracks[t];
        const uint16_t pk = mc::mix::peak(tmp, k);
        if (pk > peaks[t]) peaks[t] = pk;
        if (!tr.mute) mc::mix::add(bus + done, tmp, k, tr.level);
      }
      done += k;
      if (clock_.advance(k)) playStep(clock_.step());
    }
    mc::mix::finish(bus, out, n, 64);
    for (int t = 0; t < TRACKS; ++t) peak_[t] = sim.tracks[t].mute ? 0 : peaks[t];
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
      if (tr.mute || tr.level == 0) {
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
