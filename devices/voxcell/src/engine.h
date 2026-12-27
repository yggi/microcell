#pragma once
#include <cmath>
#include <cstddef>
#include <cstring>

#include <microcell/cells/voice.h>
#include <microcell/rt/meter.h>

#include "bench.h"
#include "grains.h"
#include "instrument.h"
#include "perc.h"
#include "voice_cells.h"

// vox-cell's sound: the instrument's twelve targets played by the bench's pad voices (at 24 kHz,
// upsampled once) into its reverb, with the births' grains and the breath's thump beside them (into
// the same upsampler and reverb, whose shimmer lifts the grains' tails an octave). Each voice glides to its target's level and pan; a voice is
// retuned when its target's pitch moves: another note (which the instrument gives it once faded),
// or a new key or scale.
// Beside them, the scan line's percussion (perc.h). Over the pads, the voice: voice/vox.cells, a cells instrument (yggi/cells) played by microcell's bytecode
// interpreter at the pads' 24 kHz, its three layers (body, sub, glass) pressed for each of the loudest `voiceNotes`
// targets. The macros (`macros`) reach every layer, each at its default as the sound was before they did:
//   bloom   the voice's body brighter and slower to swell (its knob); the pads' filters opened or closed
//   air     the reverb's length and wet
//   glow    the voice's glass louder and brighter (its knob, its share); the pads' saws spread; the reverb's
//           shimmer; the grains louder
//   weight  the voice's sub (its share of the mix, as vox.cells writes it); the pads tilted to their low notes
//   grit    the voice's body resonant (its knob) and driven into a soft clip; the pads' filters resonant
// Pure: the device's audio task and tools/play_session.cpp call it a block at a time.
namespace voxcell {

class Engine {
public:
  static constexpr size_t MAX_BLOCK = bench::Pad<instrument::VOICES>::MAX_BLOCK;

  // The five macros, each 0 to 1 (voice_cells::MACROS' order)
  struct Macros {
    float bloom = 0.4f, air = 0.6f, glow = 0.3f, weight = 0.5f, grit = 0.1f;
  };
  static constexpr int LAYERS = 3;
  static constexpr int MAX_NOTES = 8;  // the voice's notes at most (voiceNotes: 0 to this)

  // False (with `why`) where the voice can't be read: the pads play on without it.
  bool begin(const char** why = nullptr) {
    beginPads();
    return beginVoice(why);
  }

  void beginPads() {
    for (int v = 0; v < instrument::VOICES; ++v) {
      auto& pv = pad.voice[v];
      pv.setTimes(0.05f, 0.05f);  // the gate opens at once; the level does the shaping
      pv.setLevelNow(0);
      pv.start(50, 0, 0x9E3779B9u * static_cast<uint32_t>(v + 1));
      pitch[v] = -1;
      cutoff[v] = want[v] = res[v] = -1;
    }
    pad.count = instrument::VOICES;
    pad.reverb.decay = 0.9f, pad.reverb.mix = 0.5f;
  }

  // The voice's layers from its bytecode (the first time builds the interpreter's wave tables: seconds on the S3, so on
  // core 1 before the sound starts)
  bool beginVoice(const char** why) {
    if (!cells.begin(voice_cells::BYTECODE, sizeof(voice_cells::BYTECODE), voice_cells::LAYERS, LAYERS, bench::VRATE, why)) return false;
    for (int k = 0; k < KNOBS; ++k) cells.knob(k, KNOB_LAYER[k], KNOB_CELL[k]);
    voiceReady = true;
    macros(Macros{});
    return true;
  }

