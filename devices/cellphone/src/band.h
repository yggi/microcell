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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <microcell/chip/chip.h>
#include <microcell/chip/macro.h>
#include <microcell/chip/presets.h>
#include <microcell/groove/sim.h>
#include <microcell/groove/tracks.h>
#include <microcell/mix/sum.h>

#include "dialup.h"
#include "foley.h"
#include "glitch.h"
#include "line.h"
#include "sounds.h"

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

  // The lab's parts broken (a bit a part: KICK SNARE HAT ZAP): each fires at random.
  void setBroken(uint8_t mask) { broken_ = mask & 0x0F; }
  uint8_t broken() const { return broken_; }
  // The dancer's form (0 plain .. 3 the lushest): the melody's chip grows vibrato, a longer
  // release, unison, then echo and pulse-width motion. From the dance's combo.
  static constexpr uint8_t LUSH_MAX = 3;
  void setLush(uint8_t level) { lush_ = level > LUSH_MAX ? LUSH_MAX : level; }
  uint8_t lush() const { return lush_; }
  // An app's screen open: it plays in front, the others step into the background (a third as
  // loud, still playing), so a change to it is clearly heard; -1: home and the rest, the whole mix.
  static constexpr int32_t BACKGROUND = LIFE * 3 / 10;
  void focus(int t) { solo_ = int8_t(t >= 0 && t < TRACKS ? t : -1); }
  int focused() const { return solo_; }

  // The incoming call (docs/cell-phone.md): asked for, the phone rings from the next bar for two
  // bars, a ringtone in the key; picked up, the next bars play differently, live, and the groove
  // comes back on a bar's one:
  //   ANSWER   a fill: the caller talks (a muted lead mumbling the chord's tones), the drums roll
  //            into the one
  //   DROP     a break: everything but the drums cuts out until the bar after next
  //   SPEAKER  speakerphone: the mix through a narrow telephone band that opens back up, a build-up
  //   MAILBOX  the answering machine: a beep, then the beat before repeats in halving slices
  // Not picked up, the ringtone rings out as its own two bars. All of it pattern-level (steps
  // replayed, levels, one filter on the mix): no audio is recorded.
  enum Call : uint8_t { NO_CALL = 0, RINGING, ANSWER, DROP, SPEAKER, MAILBOX };
  // Ringing, the phone is heard over everything: the band ducks to a quarter, the ring loud.
  static constexpr int32_t RING_DUCK = LIFE / 4, RING_GAIN = 40, TALK_GAIN = 14;
  void ring() { ringAsked_ = true; }
  void pickUp(Call how) {
    if (how >= ANSWER && how <= MAILBOX) pickAsked_ = how;
  }
  Call call() const { return Call(call_); }
  bool callPending() const { return ringAsked_ || call_ != NO_CALL; }
  // How far the ringing or the pick-up's bars have run, 0..255.
  uint8_t callProgress() const {
    const uint32_t len = callEnd_ > callStart_ ? callEnd_ - callStart_ : 1, at = step_ > callStart_ ? step_ - callStart_ : 0;
    return uint8_t(at >= len ? 255 : at * 255 / len);
  }

  // Performance effects on the whole mix, from the shell: the light (0 dark .. 255 bright: the
  // master filter's cutoff, a resonant low-pass from 200 Hz up, open when bright), a flash (a roll:
  // the step playing now repeated for a beat), and the LCD's contrast wheel (0 washed out .. 2 as built .. 4 hard: a
  // low-pass for the low ones, drive into a soft clip for the high ones).
  void setLight(uint8_t v) { light_ = v; }
  void flash() { flashAsked_ = true; }
  void setContrast(uint8_t c) { contrast_ = c > 4 ? 4 : c; }
  bool rolling() const { return step_ < rollEnd_; }
  // The antenna (a wire on GPIO27, read as captouch): how near a hand is, 0 (none) .. 255
  // (touching), gliding. Each app has its own effect (sounds.h: its track's antenna macro, or its
  // own synth's knobs pushed); at home the whole band bends, a theremin's octave at most.
  void setAntenna(uint8_t v) { antenna_ = v; }
  float antennaNow() const { return antennaNow_ / 255.0f; }
  // A track's antenna macro, or nullptr: the open app's own; at home, every pitched track's bend.
  const mc::chip::Macro* antennaMacro(int t) const {
    const int f = solo_;
    if (f < 0) return sounds::pitched(t) ? &sounds::HOME_ANTENNA : nullptr;
    if (t != f) return nullptr;
    const sounds::Sound& snd = sounds::soundOf(t, sim.tracks[t].sound);
    return snd.antenna.name ? &snd.antenna : nullptr;
  }
  // The open app's screen broken, how far its cracks are open (0..255): its own voice breaks up too.
  void setCrackVoice(uint8_t v) { crackVoice_ = v; }
  // How far the shell's macro `slot` (sounds::Slot) of track t is turned now, 0..1 (tests).
  float macroAmount(int t, int slot) const { return patch_[t].amount(slot); }
  float macroOffset(int t, uint8_t target) const { return patch_[t].offset(target); }

  // Every app closed, at once (the start screen).
  void silence() {
    for (int t = 0; t < TRACKS; ++t) open_[t] = false, life_[t] = 0;
  }
  Band() {
    for (int t = 0; t < TRACKS; ++t) open_[t] = true, life_[t] = LIFE, soloGain_[t] = LIFE, callGain_[t] = LIFE;
  }

  void begin() {
    for (int t = 0; t < TRACKS; ++t) {
      chip_[t].reset();
      chip_[t].setMelodyVoices(groove::ROLE_VOICES[t] < 1 ? 1 : groove::ROLE_VOICES[t]);
      chip_[t].setVolume(0.6f);
      applied_[t] = 0xFF;
      mutedSeen_[t] = false;
      patch_[t].touch();
      for (int& v : ownApplied_[t]) v = -1;
    }
    ui_.reset();
    mc::chip::applyRhythmPreset(ui_, 0);  // the NES kit's hat, short and bright: a click
    ui_.setMelodyVoices(1);  // three voices for the clicks
    ui_.setRhythmParam(mc::chip::RP_DECAY, -0.5f);
    ui_.setRhythmParam(mc::chip::RP_PITCH, 12);
    ui_.setVolume(0.35f);
    ring_.reset();
    ring_.setMelodyVoices(2);
    ring_.setVolume(0.5f);
    ringPreset(RING_PRESET);
    for (auto& g : soloGain_) g = LIFE;
    for (auto& g : callGain_) g = LIFE;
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
      for (auto& pt : patch_) pt.touch();
      dialup_.restart();
      clock_.restart();
      applySounds();
      clock_.set(sim.settings);
      playStep(0);
    }
    applySounds();
    macros();
    clock_.set(sim.settings);
    dialup_.setStepLength((clock_.length(0) + clock_.length(1)) / 2);
    touchSounds();
    for (int t = 0; t < TRACKS; ++t) {
      if (open_[t]) life_[t] = life_[t] + FADE_IN > LIFE ? LIFE : life_[t] + FADE_IN;
      else life_[t] = life_[t] > fadeOut() ? life_[t] - fadeOut() : 0;
    }
    const int solo = solo_;
    if (ringTail_ && call_ == NO_CALL) --ringTail_;
    for (int t = 0; t < TRACKS; ++t) {  // a dropped call: all but the drums out, in 16 ms; ringing, all ducked
      const int32_t want = call_ == DROP && t != groove::DRUMS ? 0 : (call_ == RINGING ? RING_DUCK : LIFE);
      int32_t& g = callGain_[t];
      g = g < want ? (g + LIFE / 8 > want ? want : g + LIFE / 8) : (g - LIFE / 8 < want ? want : g - LIFE / 8);
    }
    for (int t = 0; t < TRACKS; ++t) {  // the others step back in 0.2 s, and forward as fast
      const int32_t want = solo < 0 || solo == t ? LIFE : BACKGROUND;
      int32_t& g = soloGain_[t];
      g = g < want ? (g + FADE_IN > want ? want : g + FADE_IN) : (g - FADE_IN < want ? want : g - FADE_IN);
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
        else if (t == groove::BASS && tr0Sound() == 0) keytone_.render(tmp, k);
        else chip_[t].render(tmp, k);
        const groove::Track& tr = sim.tracks[t];
        const uint16_t pk = mc::mix::peak(tmp, k);
        if (pk > peaks[t]) peaks[t] = pk;
        const int32_t life = (life_[t] * life_[t]) >> 12;  // eased: a fade's tail is long and soft
        if (!tr.mute) mc::mix::add(bus + done, tmp, k, (((((tr.level * life) >> 12) * soloGain_[t]) >> 12) * callGain_[t]) >> 12);
        if (t == groove::BASS) capture(tmp, k);
      }
      if (call_ != NO_CALL || ringTail_) {  // the ringtone, the caller, the beep
        ring_.render(scratch_, k);
        mc::mix::add(bus + done, scratch_, k, call_ == RINGING ? RING_GAIN : TALK_GAIN);
      }
      ui_.render(scratch_, k);
      dtmf_.add(scratch_, k, 0.22f);
      mc::mix::add(bus + done, scratch_, k, 40);
      done += k;
      if (clock_.advance(k)) playStep(clock_.step());
    }
    mc::mix::finish(bus, out, n, 64);
    if (call_ == SPEAKER) speaker(out, n);
    else speakerLow_ = speakerBand_ = 0;
    perform(out, n);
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

  int32_t fadeOut() const { return FADE_OUT; }

  void playStep(uint32_t step) {
    step_ = step;
    const groove::Settings& s = sim.settings;
    callStep(step);
    if (flashAsked_.exchange(false)) rollBase_ = step, rollEnd_ = step + 4;
    for (int t = 0; t < TRACKS; ++t) {
      const groove::Track& tr = sim.tracks[t];
      if (tr.mute || tr.level == 0 || closed(t)) {
        if (!mutedSeen_[t]) chip_[t].allNotesOff(), mutedSeen_[t] = true;
        continue;
      }
      mutedSeen_[t] = false;
      const uint32_t at = playedStep(step);
      if (t == groove::DRUMS && call_ == ANSWER && step + 8 >= callEnd_) {  // the fill: a snare roll into the one
        groove::Track fill = tr;
        uint8_t& v = fill.pattern[at % 16];
        const uint32_t r = step + 8 - callEnd_;
        v = uint8_t((v & 0xF0) | groove::SNARE | (r % 4 == 0 ? groove::KICK : 0) | (r == 7 ? groove::ZAP : 0));
        if (playOn(t, fill, s, at)) ++hits_[t];
        continue;
      }
      if (playOn(t, tr, s, at)) ++hits_[t];
    }
  }

  // The call, a step: the ring asked for starts on a bar's one, a pick-up takes the next step;
  // the ringtone, the caller's mumble and the beep on their own chip.
  static constexpr uint8_t RING_PRESET = 11, TALK_PRESET = 8;  // the 1-bit beeper; the Game Boy wave, gliding
  void ringPreset(uint8_t preset) {
    ring_.allNotesOff();
    mc::chip::applyMelodyPreset(ring_, preset);
    if (preset == TALK_PRESET) ring_.setMelodyParam(mc::chip::MP_GLIDE, 0.06f), ring_.setMelodyParam(mc::chip::MP_VIB_DEPTH, 0.4f);
  }
  void callStep(uint32_t step) {
    const groove::Settings& s = sim.settings;
    const groove::Chord chord = s.loop.bar[(step / 16) % groove::LOOP_BARS];
    uint8_t ns[4];
    const int n = groove::chordNotes(s, chord, 5, ns);
    if (ringAsked_ && call_ == NO_CALL && step % 16 == 0) {
      ringAsked_ = false;
      call_ = RINGING, callStart_ = step, callEnd_ = step + 32, ringPreset(RING_PRESET);
    }
    const uint8_t how = pickAsked_.exchange(NO_CALL);
    if (how != NO_CALL && call_ == RINGING) {
      call_ = how, callStart_ = step;
      callEnd_ = how == MAILBOX ? step + 16 : (step / 16 + 2) * 16;
      ringPreset(how == ANSWER ? TALK_PRESET : RING_PRESET);
      if (how == MAILBOX) ring_.noteOn(93, 100);  // the beep
      ringTail_ = 0;
    }
    if (call_ == NO_CALL) return;
    if (step >= callEnd_) {  // rung out, or the groove back on the one
      call_ = NO_CALL, ringTail_ = 200;
      ring_.allNotesOff();
      return;
    }
    const uint32_t r = step - callStart_, p = r % 16;
    rngCall_ = rngCall_ * 1664525u + 1013904223u;
    switch (call_) {
      case RINGING:  // ring-ring: a trill of the chord's third and fifth, twice a bar
        if (p < 6 || (p >= 8 && p < 14)) ring_.allNotesOff(), ring_.noteOn(uint8_t(ns[1 + (r & 1)] + 12), 90);
        else ring_.allNotesOff();
        break;
      case ANSWER:  // the caller mumbles the chord's tones, in bursts
        if ((rngCall_ >> 24) % 8 < 5) ring_.noteOn(uint8_t(ns[(rngCall_ >> 16) % uint32_t(n)] + ((rngCall_ >> 12) % 3 == 0 ? 12 : 0)), 80);
        else ring_.allNotesOff();
        break;
      case MAILBOX:
        if (r == 2) ring_.allNotesOff();
        break;
      default: break;
    }
  }
  // The step the patterns play: the answering machine replays the beat before the pick-up, a beat
  // twice, then halves twice, then a sixteenth four times.
  uint32_t playedStep(uint32_t step) const {
    if (step >= rollBase_ && step < rollEnd_) return rollBase_;
    if (call_ != MAILBOX || step < callStart_) return step;
    const uint32_t r = step - callStart_, base = callStart_ - callStart_ % 4 - (callStart_ >= 4 ? 4 : 0);
    return r < 8 ? base + r % 4 : (r < 12 ? base + r % 2 : base);
  }
  // The light's master filter and the contrast wheel on the mix: one low-pass at the lower of their
  // cutoffs, then the wheel's drive.
  void perform(int16_t* out, size_t n) {
    lightNow_ += (float(light_) - lightNow_) * 0.15f;
    static const float CONTRAST_HZ[5] = {1100.0f, 2800.0f, 0, 0, 0}, DRIVE[5] = {1.0f, 1.0f, 1.0f, 1.7f, 3.0f};
    float fc = lightNow_ < 250.0f ? 200.0f * std::exp2(lightNow_ * 4.9f / 255.0f) : 0.0f;  // 200 Hz .. 6 kHz (the filter stays stable), open past it
    const float c = CONTRAST_HZ[contrast_];
    if (c > 0 && (fc <= 0 || c < fc)) fc = c;
    const float drive = DRIVE[contrast_];
    if (fc <= 0 && drive <= 1.0f) {
      perfLow_ = perfBand_ = 0;
      return;
    }
    const float f = fc > 0 ? 2.0f * std::sin(3.14159265f * fc / float(RATE)) : 0, q = 0.55f;  // a little resonance: it sings as it sweeps
    for (size_t i = 0; i < n; ++i) {
      float y = out[i];
      if (fc > 0) {
        perfLow_ += f * perfBand_;
        perfBand_ += f * (y - perfLow_ - q * perfBand_);
        y = perfLow_;
      }
      if (drive > 1.0f) y = y * drive / (1.0f + std::fabs(y * drive) / 32768.0f);
      y = y > 32767.0f ? 32767.0f : (y < -32768.0f ? -32768.0f : y);
      out[i] = int16_t(y);
    }
  }
  // Speakerphone: a narrow band round 1 kHz, opening up and up to the full mix over the call.
  void speaker(int16_t* out, size_t n) {
    const float open = callProgress() / 255.0f, wet = 1.0f - open * open;
    const float fc = 700.0f + 2500.0f * open, f = 2.0f * std::sin(3.14159265f * fc / float(RATE)), q = 0.3f;
    for (size_t i = 0; i < n; ++i) {
      const float x = out[i];
      speakerLow_ += f * speakerBand_;
      const float high = x - speakerLow_ - q * speakerBand_;
      speakerBand_ += f * high;
      float y = x * (1.0f - wet) + speakerBand_ * 0.45f * wet;
      y = y > 32767.0f ? 32767.0f : (y < -32768.0f ? -32768.0f : y);
      out[i] = int16_t(y);
    }
  }

  // A step of track `t` on its instrument (a chip, the office's machines, or the modem's line); true if it played.
  bool playOn(int t, const groove::Track& tr, const groove::Settings& s, uint32_t step) {
    if (t == groove::OFFICE) {
      Played<Foley> out{foley_};
      groove::play(groove::OFFICE, tr, s, step, out);
      return out.any;
    }
    if (t == groove::BASS && tr.sound % 3 == 0) {  // the phone's own line: its digit's DTMF pair
      const uint8_t v = tr.pattern[step % 16] & 0x3F;
      if (v) keytone_.key(char('0' + v % 10));
      Played<Keytone> out{keytone_};
      groove::play(groove::BASS, tr, s, step, out);
      return out.any;
    }
    if (t == groove::NOISE) {
      Played<Dialup> out{dialup_};
      groove::play(groove::NOISE, tr, s, step, out);
      return out.any;
    }
    Counted out{chip_[t]};
    if (t == groove::DRUMS && broken_) {  // a broken part fires when it likes, not when its wheel says
      groove::Track b = tr;
      uint8_t& v = b.pattern[step % 16];
      for (int i = 0; i < groove::KNOBS; ++i)
        if (broken_ >> i & 1) {
          rng_ = rng_ * 1664525u + 1013904223u;
          v = uint8_t((rng_ >> 24) % 5 < 2 ? v | (1 << i) : v & ~(1 << i));
        }
      groove::play(groove::DRUMS, b, s, step, out);
      return out.any;
    }
    groove::play(groove::Role(t), tr, s, step, out);
    return out.any;
  }

  // The phone's own DTMF line: the DIALTONE pads' knobs, when they changed. (The chips' sounds and
  // the other own synths follow their tracks in macros(), every block.)
  void applySounds() {
    const groove::Track& tr = sim.tracks[groove::BASS];
    const uint8_t s = tr.sound % 3;
    bool k = s != applied_[groove::BASS];
    for (int i = 0; i < groove::KNOBS; ++i) k |= appliedKnob_[groove::BASS][i] != tr.knob[i];
    if (!k) return;
    if (s == 0 && applied_[groove::BASS] != 0) chip_[groove::BASS].allNotesOff();  // over to the line
    applied_[groove::BASS] = s;
    for (int i = 0; i < groove::KNOBS; ++i) appliedKnob_[groove::BASS][i] = tr.knob[i];
    keytone_.setKnobs(tr.knob[0], tr.knob[1], tr.knob[2], tr.knob[3]);
  }

  // Track t's patch: its sound's preset and macros on their slots, their amounts from the track's
  // knobs, the coils, the antenna and the cracks. Written to the chip when something changed.
  void patchFor(int t) {
    using namespace mc::chip;
    const groove::Track& tr = sim.tracks[t];
    const sounds::Sound& snd = sounds::soundOf(t, tr.sound);
    Patch& p = patch_[t];
    p.setPreset(&snd.preset, t == groove::DRUMS);
    for (int k = 0; k < groove::KNOBS; ++k) {
      p.setMacro(sounds::KNOB0 + k, snd.knob[k].name ? &snd.knob[k] : nullptr);
      p.setAmount(sounds::KNOB0 + k, tr.knob[k] / 255.0f);
    }
    for (int k = 0; k < groove::Track::SLIDES; ++k) {
      p.setMacro(sounds::SLIDE0 + k, snd.slide[k].name ? &snd.slide[k] : nullptr);
      p.setAmount(sounds::SLIDE0 + k, tr.slide[k] / 255.0f);
    }
    p.setMacro(sounds::ANTENNA, antennaMacro(t));
    p.setAmount(sounds::ANTENNA, antennaNow_ / 255.0f);
    const bool cracked = solo_ == t && crackNow_ > 0;
    p.setMacro(sounds::CRACK, cracked && snd.crack.name ? &snd.crack : nullptr);
    p.setAmount(sounds::CRACK, crackNow_ / 255.0f);
    const bool lush = t == groove::MELODY && (appliedLush_ != lush_ || (lush_ >= LUSH_MAX && appliedBpm_ != sim.settings.bpm));
    if (lush) p.touch();
    if (p.apply(chip_[t]) && t == groove::MELODY) lushOver(chip_[t]);
  }

  // The performance macros, each block: the antenna and the cracks glide, then every chip's patch
  // follows them; the own synths take theirs as knobs (the phone's line its bend).
  void macros() {
    antennaNow_ += (float(antenna_) - antennaNow_) * 0.25f;  // ~7 ms: the antenna's reading is smoothed already
    if (antennaNow_ < 0.05f) antennaNow_ = 0;
    crackNow_ += (float(crackVoice_) - crackNow_) * 0.1f;
    if (crackNow_ < 0.5f) crackNow_ = 0;
    for (int t = 0; t < TRACKS; ++t)
      if (t != groove::NOISE && t != groove::OFFICE) patchFor(t);
    keytone_.setBend(patch_[groove::BASS].offset(mc::chip::T_BEND));
    ownSynth(groove::NOISE), ownSynth(groove::OFFICE);
  }
  // The modem's line and the office's machines: their knobs, pushed by the antenna and the cracks
  // while their screen is open.
  void ownSynth(int t) {
    const groove::Track& tr = sim.tracks[t];
    const sounds::App& app = sounds::APPS[t];
    const bool open = solo_ == t;
    int k[2];
    for (int i = 0; i < 2; ++i) {
      int v = tr.knob[i];
      if (open) v += int(app.antennaKnob[i] * antennaNow_ / 255.0f + app.crackKnob[i] * crackNow_ / 255.0f);
      k[i] = v < 0 ? 0 : (v > 255 ? 255 : v);
    }
    const uint8_t s = tr.sound % 3;
    if (s == ownApplied_[t][2] && k[0] == ownApplied_[t][0] && k[1] == ownApplied_[t][1]) return;
    ownApplied_[t][0] = k[0], ownApplied_[t][1] = k[1], ownApplied_[t][2] = s;
    if (t == groove::NOISE) dialup_.setMacros(uint8_t(k[0]), uint8_t(k[1]), s);
    else foley_.setMacros(uint8_t(k[0]), uint8_t(k[1]), s);
  }

  // The lush form over the melody's preset (see setLush).
  // Over the patch, after every write of it.
  void lushOver(mc::chip::Chip& c) {
    using namespace mc::chip;
    const uint8_t l = lush_;
    appliedLush_ = l, appliedBpm_ = sim.settings.bpm;
    if (!l) return;
    c.setMelodyParam(MP_VIB_DEPTH, c.melodyParam(MP_VIB_DEPTH) + 0.25f);
    c.setMelodyParam(MP_RELEASE, c.melodyParam(MP_RELEASE) + l * 6.0f);
    if (l >= 2) c.setMelodyParam(MP_PLAY_MODE, l >= 3 ? float(PLAY_ECHO) : float(PLAY_UNISON)), c.setMelodyParam(MP_DETUNE, 16.0f);
    if (l >= 3) c.setMelodyParam(MP_PWM_DEPTH, 0.18f);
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
        if (tr == groove::DRUMS)  // the parts keep their drums
          for (int i = 0; i < groove::KNOBS; ++i) one.pattern[i] = uint8_t(sim.tracks[tr].pattern[i] & 0xF0);
        one.pattern[step_ % 16] = uint8_t(tr == groove::DRUMS ? (one.pattern[step_ % 16] & 0xF0) | (e & 0x0F) : e & 0xFF);
        if (tr == groove::NOISE) {
          Played<Dialup> out{dialup_};
          groove::play(groove::NOISE, one, sim.settings, step_, out);
          continue;
        }
        if (tr == groove::BASS && tr0Sound() == 0) {
          if (e & 0x3F) keytone_.key(char('0' + (e & 0x3F) % 10));
          Played<Keytone> out{keytone_};
          groove::play(groove::BASS, one, sim.settings, step_, out);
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
  mc::chip::Chip ui_, ring_;
  volatile uint8_t call_ = NO_CALL;
  std::atomic<bool> ringAsked_{false};
  std::atomic<uint8_t> pickAsked_{NO_CALL};
  volatile uint32_t callStart_ = 0, callEnd_ = 0;
  uint32_t rngCall_ = 0xCA11;
  int ringTail_ = 0;
  int32_t callGain_[TRACKS];
  float speakerLow_ = 0, speakerBand_ = 0;
  volatile uint8_t light_ = 255, contrast_ = 2;
  std::atomic<bool> flashAsked_{false};
  volatile uint32_t rollBase_ = 0, rollEnd_ = 0;
  float lightNow_ = 255, perfLow_ = 0, perfBand_ = 0, antennaNow_ = 0, crackNow_ = 0;
  volatile uint8_t antenna_ = 0, crackVoice_ = 0;
  mc::chip::Patch patch_[TRACKS];
  int ownApplied_[TRACKS][3] = {};
  uint16_t uiQueue_[UI_QUEUE] = {};
  uint16_t appliedKnob_[TRACKS][groove::KNOBS];
  int32_t soloGain_[TRACKS];
  volatile int8_t solo_ = -1;
  volatile uint8_t lush_ = 0, broken_ = 0;
  uint32_t rng_ = 0x5EED;
  uint8_t appliedLush_ = 0xFF;
  uint16_t appliedBpm_ = 0;
  Foley foley_{float(RATE)};
  Dialup dialup_{float(RATE)};
  Keytone keytone_{float(RATE)};
  uint8_t tr0Sound() const { return uint8_t(sim.tracks[groove::BASS].sound % 3); }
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
