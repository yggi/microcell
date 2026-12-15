#pragma once
// The modem's line: a dial-up modem as the telephone line carried it, synthesised, not a chip.
// The NOISE track plays through it. Its game is a data session:
//
//   ATDT  dial: the dial tone, the number in DTMF, the ringback, then the whole handshake
//   ATA   answer: the handshake alone (the answer tone first)
//   +++   escape: the data stops, the carrier stays (a drone); again: ATO, back online
//   ATH   hang up: the relay's click, then nothing until the next dial or answer
//   ATZ   reset: the modem retrains (the training hiss, then online)
//
// The handshake in the order a V.34/V.90 call made it, squeezed into sixteen sixteenths: the
// answer tone (2100 Hz, its amplitude wobbling at 15 Hz, its phase reversing), the V.8 menus in
// V.21 FSK, line probing (a comb of tones 150 Hz apart: the "bong"), the ranging tones, the
// training hiss in three bursts, and the hiss settling into data.
//
// Online, the data is random bits sent at the BAUD knob's symbol rate in the ENCODING knob's
// modulation, so the noise is never static: FSK warbles between two tones (Bell 103), PSK jumps
// a 1200 Hz carrier's phase (V.22), QAM moves a 1800 Hz carrier's phase and amplitude (V.32),
// PCM is band-limited hiss with a grain (V.90); the knob blends neighbours. The track's steps are
// the packets: a burst (1) or a long one (2) over a quiet carrier. The LINE (the track's sound)
// is CLEAN, TUNED (the carriers follow the chord's notes the groove sends) or STATIC (crackle
// and mains hum). Everything goes through the telephone band (300 to 3400 Hz). Pure.
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "line.h"

namespace cellphone {

class Dialup {
public:
  enum State : uint8_t { HUNG_UP = 0, DIALING, HANDSHAKE, ONLINE, ESCAPED };
  enum Command : uint8_t { ATDT = 0, ATA, ESCAPE, ATH, ATZ, COMMANDS };
  enum Line : uint8_t { CLEAN = 0, TUNED, STATIC };
  static constexpr int ENCODINGS = 4;  // FSK PSK QAM PCM
  static constexpr int BAUD_COUNT = 8;
  static constexpr const char* NUMBER = "5550199";  // the BBS
  static constexpr int DIAL_STEPS = 13, HANDSHAKE_STEPS = 16, TRAIN_FROM = 6;

  static const char* commandName(int c) {
    static const char* const N[COMMANDS] = {"ATDT", "ATA", "+++", "ATH", "ATZ"};
    return c >= 0 && c < COMMANDS ? N[c] : "";
  }
  static const char* encodingName(int e) {
    static const char* const N[ENCODINGS] = {"FSK", "PSK", "QAM", "PCM"};
    return N[e < 0 ? 0 : (e >= ENCODINGS ? ENCODINGS - 1 : e)];
  }
  static uint16_t baudOf(uint8_t knob) {
    static const uint16_t B[BAUD_COUNT] = {75, 110, 300, 600, 1200, 2400, 3200, 8000};
    return B[knob * BAUD_COUNT / 256];
  }
  static int encodingOf(uint8_t knob) { return knob * ENCODINGS / 256; }

  explicit Dialup(float rate = 32000.0f) : rate_(rate) {
    if (!sineReady()) {
      for (int i = 0; i < SINE; ++i) sine()[i] = std::sin(6.2831853f * i / SINE);
      sineReady() = true;
    }
    stepLen_ = uint32_t(rate * 0.15f);
    lineFilters();
  }

  void setMacros(uint8_t baud, uint8_t encoding, uint8_t line) {
    baud_ = baudOf(baud);
    enc_ = encoding * float(ENCODINGS - 1) / 255.0f;
    line_ = uint8_t(line % 3);
  }
  // The groove's sixteenth, in samples (the scripts are timed in steps).
  void setStepLength(uint32_t samples) { stepLen_ = samples ? samples : 1; }

  // A command typed (from the audio core).
  void command(uint8_t c) {
    switch (c) {
      case ATDT: state_ = DIALING, t_ = 0; break;
      case ATA: state_ = HANDSHAKE, t_ = 0; break;
      case ATZ: state_ = HANDSHAKE, t_ = uint32_t(TRAIN_FROM) * stepLen_; break;
      case ATH:
        if (state_ != HUNG_UP) click_ = 1.0f;
        state_ = HUNG_UP;
        break;
      case ESCAPE:
        if (state_ == ONLINE) state_ = ESCAPED;
        else if (state_ == ESCAPED) state_ = ONLINE;
        break;
      default: break;
    }
  }
  // A SIM loaded: the line is up.
  void restart() { state_ = ONLINE, t_ = 0, env_ = 0, hold_ = 0; }

  uint8_t state() const { return state_; }
  // Where a script is, in steps (dialing: from the dial tone; handshake: from the answer tone).
  int scriptStep() const { return int(t_ / (stepLen_ ? stepLen_ : 1)); }
  // Symbols sent so far (the terminal scrolls with them) and the packet's loudness 0..255.
  uint32_t symbols() const { return symbols_; }
  uint8_t sending() const { return uint8_t(env_ > 1 ? 255 : env_ * 255); }