  // The latest targets: applied at the next block
  // (a target the voice plays fades from the pads: the voice is its sound, and a silent pad voice costs nothing)
  void set(const instrument::Target* t) {
    if (t != last) std::memcpy(last, t, sizeof(last));
    bool onVoice[instrument::VOICES] = {};
    if (voiceReady) {
      voice(t);
      for (const auto& sl : slot)
        if (sl.target >= 0) onVoice[sl.target] = true;
    }
    for (int v = 0; v < instrument::VOICES; ++v) {
      auto& pv = pad.voice[v];
      // a new note, or the same note in a new key or scale: retuned in place
      if (t[v].note >= 0 && t[v].pitch != pitch[v]) pv.setNote(t[v].pitch + bent, spread()), pitch[v] = t[v].pitch;
      lvl[v] = t[v].note >= 0 && !onVoice[v] ? t[v].level * GAIN : 0;
      pv.setLevel(lvl[v] * tilt(v), onVoice[v] ? PAD_HANDOVER : t[v].tau);
      tau[v] = onVoice[v] ? PAD_HANDOVER : t[v].tau;
      pv.setPan(t[v].pan);
      want[v] = t[v].cutoff;
      filter(v);
    }
  }

  // The macros: the voice's knobs from the next block, air on the reverb around the mood's
  // Every pitch bent by `semitones` (a pinch's elastic bend): the pads retuned, the voice's notes bent
  void bend(float semitones) {
    if (std::fabs(semitones - bent) < 0.01f) return;
    bent = semitones;
    for (int v = 0; v < instrument::VOICES; ++v)
      if (pitch[v] >= 0) pad.voice[v].setNote(pitch[v] + bent, spread());
    cells.bend(bent);
  }

  // (the knobs turned at the next block, one at a time: see turnKnobs)
  void macros(const Macros& m) {
    const bool respread = std::fabs(m.glow - macro.glow) > 0.004f, reweigh = std::fabs(m.weight - macro.weight) > 0.004f;
    macro = m;
    airReverb();
    cells.turn(0, macro.bloom), cells.turn(1, macro.grit), cells.turn(2, macro.glow);
    for (int v = 0; v < instrument::VOICES; ++v) {
      if (respread && pitch[v] >= 0) pad.voice[v].setNote(pitch[v] + bent, spread());
      if (reweigh && pitch[v] >= 0) pad.voice[v].setLevel(lvl[v] * tilt(v), tau[v]);
      filter(v);
    }
  }
  const Macros& macros() const { return macro; }

  // How many of the loudest targets the voice plays (0: the pads alone): its cost on the S3 grows with it
  void setVoiceNotes(int n) {
    voiceNotes = n < 0 ? 0 : n > MAX_NOTES ? MAX_NOTES : n;
    if (voiceReady) set(last);  // (pressed and let go from now, one at a time, not at the next targets: a held chord has none)
  }
  int notesOfVoice() const { return voiceNotes; }
  bool hasVoice() const { return voiceReady; }
  // The voice's notes sounding now (held keys)
  int voiceSounding() const {
    int k = 0;
    for (const auto& sl : slot) k += sl.target >= 0;
    return k;
  }

  // A mood's reverb
  void mood(const instrument::Mood& m) {
    moodNow = m;
    hasMood = true;
    airReverb();
  }

  // What a generation rang, from now (its grains each after their delay)
  void ring(const instrument::Events& e) {
    for (int g = 0; g < e.grains; ++g) {
      const auto& gr = e.grain[g];
      grain.add(gr.pitch, gr.level * GRAIN_GAIN * glowGain(), gr.pan, gr.kind, static_cast<uint32_t>(gr.delayMs) * static_cast<uint32_t>(bench::VRATE) / 1000u);
    }
    if (e.pulse > 0) grain.pulse.start(e.pulsePitch, e.pulse * PULSE_GAIN);
    for (int h = 0; h < e.hits; ++h) {
      if (thin && ++struck % (1u << thin) != 0) continue;  // thinned by the governor (shedStrikes)
      perc::Strike s = e.hit[h];
      s.level *= PERC_GAIN;
      drums.add(s);
      for (int k = 0; k < s.echoes; ++k)  // its echoes off the field's walls (room.h)
        drums.later(perc::echoOf(s, s.echo[k]), static_cast<uint32_t>(s.echo[k].delayMs) * static_cast<uint32_t>(bench::VRATE) / 1000u);
    }
  }

