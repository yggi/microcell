#pragma once
// The band: one chip a track (six, one per app), the shared groove's clock stepping them, and
// their mix. The audio task calls render() for every block; the shell reads what it publishes
// (the step, each track's last hits and loudness) and edits the SIM it plays from. Pure (the chip
// is), so the desktop tools render the same groove the handset plays.
//
// Between the two cores: the shell writes single bytes of `sim` (a level, a mute, a step, the
// tempo), which the band reads at its next step or block; a whole SIM changes hands through
// load(), taken at the start of a block. Also from the shell: which apps are open (an app left
// alone fades out over seconds and closes: its chip stops), which app's screen is open (it plays
// alone), the touch sounds (a seventh chip's clicks, outside the groove), and the broken screen's effects on the mix (glitch.h).
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <microcell/chip/chip.h>
#include <microcell/chip/presets.h>
#include <microcell/groove/sim.h>
#include <microcell/groove/tracks.h>
#include <microcell/mix/sum.h>

#include "dialup.h"
#include "foley.h"
#include "glitch.h"
#include "line.h"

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
  bool isOpen(int t) const { return open_[t]; }
  bool closed(int t) const { return !open_[t] && life_[t] == 0; }
  int life(int t) const { return life_[t]; }  // 0..LIFE

  // The touch sounds, minimal: a click for a finger down, a softer tick when lifted, a short
  // crunch for a crack, a click for the screen fixed. `y` the height on the screen (0 top .. 255
  // bottom): a little brighter higher up.
  enum Touch : uint8_t { DOWN = 0, UP, CRACK, FIX, NOTE, DTMF, AT };
  void touchSound(Touch kind, uint8_t y) { queue(uint16_t(kind << 12 | y)); }
  // A keypad key's DTMF tone ('0'..'9', '*', '#'), on the line, heard over everything.
  void dtmf(char key) { queue(uint16_t(DTMF << 12 | uint8_t(key))); }
  // An AT command typed on the modem (Dialup::Command).
  void modem(uint8_t command) { queue(uint16_t(AT << 12 | command)); }
  // The modem's line as the screen reads it: its state, where its script is, the data going by.
  const Dialup& line() const { return dialup_; }
  // A step value played now on track `t`'s chip, as its pattern would (an app's key pressed).
  void preview(int t, uint8_t value) { queue(uint16_t(NOTE << 12 | (t & 7) << 8 | value)); }

  // The dancer's form (0 plain .. 3 the lushest): the melody's chip grows vibrato, a longer
  // release, unison, then echo and pulse-width motion. From the dance's combo.
  static constexpr uint8_t LUSH_MAX = 3;
  void setLush(uint8_t level) { lush_ = level > LUSH_MAX ? LUSH_MAX : level; }
  uint8_t lush() const { return lush_; }
  // An app's screen open: it plays alone (the others go quiet, still stepping); -1: home and the
  // rest, the whole mix.
  void solo(int t) { solo_ = int8_t(t >= 0 && t < TRACKS ? t : -1); }
  int soloed() const { return solo_; }

  // Every app closed, at once (the start screen).
  void silence() {
    for (int t = 0; t < TRACKS; ++t) open_[t] = false, life_[t] = 0;
  }
  // The tune ended gracefully: from the next bar, a bar on the dominant (V7), then the tonic (I) on
  // the one, struck once by bass, chords and drums; then every app fades out and closes. Opening
  // any app on the way calls it off.
  void sleep() { sleepAsked_ = true; }
  bool sleeping() const { return sleepAsked_ || (sleepPhase_ != AWAKE && sleepPhase_ != ASLEEP); }

  Band() {
    for (int t = 0; t < TRACKS; ++t) open_[t] = true, life_[t] = LIFE, soloGain_[t] = LIFE;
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
    mc::chip::applyRhythmPreset(ui_, 0);  // the NES kit's hat, short and bright: a click
    ui_.setMelodyVoices(1);  // three voices for the clicks
    ui_.setRhythmParam(mc::chip::RP_DECAY, -0.5f);
    ui_.setRhythmParam(mc::chip::RP_PITCH, 12);
    ui_.setVolume(0.35f);
    for (auto& g : soloGain_) g = LIFE;
    glitch.clear();
    for (auto& k : appliedKnob_)
      for (auto& v : k) v = 0xFFFF;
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
      dialup_.restart();
      clock_.restart();
      applySounds();
      clock_.set(sim.settings);
      playStep(0);
    }
    applySounds();
    clock_.set(sim.settings);
    dialup_.setStepLength((clock_.length(0) + clock_.length(1)) / 2);
    touchSounds();
    bool anyOpen = false;
    for (int t = 0; t < TRACKS; ++t) anyOpen |= open_[t];
    if (sleepAsked_) sleepPhase_ = ASKED, sleepAsked_ = false;
    if (sleepPhase_ != AWAKE && anyOpen) sleepPhase_ = AWAKE;  // woken, or the cadence called off
    const bool holding = sleepPhase_ == ASKED || sleepPhase_ == CADENCE || sleepPhase_ == FINAL;
    for (int t = 0; t < TRACKS; ++t) {
      if (holding) continue;  // the cadence plays the apps out as they are
      if (open_[t]) life_[t] = life_[t] + FADE_IN > LIFE ? LIFE : life_[t] + FADE_IN;
      else life_[t] = life_[t] > fadeOut() ? life_[t] - fadeOut() : 0;
    }
    const int solo = solo_;
    for (int t = 0; t < TRACKS; ++t) {  // the others step aside in 0.2 s, and come back as fast
      const bool heard = solo < 0 || solo == t;
      soloGain_[t] = heard ? (soloGain_[t] + FADE_IN > LIFE ? LIFE : soloGain_[t] + FADE_IN) : (soloGain_[t] > FADE_IN ? soloGain_[t] - FADE_IN : 0);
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
        if (t == groove::OFFICE) foley_.render(tmp, k);
        else if (t == groove::NOISE) dialup_.render(tmp, k);
        else chip_[t].render(tmp, k);
        const groove::Track& tr = sim.tracks[t];
        const uint16_t pk = mc::mix::peak(tmp, k);
        if (pk > peaks[t]) peaks[t] = pk;
        const int32_t life = (life_[t] * life_[t]) >> 12;  // eased: a fade's tail is long and soft
        if (!tr.mute) mc::mix::add(bus + done, tmp, k, (((tr.level * life) >> 12) * soloGain_[t]) >> 12);
        if (t == groove::BASS) capture(tmp, k);
      }
      ui_.render(scratch_, k);
      dtmf_.add(scratch_, k, 0.22f);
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
  // The phone's line as a scope sees it: the bass chip's last SCOPE samples, one in SCOPE_EVERY,
  // -128..127, oldest first (a closed phone reads flat), for the dial tone's waveform.
  static constexpr int SCOPE = 256, SCOPE_EVERY = 8;
  void scope(int8_t out[SCOPE]) const {
    const uint32_t w = scopeAt_;
    for (int i = 0; i < SCOPE; ++i) out[i] = scope_[(w + uint32_t(i)) % SCOPE];
  }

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

  // Anything that plays, counted the same way.
  template <class I>
  struct Played {
    I& i;
    bool any = false;
    void noteOn(uint8_t n, uint8_t v) { i.noteOn(n, v), any = true; }
    void noteOff(uint8_t n) { i.noteOff(n); }
    void hit(uint8_t n, uint8_t v) { i.hit(n, v), any = true; }
    void allNotesOff() { i.allNotesOff(); }
  };

  enum SleepPhase : uint8_t { AWAKE = 0, ASKED, CADENCE, FINAL, ASLEEP };
  int32_t fadeOut() const { return sleepPhase_ == ASLEEP ? FADE_OUT * 4 : FADE_OUT; }  // after the cadence: 2 s

  void playStep(uint32_t step) {
    step_ = step;
    groove::Settings s = sim.settings;
    const int bar = int((step / 16) % groove::LOOP_BARS);
    if (step % 16 == 0) {  // the cadence moves on bar lines
      if (sleepPhase_ == ASKED) sleepPhase_ = CADENCE;
      else if (sleepPhase_ == CADENCE) sleepPhase_ = FINAL;
      else if (sleepPhase_ == FINAL) sleepPhase_ = ASLEEP, silenceAll();
    }
    if (sleepPhase_ == ASLEEP) return;
    if (sleepPhase_ == CADENCE) s.loop.bar[bar] = {4, groove::SEVENTH};
    if (sleepPhase_ == FINAL) {
      s.loop.bar[bar] = {0, groove::TRIAD};
      if (step % 16 != 0) return;  // the last chord rings out
      for (int t = 0; t < TRACKS; ++t) {
        const groove::Track& tr = sim.tracks[t];
        if (tr.mute || tr.level == 0 || closed(t)) continue;
        groove::Track last = tr;
        memset(last.pattern, 0, sizeof last.pattern);
        last.pattern[0] = t == groove::DRUMS ? uint8_t(groove::KICK | groove::ZAP) : (t == groove::NOISE ? 0 : 1);
        if (playOn(t, last, s, step)) ++hits_[t];
      }
      return;
    }
    for (int t = 0; t < TRACKS; ++t) {
      const groove::Track& tr = sim.tracks[t];
      if (tr.mute || tr.level == 0 || closed(t)) {
        if (!mutedSeen_[t]) chip_[t].allNotesOff(), mutedSeen_[t] = true;
        continue;
      }
      mutedSeen_[t] = false;
      if (playOn(t, tr, s, step)) ++hits_[t];
    }
  }

  // A step of track `t` on its instrument (a chip, the office's machines, or the modem's line); true if it played.
  bool playOn(int t, const groove::Track& tr, const groove::Settings& s, uint32_t step) {
    if (t == groove::OFFICE) {
      Played<Foley> out{foley_};
      groove::play(groove::OFFICE, tr, s, step, out);
      return out.any;
    }
    if (t == groove::NOISE) {
      Played<Dialup> out{dialup_};
      groove::play(groove::NOISE, tr, s, step, out);
      return out.any;
    }
    Counted out{chip_[t]};
    groove::play(groove::Role(t), tr, s, step, out);
    return out.any;
  }

  // Asleep: every app told closed (the shell's own minute is cleared by the shell), fading out.
  void silenceAll() {
    for (int t = 0; t < TRACKS; ++t) open_[t] = false;
  }

  // A track's sound, when it changed: its chip preset; then its knobs over it (the pitched roles:
  // cutoff, resonance, filter envelope, decay, each 128 as the preset has it, 0 and 255 half the
  // parameter's range below and above).
  void applySounds() {
    using namespace mc::chip;
    static const uint8_t KNOB_PARAM[groove::KNOBS] = {MP_CUTOFF, MP_RESONANCE, MP_FILTER_ENV, MP_DECAY};
    for (int t = 0; t < TRACKS; ++t) {
      const groove::Track& tr = sim.tracks[t];
      const uint8_t s = tr.sound % 3;
      if (t == groove::OFFICE) {  // the machines: PAPER, INK, the room
        if (s != applied_[t] || appliedKnob_[t][0] != tr.knob[0] || appliedKnob_[t][1] != tr.knob[1])
          applied_[t] = s, appliedKnob_[t][0] = tr.knob[0], appliedKnob_[t][1] = tr.knob[1], foley_.setMacros(tr.knob[0], tr.knob[1], s);
        continue;
      }
      if (t == groove::NOISE) {  // the modem: BAUD, ENCODING, the line
        if (s != applied_[t] || appliedKnob_[t][0] != tr.knob[0] || appliedKnob_[t][1] != tr.knob[1])
          applied_[t] = s, appliedKnob_[t][0] = tr.knob[0], appliedKnob_[t][1] = tr.knob[1], dialup_.setMacros(tr.knob[0], tr.knob[1], s);
        continue;
      }
      const uint8_t preset = groove::soundPreset(groove::Role(t), s);
      bool knobs = s != applied_[t];
      if (s != applied_[t]) {
        applied_[t] = s;
        if (t == groove::DRUMS) applyRhythmPreset(chip_[t], preset);
        else applyMelodyPreset(chip_[t], preset);
        if (t == groove::BASS) chip_[t].setMelodyParam(MP_GLIDE, 0.05f);  // what a slide glides by
      }
      if (t == groove::DRUMS) {  // the lab's coils: the kit's pitch (+-12 semitones) and decay (+-1)
        if (!knobs && appliedSlide_[0] == tr.slide[0] && appliedSlide_[1] == tr.slide[1]) continue;
        appliedSlide_[0] = tr.slide[0], appliedSlide_[1] = tr.slide[1];
        chip_[t].setRhythmParam(RP_PITCH, rhythmPresetValue(preset, RP_PITCH) + (tr.slide[0] - 128) * 12 / 128.0f);
        chip_[t].setRhythmParam(RP_DECAY, rhythmPresetValue(preset, RP_DECAY) + (tr.slide[1] - 128) / 128.0f);
        continue;
      }
      if (t == groove::ARPS) {  // the plane's THROTTLE and FLAPS (knobs 2 and 3 are the arp's, in the groove)
        if (knobs || appliedKnob_[t][0] != tr.knob[0] || appliedKnob_[t][1] != tr.knob[1]) {
          appliedKnob_[t][0] = tr.knob[0], appliedKnob_[t][1] = tr.knob[1];
          planeMacros(chip_[t], preset, s, tr.knob[0] / 255.0f, tr.knob[1] / 255.0f);
        }
        continue;
      }
      for (int k = 0; k < groove::KNOBS; ++k) knobs |= appliedKnob_[t][k] != tr.knob[k];
      if (t == groove::MELODY) knobs |= appliedLush_ != lush_ || (lush_ >= LUSH_MAX && appliedBpm_ != sim.settings.bpm);
      if (!knobs) continue;
      for (int k = 0; k < groove::KNOBS; ++k) {
        appliedKnob_[t][k] = tr.knob[k];
        const uint8_t param = KNOB_PARAM[k];
        const ParamRange& r = MELODY_RANGES[param];
        float v = melodyPresetValue(preset, param) + (tr.knob[k] - 128) / 128.0f * (r.hi - r.lo) * 0.5f;
        chip_[t].setMelodyParam(param, v);
      }
      if (t == groove::MELODY) lushOver(chip_[t], preset);
      if (t == groove::BASS && melodyPresetValue(preset, MP_FILTER) == FILTER_OFF) chip_[t].setMelodyParam(MP_FILTER, FILTER_LP);
    }
  }

  // The jets' planes (the ARPS track's sound) and their two macros, 0..1 each (0.5 as built):
  //   PROP    THROTTLE revs the engine (pulse width wobbling faster, deeper; longer notes),
  //           FLAPS down darken it (the cutoff falls)
  //   JET     THROTTLE spools up (each note sweeps up to an octave, faster), FLAPS whistle
  //           (resonance up, the cutoff down)
  //   ROCKET  THROTTLE burns (crushed, rougher), FLAPS swoop (glide between notes, vibrato)
  void planeMacros(mc::chip::Chip& c, uint8_t preset, uint8_t plane, float throttle, float flaps) {
    using namespace mc::chip;
    auto base = [&](uint8_t p) { return melodyPresetValue(preset, p); };
    switch (plane % 3) {
      case 0:
        c.setMelodyParam(MP_PWM_DEPTH, 0.05f + throttle * 0.3f);
        c.setMelodyParam(MP_PWM_RATE, 0.5f + throttle * 7.5f);
        c.setMelodyParam(MP_DECAY, base(MP_DECAY) + (throttle - 0.5f) * 20.0f);
        if (base(MP_FILTER) == FILTER_OFF) c.setMelodyParam(MP_FILTER, FILTER_LP);
        c.setMelodyParam(MP_CUTOFF, 0.95f - flaps * 0.7f);
        break;
      case 1:
        c.setMelodyParam(MP_SWEEP, throttle * 12.0f);
        c.setMelodyParam(MP_SWEEP_TIME, 24.0f - throttle * 18.0f);
        if (base(MP_FILTER) == FILTER_OFF) c.setMelodyParam(MP_FILTER, FILTER_LP);
        c.setMelodyParam(MP_RESONANCE, 0.1f + flaps * 0.75f);
        c.setMelodyParam(MP_CUTOFF, 0.9f - flaps * 0.5f);
        break;
      default:
        c.setMelodyParam(MP_CRUSH, throttle * 0.7f);
        c.setMelodyParam(MP_GLIDE, flaps * 0.25f);
        c.setMelodyParam(MP_VIB_DEPTH, base(MP_VIB_DEPTH) + flaps * 0.8f);
        break;
    }
  }

  // The lush form over the melody's preset (see setLush).
  void lushOver(mc::chip::Chip& c, uint8_t preset) {
    using namespace mc::chip;
    const uint8_t l = lush_;
    appliedLush_ = l, appliedBpm_ = sim.settings.bpm;
    c.setMelodyParam(MP_VIB_DEPTH, melodyPresetValue(preset, MP_VIB_DEPTH) + (l >= 1 ? 0.25f : 0.0f));
    c.setMelodyParam(MP_RELEASE, melodyPresetValue(preset, MP_RELEASE) + l * 6.0f);
    c.setMelodyParam(MP_PLAY_MODE, l >= 3 ? float(PLAY_ECHO) : (l >= 2 ? float(PLAY_UNISON) : melodyPresetValue(preset, MP_PLAY_MODE)));
    c.setMelodyParam(MP_DETUNE, l >= 2 ? 16.0f : melodyPresetValue(preset, MP_DETUNE));
    c.setMelodyParam(MP_PWM_DEPTH, l >= 3 ? 0.18f : melodyPresetValue(preset, MP_PWM_DEPTH));
    const int echo = int(60.0f * 60.0f / float(sim.settings.bpm ? sim.settings.bpm : 100) * 0.75f);  // a dotted eighth, in 60 Hz frames
    c.setMelodyParam(MP_ECHO_DELAY, float(echo < 1 ? 1 : (echo > 30 ? 30 : echo)));
  }

  void touchSounds() {
    for (;;) {
      const uint8_t t = uiTail_.load(std::memory_order_relaxed);
      if (t == uiHead_.load(std::memory_order_acquire)) return;
      const uint16_t e = uiQueue_[t];
      uiTail_.store(uint8_t((t + 1) % UI_QUEUE), std::memory_order_release);
      if ((e >> 12) == NOTE) {
        const int tr = (e >> 8) & 7;
        if (tr >= TRACKS) continue;
        if (open_[tr]) life_[tr] = LIFE;  // heard at once
        if (tr == groove::OFFICE) {  // a machine tried: its number
          foley_.hit(uint8_t(e & 3), 100);
          continue;
        }
        groove::Track one = sim.tracks[tr];
        memset(one.pattern, 0, sizeof one.pattern);
        one.pattern[step_ % 16] = uint8_t(e & 0xFF);
        if (tr == groove::NOISE) {
          Played<Dialup> out{dialup_};
          groove::play(groove::NOISE, one, sim.settings, step_, out);
          continue;
        }
        Counted out{chip_[tr]};
        groove::play(groove::Role(tr), one, sim.settings, step_, out);
        continue;
      }
      if ((e >> 12) == AT) {
        dialup_.command(uint8_t(e & 0xFF));
        continue;
      }
      if ((e >> 12) == DTMF) {
        dtmf_.press(char(e & 0xFF));
        continue;
      }
      ui_.setRhythmParam(mc::chip::RP_PITCH, 18 - (e & 0xFF) * 12 / 256.0f);  // higher up, brighter
      switch (e >> 12) {
        case DOWN: ui_.hit(42, 46); break;   // a click
        case UP: ui_.hit(42, 18); break;     // a tick
        case CRACK: ui_.hit(38, 60); break;  // a short crunch
        default: ui_.hit(42, 40); break;     // the glass mended
      }
    }
  }

  void capture(const int16_t* s, size_t n) {
    uint32_t w = scopeAt_;
    for (size_t i = 0; i < n; ++i) {
      if (++scopeSkip_ < SCOPE_EVERY) continue;
      scopeSkip_ = 0;
      scope_[w] = int8_t(s[i] >> 8);
      w = (w + 1) % SCOPE;
    }
    scopeAt_ = w;
  }

  void queue(uint16_t e) {
    const uint8_t h = uiHead_.load(std::memory_order_relaxed);
    const uint8_t next = uint8_t((h + 1) % UI_QUEUE);
    if (next == uiTail_.load(std::memory_order_acquire)) return;  // full: drop it
    uiQueue_[h] = e;
    uiHead_.store(next, std::memory_order_release);
  }

  static constexpr uint8_t UI_QUEUE = 16;
  mc::chip::Chip ui_;
  uint16_t uiQueue_[UI_QUEUE] = {};
  std::atomic<bool> sleepAsked_{false};
  volatile uint8_t sleepPhase_ = AWAKE;
  uint16_t appliedKnob_[TRACKS][groove::KNOBS];
  uint16_t appliedSlide_[groove::Track::SLIDES] = {0xFFFF, 0xFFFF};
  int32_t soloGain_[TRACKS];
  volatile int8_t solo_ = -1;
  volatile uint8_t lush_ = 0;
  uint8_t appliedLush_ = 0xFF;
  uint16_t appliedBpm_ = 0;
  Foley foley_{float(RATE)};
  Dialup dialup_{float(RATE)};
  Dtmf dtmf_{float(RATE)};
  std::atomic<uint8_t> uiHead_{0}, uiTail_{0};
  volatile bool open_[TRACKS];
  volatile int32_t life_[TRACKS];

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
  int8_t scope_[SCOPE] = {};
  volatile uint32_t scopeAt_ = 0;
  uint8_t scopeSkip_ = 0;
};

}  // namespace cellphone