  // The groove's calls (an Out for groove::play): a step's packet, a burst or a long one; the
  // note is the chord's, heard on the TUNED line.
  void noteOn(uint8_t note, uint8_t vel) {
    if (state_ != ONLINE && state_ != ESCAPED) return;
    env_ = 1.0f;
    hold_ = vel >= 60 ? stepLen_ * 2 : stepLen_ / 3;
    tuned_ = 440.0f * std::exp2((note - 69) / 12.0f);
    while (tuned_ < 700) tuned_ *= 2;
    while (tuned_ > 1600) tuned_ *= 0.5f;
  }
  void noteOff(uint8_t) {}
  void hit(uint8_t, uint8_t) {}
  void allNotesOff() { hold_ = 0; }

  // `n` samples, written (not added).
  void render(int16_t* out, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      float s = 0;
      switch (state_) {
        case DIALING: s = dialing(); break;
        case HANDSHAKE: s = handshake(); break;
        case ONLINE: s = online(true); break;
        case ESCAPED: s = online(false); break;
        default: break;
      }
      if (line_ == STATIC && state_ != HUNG_UP) {  // mains hum and crackle on a bad line
        humPh_ += inc(50.0f);
        s += 0.06f * sin(humPh_) + 0.03f * sin(humPh_ * 3);
        if ((rand() & 0x3FF) == 0) crackle_ = 0.6f;
        s += crackle_ * noise(), crackle_ *= 0.93f;
      }
      if (click_ > 0.001f) s += click_ * (click_ > 0.9f ? 1.0f : -0.5f), click_ *= 0.86f;  // the relay
      // the telephone band: 300 Hz high-pass, 3400 Hz low-pass
      lp_ += lpK_ * (s - lp_);
      hp_ += hpK_ * (lp_ - hp_);
      float v = (lp_ - hp_) * 0.62f;
      v = v > 1 ? 1 : (v < -1 ? -1 : v);
      out[i] = int16_t(v * 30000.0f);
      ++t_;
    }
  }

private:
  static constexpr int SINE = 1024;
  static float* sine() {
    static float t[SINE];
    return t;
  }
  static bool& sineReady() {
    static bool r = false;
    return r;
  }
  static float sin(uint32_t ph) { return sine()[ph >> 22]; }
  uint32_t inc(float hz) const { return uint32_t(hz / rate_ * 4294967296.0f); }
  uint32_t rand() { return rng_ ^= rng_ << 13, rng_ ^= rng_ >> 17, rng_ ^= rng_ << 5; }
  float noise() { return int32_t(rand()) / 2147483648.0f; }
  void lineFilters() {
    lpK_ = 1.0f - std::exp(-6.2831853f * 3400.0f / rate_);
    hpK_ = 1.0f - std::exp(-6.2831853f * 300.0f / rate_);
  }
  float two(float a, float b) {
    ph1_ += inc(a), ph2_ += inc(b);
    return 0.5f * (sin(ph1_) + sin(ph2_));
  }

  // The dial tone (350 + 440 Hz), seven DTMF digits, a ring (440 + 480 Hz), then the handshake.
  float dialing() {
    const uint32_t step = t_ / stepLen_, in = t_ % stepLen_;
    if (step >= DIAL_STEPS) {
      state_ = HANDSHAKE, t_ = 0;
      return 0;
    }
    if (step < 2) return 0.7f * two(350, 440);
    if (step < 9) {
      float lo, hi;
      if (in > stepLen_ * 6 / 10 || !dtmfTones(NUMBER[step - 2], lo, hi)) return 0;
      return 0.8f * two(lo, hi);
    }
    if (step < 10) return 0;
    return step < 12 ? 0.6f * two(440, 480) : 0;
  }