  // n frames (even, MAX_BLOCK at most) of interleaved stereo at 48 kHz: the pads, grains, drums and voice at
  // VRATE, upsampled, into the reverb; each part timed where a meter is given (useMeter), each skipped where off
  void render(float* out, size_t n) {
    using Scope = Meter::Scope;
    if (noteMore && noteWait == 0) {  // the next of the notes the voice waits to press or let go
      Scope s(meter_, sec.press);
      noteMore = false;
      set(last);
    }
    const size_t m = n / 2;
    float* half = pad.half;
    std::memset(half, 0, m * 2 * sizeof(float));
    if (on.pads) {
      Scope s(meter_, sec.pads);
      for (int v = 0; v < pad.count; ++v) pad.voice[v].render(half, m);
    }
    if (on.grains) {
      Scope s(meter_, sec.grains);
      grain.render(half, m);
      grain.pulse.render(half, m);
    }
    // the melody's level (prefs "melody"), glided over a few blocks: the pads and grains so far, the voice below
    melodyFrom = melodyTo;
    melodyTo += (std::fmin(1.0f, std::fmax(0.0f, melody)) - melodyTo) * 0.2f;
    if (melodyFrom != 1.0f || melodyTo != 1.0f) ramp(half, m, melodyFrom, melodyTo);
    if (on.perc) {
      Scope s(meter_, sec.perc);
      drums.render(half, m);
    }
    if (voiceReady && on.voice) renderVoice(half, m);
    {
      Scope s(meter_, sec.up);
      pad.up.process(half, out, m);
    }
    if (on.reverb) {
      Scope s(meter_, sec.reverb);
      pad.reverb.process(out, n);
    }
    if (noteWait > 0) --noteWait;  // (at the end: an event the loop's hand-off made this block counts as this block's)
  }

  // The melody's level, 0 to 1: the pads, the voice and the grains (not the drums), set from the loop
  volatile float melody = 1.0f;

  // The engine's parts, each on or off (the host's Parts: rt/parts.h); a part off costs nothing and sounds nothing
  struct On {
    volatile bool pads = true, grains = true, perc = true, voice = true, reverb = true;
  } on;

  // Its time, section by section, on `m` (made with the host's clock): pads, grains, perc, voice and its layers,
  // up (the upsampler), reverb. The meter outlives the engine; without one nothing is timed.
  using Meter = mc::rt::Meter<16>;
  void useMeter(Meter& m) {
    meter_ = &m;
    sec.press = m.add("notes"), sec.pads = m.add("pads"), sec.grains = m.add("grains"), sec.perc = m.add("perc"), sec.voice = m.add("voice"), sec.turn = m.add("v.turn", sec.voice);
    for (int l = 0; l < LAYERS; ++l) sec.layer[l] = m.add(LAYER_SECTIONS[l], sec.voice);
    sec.up = m.add("upsample"), sec.reverb = m.add("reverb");
    cells.clock = m.clock();
  }
  uint32_t presses() const { return cells.presses; }  // the voice's notes pressed so far
  // the voice's notes pressed and let go so far, and their time (microseconds, with a meter's clock)
  uint32_t releases() const { return cells.releases; }
  uint32_t pressUs() const { return cells.pressUs; }
  uint32_t releaseUs() const { return cells.releaseUs; }
  // The voice's tables its notes from MIDI lo to hi read, moved to fast memory (cells' Voice::warm); bytes moved
  size_t warmVoice(float lo, float hi, bool (*isFast)(const void*)) { return voiceReady ? cells.warm(lo, hi, isFast) : 0; }

