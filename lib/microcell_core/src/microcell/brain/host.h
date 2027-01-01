#pragma once
// The brain's controls (controls.h) read and set by number: what the configuration port's NRPN and
// SysEx reach (mc::ControlProtocol). A set sends what the surface's encoder for the same thing sends
// (the pages' apply*Encoder, pages/), through the same voices and gear, so a value set from cell-universe
// and one turned on the Launchkey sound alike. No program banks: recall and slots answer none.
#include <cstdio>
#include <microcell/cells/bridge.h>
#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/scales.h>
#include "controls.h"
#include "routes.h"
#include "touch.h"
#include "tracks.h"

namespace mc {
namespace brain {

// The lists the controls index are the firmware's own: same count, same order.
constexpr bool sameName(const char* a, const char* b) { return *a == *b && (*a == 0 || sameName(a + 1, b + 1)); }
constexpr bool namesMatch() {
  for (uint8_t r = 0; r < routes::ALL; ++r)
    if (!sameName(ROUTES[r].shortName, ROUTE_NAMES[r]) || !sameName(ROUTES[r].shortName, ALSO_NAMES[r + 1])) return false;
  for (uint8_t i = 0; i < 6; ++i)
    if (!sameName(Sequencer::DIV_NAMES[i], RATES[i])) return false;
  return true;
}
static_assert(sizeof(ROUTE_NAMES) / sizeof(ROUTE_NAMES[0]) == routes::ALL, "a route without its name");
static_assert(ROUTES_ABC == routes::COUNT && ROUTES_ABCD == routes::COUNT_WITH_D && ROUTES_ABCDE == routes::COUNT_WITH_CELLS && ROUTES_ABCDEF == routes::COUNT_WITH_CHIP, "route counts differ");
static_assert(sizeof(SCALES) / sizeof(SCALES[0]) == static_cast<size_t>(mc::ScaleType::Count), "scales differ");
static_assert(sizeof(QUANTIZE) / sizeof(QUANTIZE[0]) == static_cast<size_t>(mc::QuantizeMode::Count), "quantize modes differ");
static_assert(sizeof(RATES) / sizeof(RATES[0]) == 6, "rates differ");
static_assert(namesMatch(), "route or rate names differ from the firmware's");

class Host : public mc::ControlHost {
public:
  using ChangedFn = void (*)(void* ctx);

  Host(const mc::ControlTable& t, Outputs& o, Sequencer& s, mc::TransposeEngine& tr, mc::cells::Bridge& c)
      : table(t), out(o), seq(s), keys(tr), cells(c) {}

  // Called after every set, so the surface and the screen redraw what changed under them.
  void onChanged(ChangedFn fn, void* ctx) { changedFn = fn; changedCtx = ctx; }

  // A device with a touch surface: its settings, the block 0x050 (touch.h).
  void attachTouch(Touch* t, TouchShape* s) { touch = t, shape = s; }

  // While true, a set is the moment's (a scene's): the device's own memory of its tracks and keys is not written.
  void passing(bool on) { inPassing = on; }

