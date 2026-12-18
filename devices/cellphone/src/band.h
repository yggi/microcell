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
  // The antenna (a wire on GPIO27, read as captouch): a hand near it bends the pitch up like a
  // theremin's, 0 (no hand) .. 255 (touching) = 0 .. BEND_SEMIS semitones, gliding. It bends the
  // open app's track if that one plays notes (BASS CHORDS MELODY ARPS), else, and at home, all four.
  static constexpr float BEND_SEMIS = 12.0f;
  void setBend(uint8_t v) { bend_ = v; }
  float bendSemis() const { return bendNow_ * BEND_SEMIS / 255.0f; }
  static bool pitched(int t) { return t == groove::BASS || t == groove::CHORDS || t == groove::MELODY || t == groove::ARPS; }
  bool bends(int t) const {
    const int f = solo_;
    return pitched(t) && (f < 0 || !pitched(f) || f == t);
  }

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
    for (int t = 0; t < TRACKS; ++t) open_[t] = true, life_[t] = LIFE, soloGain_[t] = LIFE, callGain_[t] = LIFE;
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
      dialup_.restart();
      clock_.restart();
      applySounds();
      clock_.set(sim.settings);
      playStep(0);
    }
    applySounds();
    theremin();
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
    if (ringTail_ && call_ == NO_CALL) --ringTail_;
    for (int t = 0; t < TRACKS; ++t) {  // a dropped call: all but the drums out, in 16 ms
      const int32_t want = call_ == DROP && t != groove::DRUMS ? 0 : LIFE;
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
        mc::mix::add(bus + done, scratch_, k, 14);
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
    callStep(step);
    if (flashAsked_.exchange(false)) rollBase_ = step, rollEnd_ = step + 4;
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
      if (sleepPhase_ == AWAKE) call_ = RINGING, callStart_ = step, callEnd_ = step + 32, ringPreset(RING_PRESET);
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
  // The antenna's bend onto the instruments that play notes, each block (after applySounds, which
  // may have put a preset's bend range back).
  void theremin() {
    bendNow_ += (float(bend_) - bendNow_) * 0.25f;  // ~7 ms: the antenna's reading is smoothed already
    if (bendNow_ < 0.05f) bendNow_ = 0;
    const float semis = bendSemis();
    for (int t = 0; t < TRACKS; ++t) {
      if (!pitched(t)) continue;
      const float b = bends(t) ? semis : 0.0f;
      if (t == groove::BASS) keytone_.setBend(b);
      chip_[t].setMelodyParam(mc::chip::MP_BEND_RANGE, BEND_SEMIS);
      chip_[t].setMelodyParam(mc::chip::MP_BEND_STEPS, 0);
      chip_[t].bend(int16_t(b / BEND_SEMIS * 8191.0f));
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
      if (t == groove::BASS && s == 0) {  // the phone's own DTMF line: the DIALTONE pads' knobs
        bool k = s != applied_[t];
        for (int i = 0; i < groove::KNOBS; ++i) k |= appliedKnob_[t][i] != tr.knob[i];
        if (k) {
          applied_[t] = s;
          for (int i = 0; i < groove::KNOBS; ++i) appliedKnob_[t][i] = tr.knob[i];
          keytone_.setKnobs(tr.knob[0], tr.knob[1], tr.knob[2], tr.knob[3]);
          chip_[t].allNotesOff();
        }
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
  float lightNow_ = 255, perfLow_ = 0, perfBand_ = 0, bendNow_ = 0;
  volatile uint8_t bend_ = 0;
  uint16_t uiQueue_[UI_QUEUE] = {};
  std::atomic<bool> sleepAsked_{false};
  volatile uint8_t sleepPhase_ = AWAKE;
  uint16_t appliedKnob_[TRACKS][groove::KNOBS];
  uint16_t appliedSlide_[groove::Track::SLIDES] = {0xFFFF, 0xFFFF};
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