  // ---- what a governor sheds (rt/governor.h), on the audio task: each true where it did something
  // The voice's notes capped below what you set (voiceNotes): down to `floor`, one at a time; back up again
  bool shedVoiceNote(bool shed, int floor) {
    if (shed) {
      const int now = effectiveNotes();
      if (now <= floor) return false;
      cap = now - 1;
      set(last);  // the note let go (from this block) back on the pads
      return true;
    }
    if (cap >= MAX_NOTES) return false;
    cap = cap + 1 >= voiceNotes ? MAX_NOTES : cap + 1;
    set(last);
    return true;
  }
  // The voice's tails (notes let go, ringing out beside the held ones): choked at once instead of TAILS more
  bool shedTails(bool shed) {
    if (shed == (tails == 0)) return false;
    tails = shed ? 0 : TAILS;
    return true;
  }
  // The drums thinned: every other strike dropped (shed twice: three of four)
  bool shedStrikes(bool shed) {
    if (shed ? thin >= 2 : thin == 0) return false;
    thin += shed ? 1 : -1;
    return true;
  }
  // The grains' pool made smaller by four (the grains past it fade out at once), down to `floor`; back up again
  bool shedGrains(bool shed, int floor) {
    const int now = grain.sizeLimit();
    if (shed ? now - 4 < floor : now >= GRAINS) return false;
    grain.setLimit(shed ? now - 4 : now + 4);
    return true;
  }
  int effectiveNotes() const { return cap < voiceNotes ? cap : voiceNotes; }

  static constexpr int GRAINS = 12;  // sounding at once: a generation's eight, and the last ones' tails
  bench::Pad<instrument::VOICES> pad;
  grains::Grains<GRAINS> grain;
  static constexpr int HITS = 12;  // struck bodies sounding at once (echoes among them)
  perc::Perc<HITS> drums;

  // The voice's share of each layer (vox.cells' mix: body .3, sub .5 * weight, glass .14) and its level beside the pads
  static constexpr float BODY = 0.3f, SUB = 0.5f, GLASS = 0.14f, VOICE_GAIN = 1.1f;
  static constexpr float VOICE_ON = 0.12f;   // a target's level from which the voice takes it
  static constexpr float VOICE_OFF = 0.04f;  // and under which it lets it go
  static constexpr float PAD_HANDOVER = 1.0f;  // seconds a pad voice fades by as the voice takes its note

private:
  static constexpr float GAIN = 0.35f;  // twelve full voices stay under the soft clip's knee
  struct Sections {
    int press = -1, pads = -1, grains = -1, perc = -1, voice = -1, turn = -1, layer[LAYERS] = {-1, -1, -1}, up = -1, reverb = -1;
  } sec;
  static constexpr const char* LAYER_SECTIONS[LAYERS] = {"v.body", "v.sub", "v.glass"};  // voice_cells::LAYERS' order
  Meter* meter_ = nullptr;  // (none: nothing timed)
  int cap = MAX_NOTES, tails = TAILS, thin = 0;
  // A press costs 1.5 to 3.7 ms on the S3 (cells' Synth::press: in double, from flash, about 100 allocations), a release
  // about 1.1 ms (about 50), more than a block's 1.33: eight at once (a chord, a new key, the voice let go of a chord)
  // stalled the sound 9 to 12 ms and broke it up. So one press each PRESS_GAP blocks (5 ms), a release each block; the
  // notes waiting meanwhile sound on the pads, or a block or two longer on the voice. A note's layers are pressed a
  // block apart (staged, cells/voice.h): its 2.2 ms (on the board, 2026-12-27, three layers) over three blocks, done
  // before the next press PRESS_GAP blocks on.
  static constexpr int PRESS_GAP = 4, RELEASE_GAP = 1;
  static_assert(PRESS_GAP >= LAYERS, "a staged note is whole before the next press");
  int noteWait = 0;
  bool noteMore = false;
  instrument::Target last[instrument::VOICES];  // the targets set last (a shed or given-back note sets them again)
  uint32_t struck = 0;
  struct Slot {
    int target = -1;  // the target it plays (-1: free)
    float pitch = 0;
  };