  // The handshake, step by step (see the top).
  float handshake() {
    const uint32_t step = t_ / stepLen_, in = t_ % stepLen_;
    if (step >= HANDSHAKE_STEPS) {
      state_ = ONLINE;
      return 0;
    }
    const float frac = float(in) / float(stepLen_);
    if (step < 2) {  // ANSam: 2100 Hz, 15 Hz AM, phase reversed every half step
      ph1_ += inc(2100), ph2_ += inc(15);
      const float rev = ((t_ / (stepLen_ / 2)) & 1) ? -1.0f : 1.0f;
      return rev * sin(ph1_) * (0.8f + 0.2f * sin(ph2_));
    }
    if (step < 3) {  // V.8 CM/JM: V.21 at 300 baud, the caller low, the answerer high
      symbol(300);
      const float centre = frac < 0.5f ? 1080.0f : 1750.0f;
      ph1_ += inc(centre + ((bits_ & 1) ? -100.0f : 100.0f));
      return 0.7f * sin(ph1_);
    }
    if (step < 5) {  // line probing: tones every 150 Hz but 900 1200 1800 2400, the "bong"
      ph1_ += inc(150);
      float s = 0;
      for (uint32_t k = 1; k <= 25; ++k)
        if (k != 6 && k != 8 && k != 12 && k != 16) s += sin(ph1_ * k);
      return s * 0.09f * (1.0f - 0.5f * frac);
    }
    if (step < 6) {  // the ranging tones: bing, bong
      ph1_ += inc(frac < 0.5f ? 1200.0f : 2400.0f);
      return 0.6f * sin(ph1_);
    }
    if (step < 12) {  // training: scrambled hiss in three bursts, a QAM carrier under it
      const float k = float(step - 6) + frac;  // 0..6
      const float bump = 0.35f + 0.65f * std::fabs(std::sin(3.14159f * k / 2));
      return bump * (0.55f * noise() + 0.45f * qam(2400, 1800));
    }
    // settling: the hiss pulsing, quieter, into data
    const bool gap = (in * 8 / stepLen_) % 4 == 3;
    return gap ? 0.1f * noise() : 0.5f * noise() + 0.2f * qam(2400, 1800);
  }

  // Online: random data at the baud rate in the encoding (`data` false: escaped, the carrier
  // alone), shaped by the packets.
  float online(bool data) {
    if (hold_) --hold_;
    else env_ *= 0.9993f;
    const float level = 0.14f + 0.86f * env_;
    swellPh_ += inc(0.7f);
    const float swell = 0.88f + 0.12f * sin(swellPh_);
    if (!data) {  // the carrier alone, steady, pulsed by the packets
      const int e = int(enc_ + 0.5f);
      const float hz = line_ == TUNED ? tuned_ : (e == 0 ? 1270.0f : (e == 1 ? 1200.0f : 1800.0f));
      ph1_ += inc(hz);
      return 0.55f * level * sin(ph1_);
    }
    symbol(baud_);
    const int e = int(enc_);
    const float f = enc_ - float(e);
    float s = gen(e);
    if (f > 0.02f && e + 1 < ENCODINGS) s = s * (1 - f) + gen(e + 1) * f;
    return s * level * swell;
  }

  // A new symbol when its time came: fresh random bits.
  void symbol(uint32_t baud) {
    symPh_ += inc(float(baud));
    if (symPh_ >= lastSym_) {
      lastSym_ = symPh_;
      return;
    }
    lastSym_ = symPh_;
    bits_ = rand();
    ++symbols_;
    quad_ = (quad_ + (bits_ >> 3)) & 3;
    iT_ = float(int(bits_ >> 8 & 3) * 2 - 3), qT_ = float(int(bits_ >> 10 & 3) * 2 - 3);
    grain_ = 0.4f + 0.6f * float(bits_ >> 16 & 0xFF) / 255.0f;
  }

  float carrier(float hz) const { return line_ == TUNED ? tuned_ * hz / 1200.0f : hz; }

  float gen(int e) {
    switch (e) {
      case 0: {  // FSK, Bell 103: mark 1270, space 1070
        phF_ += inc(carrier((bits_ & 1) ? 1270.0f : 1070.0f));
        return 0.7f * sin(phF_);
      }
      case 1:  // PSK, V.22: 1200 Hz, its phase in quarter turns
        phP_ += inc(carrier(1200));
        return 0.7f * sin(phP_ + (uint32_t(quad_) << 30));
      case 2: return qam(baud_, carrier(1800));  // V.32
      default:  // PCM, V.90: hiss with a grain
        grainS_ += 0.02f * (grain_ - grainS_);
        return 1.1f * noise() * grainS_;
    }
  }

  // QAM: the carrier's I and Q move to each symbol's point, smoothed over about a quarter of it.
  float qam(uint32_t baud, float hz) {
    float k = 4.0f * float(baud) / rate_;
    k = k > 0.5f ? 0.5f : k;
    iS_ += k * (iT_ - iS_), qS_ += k * (qT_ - qS_);
    phQ_ += inc(hz);
    return 0.24f * (iS_ * sin(phQ_ + 0x40000000u) + qS_ * sin(phQ_));
  }

  float rate_;
  uint32_t stepLen_, t_ = 0, hold_ = 0, symbols_ = 0;
  volatile uint8_t state_ = ONLINE;
  uint8_t line_ = CLEAN, quad_ = 0;
  uint16_t baud_ = 1200;
  float enc_ = 2, env_ = 0, tuned_ = 1200, click_ = 0, crackle_ = 0;
  uint32_t ph1_ = 0, ph2_ = 0, phF_ = 0, phP_ = 0, phQ_ = 0, humPh_ = 0, swellPh_ = 0, symPh_ = 0, lastSym_ = 0;
  uint32_t bits_ = 0, rng_ = 0x1234567u;
  float iT_ = 1, qT_ = 1, iS_ = 0, qS_ = 0, grain_ = 1, grainS_ = 1;
  float lp_ = 0, hp_ = 0, lpK_ = 0, hpK_ = 0;
};

}  // namespace cellphone