  float get(uint16_t index) override {
    if (index >= table.size()) return 0;
    const uint16_t n = table.at(index).nrpn;
    if (n >= STRIP_NRPN_BASE && n < STRIP_NRPN_BASE + 8 * STRIP_NRPN_STRIDE) {
      const auto& s = out.l6.strip(static_cast<uint8_t>((n - STRIP_NRPN_BASE) / STRIP_NRPN_STRIDE));
      switch ((n - STRIP_NRPN_BASE) % STRIP_NRPN_STRIDE) {
        case SP_LEVEL: return s.level;
        case SP_PAN: return s.pan;
        case SP_MUTE: return s.muted;
        case SP_SOLO: return s.solo;
        case SP_AUX1: return s.aux1;
        case SP_AUX2: return s.aux2;
      }
      return 0;
    }
    if (isKnob(n)) return knobs[(n - TRACK_KNOB_NRPN_BASE) / TRACK_KNOB_NRPN_STRIDE][(n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE];
    if (isAlso(n)) return also[(n - TRACK_KNOB_NRPN_BASE) / TRACK_KNOB_NRPN_STRIDE];
    if (isLink(n)) return chain[(n - TRACK_KNOB_NRPN_BASE) / TRACK_KNOB_NRPN_STRIDE][(n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE - TRACK_CHAIN_AT];
    if (n >= TRACK_NRPN_BASE && n < TRACK_NRPN_BASE + Sequencer::NUM_TRACKS * TRACK_NRPN_STRIDE) {
      const Track& t = seq.track(static_cast<uint8_t>((n - TRACK_NRPN_BASE) / TRACK_NRPN_STRIDE));
      switch ((n - TRACK_NRPN_BASE) % TRACK_NRPN_STRIDE) {
        case TP_ROUTE: return t.bus;
        case TP_CHANNEL: return t.midiCh;
        case TP_PROGRAM: return t.program;
        case TP_BANK: return t.bank;
        case TP_VOLUME: return t.volume;
        case TP_PAN: return t.pan;
        case TP_REVERB: return t.reverb;
        case TP_CHORUS: return t.chorus;
        case TP_CUTOFF: return t.cutoff;
        case TP_RESONANCE: return t.resonance;
        case TP_ATTACK: return t.attack;
        case TP_DECAY: return t.decay;
        case TP_RELEASE: return t.release;
        case TP_MUTE: return t.muted;
        case TP_SOLO: return t.solo;
        case TP_TRANSPOSE_FOLLOW: return t.transposeFollow;
        case TP_SCALE_LOCK: return t.scaleLock;
        case TP_LENGTH: return t.length;
        case TP_RATE: return t.clockDivIdx;
        case TP_SWING: return t.swing;
        case TP_GLIDE: return t.glideOn ? t.glideTime : 0;
        case TP_VIB_RATE: return t.vibRate;
        case TP_VIB_DEPTH: return t.vibDepth;
        case TP_VIB_DELAY: return t.vibDelay;
        case TP_EXPRESSION: return t.expr;
        case TP_MACRO1: return t.macro1;
        case TP_MACRO2: return t.macro2;
        case TP_GATE: return t.defaultGate;
        case TP_PROB_BIAS: return t.probBias;
      }
      return 0;
    }
    if (touch && n >= N_TOUCH_OCTAVE && n < N_TOUCH_END) return touch->get(n);
    const auto& g = out.sam.globals();
    switch (n) {
      case N_BPM: return seq.bpm();
      case N_PLAY: return seq.isPlaying();
      case N_SWING: return seq.globalSwing();
      case N_RECORD: return seq.isRecording();
      case N_PANIC: return 0;
      case N_ROOT: return keys.rootNote;
      case N_SCALE: return static_cast<uint8_t>(keys.scale);
      case N_SCALE_LOCK: return keys.scaleLocked;
      case N_QUANTIZE: return static_cast<uint8_t>(keys.quantize);
      case N_BASS_SPLIT: return keys.bassFollowSplit;
      case N_SAM_VOLUME: return g.masterVol;
      case N_SAM_REV_TYPE: return g.reverbType;
      case N_SAM_REV_LEVEL: return g.reverbLevel;
      case N_SAM_REV_TIME: return g.reverbTime;
      case N_SAM_CHO_TYPE: return g.chorusType;
      case N_SAM_CHO_LEVEL: return g.chorusLevel;
      case N_SAM_CHO_DEPTH: return g.chorusDepth;
      case N_CIRCUIT_FILTER: return out.circuit.masterFilter();
      case N_CELLS_MUTE: return cells.loopPlayer().isMuted();
      case N_CELLS_TRANSPOSE: return cells.loopPlayer().isTransposeFollow();
      case N_L6_CHANNEL: return out.l6.ccMap().midiCh;
    }
    return 0;
  }

  void set(uint16_t index, float value) override {
    if (index >= table.size()) return;
    const mc::Control& c = table.at(index);
    if (value < c.lo) value = c.lo;
    if (value > c.hi) value = c.hi;
    const uint16_t n = c.nrpn;
    // the one signed control: a track's probability bias, -50..+50
    if (n >= TRACK_NRPN_BASE && n < TRACK_NRPN_BASE + Sequencer::NUM_TRACKS * TRACK_NRPN_STRIDE && (n - TRACK_NRPN_BASE) % TRACK_NRPN_STRIDE == TP_PROB_BIAS) {
      seq.track(static_cast<uint8_t>((n - TRACK_NRPN_BASE) / TRACK_NRPN_STRIDE)).probBias = static_cast<int8_t>(value < 0 ? value - 0.5f : value + 0.5f);
      if (changedFn) changedFn(changedCtx);
      return;
    }
    const uint8_t v = static_cast<uint8_t>(value + 0.5f);
    const bool on = v != 0;
    if (n >= STRIP_NRPN_BASE && n < STRIP_NRPN_BASE + 8 * STRIP_NRPN_STRIDE) setStrip(static_cast<uint8_t>((n - STRIP_NRPN_BASE) / STRIP_NRPN_STRIDE), (n - STRIP_NRPN_BASE) % STRIP_NRPN_STRIDE, v);
    else if (isAlso(n)) setAlso(static_cast<uint8_t>((n - TRACK_KNOB_NRPN_BASE) / TRACK_KNOB_NRPN_STRIDE), v);
    else if (isLink(n)) chain[(n - TRACK_KNOB_NRPN_BASE) / TRACK_KNOB_NRPN_STRIDE][(n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE - TRACK_CHAIN_AT] = v;
    else if (isKnob(n)) setKnob(static_cast<uint8_t>((n - TRACK_KNOB_NRPN_BASE) / TRACK_KNOB_NRPN_STRIDE), (n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE, v);
    else if (n >= TRACK_NRPN_BASE && n < TRACK_NRPN_BASE + Sequencer::NUM_TRACKS * TRACK_NRPN_STRIDE) setTrack(static_cast<uint8_t>((n - TRACK_NRPN_BASE) / TRACK_NRPN_STRIDE), (n - TRACK_NRPN_BASE) % TRACK_NRPN_STRIDE, v);
    else if (touch && n >= N_TOUCH_OCTAVE && n < N_TOUCH_END) touch->set(n, v);
    else {
      auto& sam = out.sam;
      switch (n) {
        case N_BPM: seq.setBpm(v); break;
        case N_PLAY: if (on != seq.isPlaying()) { if (on) seq.start(); else seq.stop(); } break;
        case N_SWING: seq.setGlobalSwing(v); break;
        case N_RECORD: if (on != seq.isRecording()) seq.toggleRecord(); break;
        case N_PANIC: if (on) { if (touch) touch->release(); cells.loopPlayer().flushActiveNotes(); seq.panic(); } break;
        case N_ROOT: keys.rootNote = v; keepKeys(); break;
        case N_SCALE: keys.scale = static_cast<mc::ScaleType>(v); keepKeys(); break;
        case N_SCALE_LOCK: keys.scaleLocked = on; keepKeys(); break;
        case N_QUANTIZE: keys.quantize = static_cast<mc::QuantizeMode>(v); keepKeys(); break;
        case N_BASS_SPLIT: keys.bassFollowSplit = on; keepKeys(); break;
        case N_SAM_VOLUME: sam.setMasterVolume(v); break;
        case N_SAM_REV_TYPE: sam.setReverbType(v); break;
        case N_SAM_REV_LEVEL: sam.setReverbLevel(v); break;
        case N_SAM_REV_TIME: sam.setReverbTime(v); break;
        case N_SAM_CHO_TYPE: sam.setChorusType(v); break;
        case N_SAM_CHO_LEVEL: sam.setChorusLevel(v); break;
        case N_SAM_CHO_DEPTH: sam.setChorusDepth(v); break;
        case N_CIRCUIT_FILTER: out.circuit.setMasterFilter(v); break;
        case N_CELLS_MUTE: cells.loopPlayer().setMuted(on); break;
        case N_CELLS_TRANSPOSE: cells.loopPlayer().setTransposeFollow(on); break;
        case N_L6_CHANNEL: out.l6.ccMap().midiCh = v; out.l6.saveMap(); break;
        default: return;
      }
    }
    if (changedFn) changedFn(changedCtx);
  }

  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }

  void versionBytes(uint8_t b[4]) override {
    int v[3] = {0, 0, 0};
    sscanf(table.device().version, "%d.%d.%d", &v[0], &v[1], &v[2]);
    for (int k = 0; k < 3; ++k) b[k] = static_cast<uint8_t>(v[k] & 0x7F);
    b[3] = 0;
  }

  // Knob `k` of track `t` as its instrument has it, once built (sent nowhere: it is where the instrument already is).
  void knobHeard(uint8_t t, uint8_t k, uint8_t v) {
    if (t >= Sequencer::NUM_TRACKS || k >= TRACK_KNOBS || knobs[t][k] == v) return;
    knobs[t][k] = v;
    if (changedFn) changedFn(changedCtx);
  }

  // The slot of the processor at link `k` of track `t`'s chain, 0 for none (the device runs them: MC_BRAIN_CHAIN_ROWS)
  uint8_t link(uint8_t t, uint8_t k) const { return t < Sequencer::NUM_TRACKS && k < TRACK_CHAIN ? chain[t][k] : 0; }

  // Track `t`'s also: the route + 1 it is doubled onto, 0 for none (MC_BRAIN_ALSO_ROWS).
  uint8_t alsoOf(uint8_t t) const { return t < Sequencer::NUM_TRACKS ? also[t] : 0; }
  void setAlso(uint8_t t, uint8_t v) {
    if (t >= Sequencer::NUM_TRACKS || v == also[t]) return;
    seq.withLock([&]() { seq.flushTrackNotes(t); also[t] = v; layAlso(); });
  }

private:
  bool inPassing = false;
  void keepTracks() {
    if (!inPassing) seq.saveTrackConfigs();
  }
  void keepKeys() {
    if (!inPassing) keys.save();
  }
  uint8_t chain[Sequencer::NUM_TRACKS][TRACK_CHAIN] = {};
  uint8_t also[Sequencer::NUM_TRACKS] = {};
  // Every track's also laid on the voices again: its route and channel also reach the ports of the route it names.
  void layAlso() {
    auto& voices = out.voices;
    voices.clearAlso();
    for (uint8_t i = 0; i < Sequencer::NUM_TRACKS; ++i) {
      const Track& t = seq.track(i);
      if (also[i] && also[i] - 1u < voices.routeTotal()) voices.addAlso(t.bus, t.midiCh, voices.route(also[i] - 1).ports & ~voices.route(t.bus).ports);
    }
  }
  static bool isAlso(uint16_t n) {
    return n >= TRACK_KNOB_NRPN_BASE && n < TRACK_KNOB_NRPN_BASE + Sequencer::NUM_TRACKS * TRACK_KNOB_NRPN_STRIDE &&
           (n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE == TRACK_ALSO_AT;
  }
  static bool isLink(uint16_t n) {
    if (n < TRACK_KNOB_NRPN_BASE || n >= TRACK_KNOB_NRPN_BASE + Sequencer::NUM_TRACKS * TRACK_KNOB_NRPN_STRIDE) return false;
    const uint16_t at = (n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE;
    return at >= TRACK_CHAIN_AT && at < TRACK_CHAIN_AT + TRACK_CHAIN;
  }
  uint8_t knobs[Sequencer::NUM_TRACKS][TRACK_KNOBS] = {{64, 64, 64, 64, 64, 64, 64, 64}, {64, 64, 64, 64, 64, 64, 64, 64},
                                                       {64, 64, 64, 64, 64, 64, 64, 64}, {64, 64, 64, 64, 64, 64, 64, 64},
                                                       {64, 64, 64, 64, 64, 64, 64, 64}, {64, 64, 64, 64, 64, 64, 64, 64},
                                                       {64, 64, 64, 64, 64, 64, 64, 64}, {64, 64, 64, 64, 64, 64, 64, 64}};
  static bool isKnob(uint16_t n) {
    return n >= TRACK_KNOB_NRPN_BASE && n < TRACK_KNOB_NRPN_BASE + Sequencer::NUM_TRACKS * TRACK_KNOB_NRPN_STRIDE &&
           (n - TRACK_KNOB_NRPN_BASE) % TRACK_KNOB_NRPN_STRIDE < TRACK_KNOBS;
  }
  // A track's knob, kept, and turned where it plays on the device's own engines (CC 70 + k there; other gear reads
  // those CCs as its own sound controllers, so nothing goes to it)
  void setKnob(uint8_t i, uint8_t k, uint8_t v) {
    knobs[i][k] = v;
    const Track& t = seq.track(i);
    if (t.bus == routes::Cells) out.voices.cc(t.bus, t.midiCh, static_cast<uint8_t>(CC_KNOB + k), v);
  }

  // As the Sound, Tone, Mixer and Track config encoders do it.
  void setTrack(uint8_t i, uint8_t p, uint8_t v) {
    Track& t = seq.track(i);
    auto& voices = out.voices;
    switch (p) {
      case TP_ROUTE:
        if (v != t.bus) { seq.withLock([&]() { seq.flushTrackNotes(i); t.bus = v; nameTracks(seq); layAlso(); }); keepTracks(); }
        break;
      case TP_CHANNEL:
        if (v != t.midiCh) { seq.withLock([&]() { seq.flushTrackNotes(i); t.midiCh = v; nameTracks(seq); layAlso(); }); keepTracks(); }
        break;
      case TP_PROGRAM: t.program = v; voices.program(t.bus, t.midiCh, t.bank, t.program); keepTracks(); break;
      case TP_BANK: t.bank = v; voices.program(t.bus, t.midiCh, t.bank, t.program); keepTracks(); break;
      case TP_VOLUME: t.volume = v; if (!seq.isTrackEffectivelyMuted(i)) voices.cc(t.bus, t.midiCh, 7, t.volume); break;
      case TP_PAN: t.pan = v; voices.cc(t.bus, t.midiCh, 10, t.pan); break;
      case TP_REVERB: t.reverb = v; voices.cc(t.bus, t.midiCh, 91, t.reverb); break;
      case TP_CHORUS: t.chorus = v; voices.cc(t.bus, t.midiCh, 93, t.chorus); break;
      case TP_CUTOFF: t.cutoff = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::Cutoff, v); break;
      case TP_RESONANCE: t.resonance = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::Resonance, v); break;
      case TP_ATTACK: t.attack = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::Attack, v); break;
      case TP_DECAY: t.decay = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::Decay, v); break;
      case TP_RELEASE: t.release = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::Release, v); break;
      case TP_MUTE: t.muted = v != 0; seq.syncTrackMutes(); break;
      case TP_SOLO: t.solo = v != 0; seq.syncTrackMutes(); break;
      case TP_TRANSPOSE_FOLLOW: t.transposeFollow = v != 0; keepTracks(); break;
      case TP_SCALE_LOCK: t.scaleLock = v != 0; keepTracks(); break;
      case TP_LENGTH: t.length = v; break;
      case TP_RATE: t.clockDivIdx = v; break;
      case TP_SWING: t.swing = v; break;
      // as the Tone bank's encoders: glide 0 is portamento off
      case TP_GLIDE: t.glideTime = v; t.glideOn = v > 0; voices.glide(t.bus, t.midiCh, t.glideOn, t.glideTime); break;
      case TP_VIB_RATE: t.vibRate = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::VibRate, v); break;
      case TP_VIB_DEPTH: t.vibDepth = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::VibDepth, v); break;
      case TP_VIB_DELAY: t.vibDelay = v; voices.tone(t.bus, t.midiCh, mc::voice::Tone::VibDelay, v); break;
      case TP_EXPRESSION: t.expr = v; voices.cc(t.bus, t.midiCh, 11, v); break;
      // an external track's macros, CC 80 and 81 (the Sound bank's encoders 5 and 6 on Ext)
      case TP_MACRO1: t.macro1 = v; sendMacro(t, 80, v); break;
      case TP_MACRO2: t.macro2 = v; sendMacro(t, 81, v); break;
      case TP_GATE: t.defaultGate = v; break;
    }
  }