  // The macros' reach beyond the voice's knobs, each 1 (or 0) at its default
  float glowGain() const { return 0.4f + 2.0f * macro.glow; }                      // the glass's and grains' level
  float spread() const { return 0.25f + 2.5f * macro.glow; }                       // the pads' detune
  float drive() const { return macro.grit > 0.1f ? 7.0f * (macro.grit - 0.1f) / 0.9f : 0.0f; }  // the voice's clip
  // weight on the pads: the low notes louder and the high ones softer (C2 +, C6 -), even at its default
  float tilt(int v) const {
    if (pitch[v] < 0) return 1.0f;
    const float side = std::fmin(1.0f, std::fmax(-1.0f, (60.0f - pitch[v]) / 24.0f));
    return std::fmax(0.2f, 1.0f + 1.6f * (macro.weight - 0.5f) * side);
  }
  float bloomCut() const { return 0.5f * (macro.bloom - 0.4f); }                   // the pads' cutoff moved
  float resonance() const { return 0.2f + 0.45f * (macro.grit - 0.1f) / 0.9f; }    // the pads'
  // Pad v's filter at its target's cutoff, moved by bloom, resonant by grit (set where either moved)
  void filter(int v) {
    if (want[v] < 0) return;
    const float c = std::fmin(1.0f, std::fmax(0.0f, want[v] + bloomCut())), q = std::fmin(0.9f, std::fmax(0.0f, resonance()));
    if (std::fabs(c - cutoff[v]) > 0.005f || std::fabs(q - res[v]) > 0.01f) pad.voice[v].setFilter(c, q), cutoff[v] = c, res[v] = q;
  }

  void airReverb() {
    const float decay = hasMood ? moodNow.decay : 0.9f, wet = hasMood ? moodNow.wet : 0.5f;
    const float shimmer = (hasMood ? moodNow.shimmer : 0.0f) + 0.6f * (macro.glow - 0.3f);
    pad.reverb.shimmer = std::fmin(0.5f, std::fmax(0.0f, shimmer));
    const float a = macro.air - 0.5f;  // around the mood's own
    pad.reverb.decay = std::fmin(0.96f, std::fmax(0.7f, decay + 0.1f * a));
    pad.reverb.mix = std::fmin(0.85f, std::fmax(0.1f, wet * (1.0f + 1.2f * a)));
  }

  void letGo(int s) {
    Slot& sl = slot[s];
    if (sl.target < 0) return;
    cells.release(s);
    sl.target = -1;
  }

  void pressSlot(int s, int v, const instrument::Target& t) {
    Slot& sl = slot[s];
    sl.target = v, sl.pitch = t.pitch;
    const float lv = t.level * (hasMood ? moodNow.level : 1.0f);
    cells.press(s, t.pitch, lv * lv, true);  // (staged: a layer a block, so no block carries the whole note's press)
  }

  // The loudest targets on the voice: a slot keeps its target while it sounds at its pitch; a free slot takes the
  // loudest target left over VOICE_ON
  void voice(const instrument::Target* t) {
    bool taken[instrument::VOICES] = {};
    // (a mood without the pads, rain: nor the voice)
    const int notes = hasMood && moodNow.level < 0.05f ? 0 : effectiveNotes();
    // every slot let go of its note where it's no longer wanted (or past `notes`): one each block at most
    for (int s = 0; s < MAX_NOTES; ++s) {
      Slot& sl = slot[s];
      if (sl.target < 0) continue;
      const auto& tt = t[sl.target];
      if (s < notes && tt.note >= 0 && tt.level >= VOICE_OFF && tt.pitch == sl.pitch) taken[sl.target] = true;
      else if (noteWait > 0) taken[sl.target] = true, noteMore = true;  // (held a block or two longer: one event a block)
      else letGo(s), noteWait = RELEASE_GAP;
    }
    for (int s = 0; s < notes; ++s) {
      if (slot[s].target >= 0) continue;
      int best = -1;
      for (int v = 0; v < instrument::VOICES; ++v)
        if (!taken[v] && t[v].note >= 0 && t[v].level >= VOICE_ON && (best < 0 || t[v].level > t[best].level)) best = v;
      if (best < 0) break;
      if (noteWait > 0) {  // (one press each PRESS_GAP blocks: the rest wait on the pads, then render() comes back)
        noteMore = true;
        break;
      }
      taken[best] = true;
      pressSlot(s, best, t[best]);
      noteWait = PRESS_GAP;
    }
    // (tails beyond TAILS faded out quickly: a key's change moves every note at once, and each tail rings 5 s)
    cells.choke(static_cast<size_t>(notes + tails));
  }