  // A macro goes to external gear alone: on the SAM2695, CC 80 and 81 choose the reverb's and the
  // chorus's type, so a set's macros would replace the types it just set.
  void sendMacro(const Track& t, uint8_t cc, uint8_t v) {
    if (t.bus == routes::Sam) return;
    out.voices.cc(t.bus == routes::SamAndExt ? static_cast<uint8_t>(routes::Ext) : t.bus, t.midiCh, cc, v);
  }

  // As the L6max mixer's encoders and pads do it.
  void setStrip(uint8_t i, uint8_t p, uint8_t v) {
    auto& l6 = out.l6;
    if (shape) shape->setChannel(i);  // the channel used last
    switch (p) {
      case SP_LEVEL: l6.setLevel(i, v); break;
      case SP_PAN: l6.setPan(i, v); break;
      case SP_MUTE: if ((v != 0) != l6.strip(i).muted) l6.toggleMute(i); break;
      case SP_SOLO: if ((v != 0) != l6.strip(i).solo) l6.toggleSolo(i); break;
      case SP_AUX1: l6.setAux1(i, v); break;
      case SP_AUX2: l6.setAux2(i, v); break;
    }
  }

  const mc::ControlTable& table;
  Outputs& out;
  Sequencer& seq;
  mc::TransposeEngine& keys;
  mc::cells::Bridge& cells;
  Touch* touch = nullptr;
  TouchShape* shape = nullptr;
  ChangedFn changedFn = nullptr;
  void* changedCtx = nullptr;
};

}  // namespace brain
}  // namespace mc