  // m frames of the voice at VRATE, mono, onto both channels of `half`
  VOX_HOT void renderVoice(float* __restrict half, size_t m) {
    Meter::Scope timed(meter_, sec.voice);
    const float share[LAYERS] = {BODY, SUB * macro.weight, GLASS * glowGain()};
    for (int l = 0; l < LAYERS; ++l) cells.mix(l, share[l] * VOICE_GAIN);
    cells.render(sum, m);
    if (meter_) {
      for (int l = 0; l < LAYERS; ++l) meter_->record(sec.layer[l], cells.layerUs[l]);
      meter_->record(sec.turn, cells.turnUs);
    }
    const float d = drive();
    if (d > 0) {  // grit: a soft clip, x (1 + d) / (1 + d |x|), its quiet gain (1 + d)^0.2
      const float pre = 1.0f + d, post = std::pow(pre, -0.8f) / (1.0f + d / 7.0f);  // (and the body's resonance, louder, evened)
      for (size_t i = 0; i < m; ++i) sum[i] = post * pre * sum[i] / (1.0f + d * std::fabs(sum[i]));
    }
    if (melodyFrom != 1.0f || melodyTo != 1.0f) {
      const float step = (melodyTo - melodyFrom) / static_cast<float>(m);
      for (size_t i = 0; i < m; ++i) sum[i] *= melodyFrom + step * static_cast<float>(i);
    }
    for (size_t i = 0; i < m; ++i) half[2 * i] += sum[i], half[2 * i + 1] += sum[i];
  }
  float melodyFrom = 1.0f, melodyTo = 1.0f;
  // Stereo frames scaled from `a` to `b` across the block
  static void ramp(float* __restrict half, size_t m, float a, float b) {
    const float step = (b - a) / static_cast<float>(m);
    for (size_t i = 0; i < m; ++i) {
      const float g = a + step * static_cast<float>(i);
      half[2 * i] *= g, half[2 * i + 1] *= g;
    }
  }

  bool voiceReady = false, hasMood = false;
  int voiceNotes = 4;
  instrument::Mood moodNow{};
  Macros macro;
  float bent = 0;
  static constexpr int TAILS = 2;  // notes let go a layer keeps ringing beside its held ones
  static constexpr int KNOBS = 3;
  static constexpr int KNOB_LAYER[KNOBS] = {0, 0, 2};
  static constexpr const char* KNOB_CELL[KNOBS] = {"bloom", "grit", "glow"};
  // the voice: vox.cells' three layers, a note for each slot, bloom/grit/glow its knobs (lib microcell/cells/voice.h)
  mc::cells::Voice<LAYERS, MAX_NOTES, KNOBS, MAX_BLOCK / 2> cells;
  Slot slot[MAX_NOTES];
  float sum[MAX_BLOCK / 2];
  static constexpr float GRAIN_GAIN = 0.3f, PULSE_GAIN = 0.8f, PERC_GAIN = 0.5f;
  float pitch[instrument::VOICES] = {};
  float cutoff[instrument::VOICES] = {};
  float want[instrument::VOICES] = {};  // the targets' cutoffs, before bloom
  float res[instrument::VOICES] = {};
  float lvl[instrument::VOICES] = {}, tau[instrument::VOICES] = {};  // the pads' levels before weight's tilt
};

}  // namespace voxcell
