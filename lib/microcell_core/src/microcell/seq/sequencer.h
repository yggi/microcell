#pragma once
#include <Arduino.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "../clock.h"
#include "../gear/gm.h"
#include "../log.h"
#include "../mix/solo.h"
#include "../scales.h"
#include "../storage.h"
#include "../voice/voices.h"
#include "euclid.h"

// ============================================================================
// The step sequencer: 8 tracks of up to 32 steps on the 24 PPQN clock, each step a chord from a
// shared note pool with p-locks (pitch, velocity, gate, ties, probability, cutoff, resonance, reverb
// send, ratchets), per-track length, rate, swing and probability bias, Euclidean lanes next to the
// pattern, beat-repeat roll and kill, mute and solo, recording. It plays on mc::voice::Voices by
// route; a track's route, channel, program and flags are kept in NVS. A device gives the tracks it
// starts with (TrackDefault). Moved here from companion (devices/companion/src/sequencer.h).
// ============================================================================
namespace mc::seq {

struct StepNote {
  uint8_t note;
  uint8_t vel;
  int16_t next;
};
static_assert(sizeof(StepNote) == 4, "StepNote should remain compact (4 bytes)");

struct Step {
  int16_t headNote = -1;
  bool    active   = false;
  int8_t  pitchOff = 0;      // -24..+24 st
  uint8_t vel      = 100;    // 1..127 (step velocity override/scale)
  uint8_t gatePct  = 75;     // 5..100 (100 = legato overlap)
  uint8_t tieSteps = 1;      // 1..32 steps sustained as a single tied note
  uint8_t prob     = 100;    // 0..100%
  uint8_t cutLock  = 0xFF;   // 0xFF = Off, 0..127 = locked cutoff
  uint8_t resLock  = 0xFF;   // 0xFF = Off, 0..127 = locked resonance
  uint8_t fxLock   = 0xFF;   // 0xFF = Off, 0..127 = locked reverb send
  uint8_t ratchet  = 1;      // 1..4

  bool hasLocks() const {
    return pitchOff != 0 || cutLock != 0xFF || resLock != 0xFF ||
           fxLock != 0xFF || ratchet > 1 || prob < 100 || tieSteps > 1;
  }

  void clearLocks() {
    pitchOff = 0;
    vel = 100;
    gatePct = 75;
    tieSteps = 1;
    prob = 100;
    cutLock = 0xFF;
    resLock = 0xFF;
    fxLock = 0xFF;
    ratchet = 1;
  }
};

struct StepClipboard {
  static constexpr size_t MAX_NOTES = 16;
  bool    valid     = false;
  bool    active    = false;
  int8_t  pitchOff  = 0;
  uint8_t vel       = 100;
  uint8_t gatePct   = 75;
  uint8_t tieSteps  = 1;
  uint8_t prob      = 100;
  uint8_t cutLock   = 0xFF;
  uint8_t resLock   = 0xFF;
  uint8_t fxLock    = 0xFF;
  uint8_t ratchet   = 1;
  uint8_t noteCount = 0;
  uint8_t notes[MAX_NOTES] = {};
  uint8_t vels[MAX_NOTES]  = {};
};

// Independent Euclidean lanes of a track (see microcell/seq/euclid.h): drums use all 16, melodic tracks 8.
struct EuclidRig {
  static constexpr uint8_t LANES = 16;
  mc::seq::EuclidLane lanes[LANES];
};

struct Track {
  char         label[8]        = "TRK";
  uint8_t     bus             = 0;  // the route it plays on (mc::voice::Voices)
  uint8_t      midiCh          = 1;
  uint8_t      program         = 0;
  uint8_t      bank            = 0;
  uint8_t      volume          = 105;
  uint8_t      pan             = 64;
  uint8_t      reverb          = 40;
  uint8_t      chorus          = 0;
  uint8_t      cutoff          = 64;
  uint8_t      resonance       = 64;
  uint8_t      attack          = 64;
  uint8_t      decay           = 64;
  uint8_t      release         = 64;
  uint8_t      glideTime       = 20;
  bool         glideOn         = false;
  uint8_t      vibRate         = 64;
  uint8_t      vibDepth        = 64;
  uint8_t      vibDelay        = 64;
  uint8_t      expr            = 127;
  uint8_t      macro1          = 64; // External CC 80
  uint8_t      macro2          = 64; // External CC 81

  bool         muted           = false;
  bool         solo            = false;
  bool         transposeFollow = true;
  bool         scaleLock       = true;

  uint8_t      length          = 16; // 1..32 steps
  uint8_t      clockDivIdx     = 2;  // 0:1/4, 1:1/8, 2:1/16, 3:1/32, 4:1/8T, 5:1/16T
  uint8_t      swing           = 50; // 50..75%
  uint8_t      defaultGate     = 75; // 5..100%
  int8_t       probBias        = 0;  // -50..+50%
  uint8_t      defaultNote     = 60;

  uint8_t      curStep         = 0;
  uint32_t     origin          = 0;  // the tick its step 1 and its lanes count from (a song's scene moves it)
  bool         cutLockApplied  = false;
  bool         resLockApplied  = false;
  bool         fxLockApplied   = false;

  EuclidRig    euclid;
  Step         steps[32];
};

// A track as the device starts it (before NVS).
struct TrackDefault {
  const char* label;
  uint8_t route;
  uint8_t channel;
  uint8_t program;
  uint8_t note;            // the note a new step gets
  bool transposeFollow;
  bool scaleLock;
};

class Sequencer : public mc::ClockListener {
public:
  static constexpr size_t NUM_TRACKS    = 8;
  static constexpr size_t MAX_STEPS     = 32;
  static constexpr size_t NOTE_POOL_CAP = 2048; // 8 KB static DRAM pool

  static constexpr uint8_t DIV_TICKS[6]     = {24, 12, 6, 3, 8, 4};
  static constexpr const char* DIV_NAMES[6] = {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};

  Sequencer(mc::MasterClock& clk, mc::voice::Voices& v, mc::TransposeEngine& tr, const mc::Storage& storeRef,
            const TrackDefault (&defaults)[NUM_TRACKS])
      : clock(clk), voices(v), transpose(tr), store(storeRef) {
    initPool();
    initDefaultTracks(defaults);
  }

  // The tracks as NVS kept them; the device then sends its voices' programs (it knows its gear).
  void begin() {
    seqMutex = xSemaphoreCreateRecursiveMutex();
    loadTrackConfigs();
  }

  Track& track(uint8_t idx) { return tracks[idx & 0x07]; }
  const Track& track(uint8_t idx) const { return tracks[idx & 0x07]; }
  mc::TransposeEngine& transposer() { return transpose; }
  const mc::TransposeEngine& transposer() const { return transpose; }
  mc::MasterClock& masterClock() { return clock; }
  const mc::MasterClock& masterClock() const { return clock; }

  uint16_t bpm() const { return clock.bpm(); }
  uint8_t globalSwing() const { return curGlobalSwing; }
  bool isPlaying() const { return clock.isPlaying(); }
  bool isRecording() const { return recording; }
  uint32_t tickCount() const { return clock.tickCount(); }

  void setBpm(uint16_t newBpm) { clock.setBpm(newBpm); }

  void setGlobalSwing(uint8_t sw) {
    curGlobalSwing = static_cast<uint8_t>(constrain(static_cast<int>(sw), 50, 75));
  }

  void togglePlay() { clock.togglePlay(); }
  void start()      { clock.start(); }
  void stop()       { clock.stop(); }

  void onClockStart() override {
    Lock lk(seqMutex);
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      tracks[i].curStep = 0;
      for (auto& l : tracks[i].euclid.lanes) l.restart();
    }
    playheadDirty = true;
  }

  void onClockStop() override {
    Lock lk(seqMutex);
    recording = false;
    flushAllPendingNotes();
    playheadDirty = true;
  }

  void toggleRecord() {
    Lock lk(seqMutex);
    recording = !recording;
    playheadDirty = true;
  }

  void panic() {
    Lock lk(seqMutex);
    flushAllPendingNotes();
    voices.panic();
  }

  bool consumePlayheadDirty() {
    bool d = playheadDirty;
    playheadDirty = false;
    if (transpose.consumeChanged()) d = true;
    return d;
  }

  // --- Track Mute / Solo helpers ---
  bool anyTrackSolo() const { return mc::mix::anySolo(tracks); }

  bool isTrackEffectivelyMuted(uint8_t idx) const {
    if ((killMask >> (idx & 0x07)) & 1U) return true;  // a performance kill silences it
    return mc::mix::effectiveMuted(tracks, idx & 0x07);
  }

  void syncTrackMutes() {
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      bool m = isTrackEffectivelyMuted(i);
      voices.cc(tracks[i].bus, tracks[i].midiCh, 7, m ? 0 : tracks[i].volume);
    }
  }

  // --- Note Pool Operations (Thread-Safe, O(1), Zero Heap) ---
  void clearStepNotes(uint8_t tIdx, uint8_t sIdx) {
    Lock lk(seqMutex);
    Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    int16_t cur = st.headNote;
    while (cur >= 0) {
      int16_t nxt = notePool[cur].next;
      freeNode(cur);
      cur = nxt;
    }
    st.headNote = -1;
  }

  bool addStepNote(uint8_t tIdx, uint8_t sIdx, uint8_t note, uint8_t vel) {
    Lock lk(seqMutex);
    Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    // Avoid duplicates on the same step; update velocity if already present
    for (int16_t cur = st.headNote; cur >= 0; cur = notePool[cur].next) {
      if (notePool[cur].note == (note & 0x7F)) {
        notePool[cur].vel = vel & 0x7F;
        st.active = true;
        return true;
      }
    }
    int16_t node = allocNode();
    if (node < 0) return false;
    notePool[node].note = note & 0x7F;
    notePool[node].vel = vel ? (vel & 0x7F) : 100;
    notePool[node].next = st.headNote;
    st.headNote = node;
    st.active = true;
    return true;
  }

  uint8_t stepNoteCount(uint8_t tIdx, uint8_t sIdx) const {
    uint8_t n = 0;
    int16_t cur = tracks[tIdx & 0x07].steps[sIdx & 0x1F].headNote;
    while (cur >= 0 && n < 32) {
      ++n;
      cur = notePool[cur].next;
    }
    return n;
  }

  int16_t stepFirstNote(uint8_t tIdx, uint8_t sIdx) const {
    int16_t cur = tracks[tIdx & 0x07].steps[sIdx & 0x1F].headNote;
    return (cur >= 0) ? static_cast<int16_t>(notePool[cur].note) : -1;
  }

  bool stepHasNote(uint8_t tIdx, uint8_t sIdx, uint8_t note) const {
    const Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    if (!st.active) return false;
    uint8_t target = note & 0x7F;
    for (int16_t cur = st.headNote; cur >= 0; cur = notePool[cur].next) {
      if (notePool[cur].note == target) return true;
    }
    return false;
  }

  bool trackHasNote(uint8_t tIdx, uint8_t note) const {
    const Track& tr = tracks[tIdx & 0x07];
    uint8_t len = constrain(tr.length, 1, 32);
    for (uint8_t s = 0; s < len; ++s) {
      if (stepHasNote(tIdx, s, note)) return true;
    }
    return false;
  }

  // Toggle a single note (e.g. Kick / Snare / HH) on a step without disturbing other notes on that step.
  bool toggleStepNote(uint8_t tIdx, uint8_t sIdx, uint8_t note, uint8_t vel = 100) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    sIdx &= 0x1F;
    Step& st = tr.steps[sIdx];
    uint8_t target = note & 0x7F;

    // Never resurrect stale hidden notes from a previously deactivated step
    if (!st.active && st.headNote >= 0) {
      clearStepNotes(tIdx, sIdx);
    }

    // If note already exists on this step, remove ONLY that note
    if (removeStepNote(tIdx, sIdx, target)) return false;

    // Otherwise add the note and auto-expand track length if editing Bank 2 (17..32)
    if (sIdx >= tr.length) {
      tr.length = (sIdx >= 16) ? 32 : static_cast<uint8_t>(sIdx + 1);
    }
    truncateOverlappingTies(tIdx, sIdx);
    addStepNote(tIdx, sIdx, target, vel);
    return true;
  }

  bool toggleStep(uint8_t tIdx, uint8_t sIdx) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    sIdx &= 0x1F;
    Step& st = tr.steps[sIdx];
    st.active = !st.active;
    if (st.active) {
      if (sIdx >= tr.length) {
        tr.length = (sIdx >= 16) ? 32 : static_cast<uint8_t>(sIdx + 1);
      }
      truncateOverlappingTies(tIdx, sIdx);
      if (st.headNote < 0) {
        addStepNote(tIdx, sIdx, tr.defaultNote, st.vel);
      }
    } else {
      st.tieSteps = 1;
    }
    return st.active;
  }

  // A step switched on or off as a whole. Off it keeps all it holds (its notes, gate, tie and locks), so
  // on again it is as it was, its tie shortened to the room there is now; one with no notes gets `note`.
  void setStepOn(uint8_t tIdx, uint8_t sIdx, bool on, uint8_t note) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    sIdx &= 0x1F;
    Step& st = tr.steps[sIdx];
    if (on == st.active) return;
    if (!on) {
      st.active = false;
      return;
    }
    if (sIdx >= tr.length) tr.length = (sIdx >= 16) ? 32 : static_cast<uint8_t>(sIdx + 1);
    truncateOverlappingTies(tIdx, sIdx);
    st.tieSteps = min<uint8_t>(st.tieSteps, maxTie(tIdx, sIdx));
    if (st.headNote < 0) addStepNote(tIdx, sIdx, note, st.vel);
    st.active = true;
  }

  // Whether a step holds a note, on or off.
  bool stepKeepsNote(uint8_t tIdx, uint8_t sIdx, uint8_t note) const {
    for (int16_t cur = tracks[tIdx & 0x07].steps[sIdx & 0x1F].headNote; cur >= 0; cur = notePool[cur].next)
      if (notePool[cur].note == (note & 0x7F)) return true;
    return false;
  }

  // A note toggled on a step whose notes are in sight, on or off: as toggleStepNote, but a step that is
  // off keeps its other notes. One taken from it leaves it off, one added switches it on.
  bool editStepNote(uint8_t tIdx, uint8_t sIdx, uint8_t note, uint8_t vel = 100) {
    Lock lk(seqMutex);
    Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    if (st.active || st.headNote < 0) return toggleStepNote(tIdx, sIdx, note, vel);
    if (removeStepNote(tIdx, sIdx, note)) {
      st.active = false;
      return false;
    }
    setStepOn(tIdx, sIdx, true, note);
    addStepNote(tIdx, sIdx, note, vel);
    return true;
  }

  // Trim any earlier active step's tie tail so it stops cleanly right before `sIdx`.
  void truncateOverlappingTies(uint8_t tIdx, uint8_t sIdx) {
    Track& tr = tracks[tIdx & 0x07];
    sIdx &= 0x1F;
    for (int s = static_cast<int>(sIdx) - 1; s >= 0; --s) {
      Step& prev = tr.steps[s];
      if (prev.active) {
        uint8_t maxSpan = static_cast<uint8_t>(sIdx - s);
        if (prev.tieSteps > maxSpan) {
          prev.tieSteps = max<uint8_t>(1, maxSpan);
        }
        break;
      }
    }
  }

  // Tie a step across [startStep..endStep] as a single held note; clears colliding intermediate triggers.
  uint8_t setStepTie(uint8_t tIdx, uint8_t startStep, uint8_t endStep) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    startStep &= 0x1F;
    endStep &= 0x1F;
    if (endStep < startStep) endStep = startStep;
    uint8_t span = static_cast<uint8_t>(endStep - startStep + 1);
    if (endStep >= tr.length) {
      tr.length = (endStep >= 16) ? 32 : static_cast<uint8_t>(endStep + 1);
    }
    truncateOverlappingTies(tIdx, startStep);
    Step& head = tr.steps[startStep];
    if (!head.active) {
      head.active = true;
      if (head.headNote < 0) {
        addStepNote(tIdx, startStep, tr.defaultNote, head.vel);
      }
    }
    head.tieSteps = span;
    if (span > 1 && head.gatePct < 75) head.gatePct = 75;
    for (uint8_t s = startStep + 1; s <= endStep; ++s) {
      tr.steps[s].active = false;
      tr.steps[s].tieSteps = 1;
    }
    return span;
  }

  // Every note of a step moved by `delta` semitones (a chord as a whole), kept within 0 to 127.
  void shiftStepNotes(uint8_t tIdx, uint8_t sIdx, int delta) {
    Lock lk(seqMutex);
    Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    for (int16_t cur = st.headNote; cur >= 0; cur = notePool[cur].next)
      notePool[cur].note = static_cast<uint8_t>(constrain(static_cast<int>(notePool[cur].note) + delta, 0, 127));
  }

  // The longest tie a step can hold: up to the next step that plays, never past the pattern's end
  // (a tie over a step that plays would sound under it; one past the end, over the pattern's start).
  uint8_t maxTie(uint8_t tIdx, uint8_t sIdx) const {
    const Track& tr = tracks[tIdx & 0x07];
    const uint8_t len = constrain(tr.length, 1, 32);
    sIdx &= 0x1F;
    if (sIdx >= len) return 1;
    for (uint8_t s = sIdx + 1; s < len; ++s)
      if (tr.steps[s].active) return static_cast<uint8_t>(s - sIdx);
    return static_cast<uint8_t>(len - sIdx);
  }

  // Returns true if sIdx falls inside a preceding active step's multi-step tie tail.
  bool isStepInTieTail(uint8_t tIdx, uint8_t sIdx) const {
    const Track& tr = tracks[tIdx & 0x07];
    uint8_t len = constrain(tr.length, 1, 32);
    if (sIdx >= len || tr.steps[sIdx].active) return false;
    for (int s = static_cast<int>(sIdx) - 1; s >= 0; --s) {
      const Step& prev = tr.steps[s];
      if (prev.active) {
        uint8_t endS = static_cast<uint8_t>(s + constrain(prev.tieSteps, 1, 32) - 1);
        return (sIdx <= endS);
      }
    }
    return false;
  }

  bool copyStep(uint8_t tIdx, uint8_t sIdx, StepClipboard& out) const {
    Lock lk(seqMutex);
    const Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    out.valid    = true;
    out.active   = st.active;
    out.pitchOff = st.pitchOff;
    out.vel      = st.vel;
    out.gatePct  = st.gatePct;
    out.tieSteps = st.tieSteps;
    out.prob     = st.prob;
    out.cutLock  = st.cutLock;
    out.resLock  = st.resLock;
    out.fxLock   = st.fxLock;
    out.ratchet  = st.ratchet;
    out.noteCount = 0;
    for (int16_t cur = st.headNote; cur >= 0 && out.noteCount < StepClipboard::MAX_NOTES; cur = notePool[cur].next) {
      out.notes[out.noteCount] = notePool[cur].note;
      out.vels[out.noteCount]  = notePool[cur].vel;
      ++out.noteCount;
    }
    return true;
  }

  bool pasteStep(uint8_t tIdx, uint8_t sIdx, const StepClipboard& clip) {
    if (!clip.valid) return false;
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    sIdx &= 0x1F;
    if (clip.active) {
      if (sIdx >= tr.length) {
        tr.length = (sIdx >= 16) ? 32 : static_cast<uint8_t>(sIdx + 1);
      }
      truncateOverlappingTies(tIdx, sIdx);
    }
    clearStepNotes(tIdx, sIdx);
    Step& dst = tr.steps[sIdx];
    dst.pitchOff = clip.pitchOff;
    dst.vel      = clip.vel;
    dst.gatePct  = clip.gatePct;
    dst.tieSteps = clip.tieSteps;
    dst.prob     = clip.prob;
    dst.cutLock  = clip.cutLock;
    dst.resLock  = clip.resLock;
    dst.fxLock   = clip.fxLock;
    dst.ratchet  = clip.ratchet;
    for (uint8_t i = 0; i < clip.noteCount; ++i) {
      addStepNote(tIdx, sIdx, clip.notes[i], clip.vels[i]);
    }
    dst.active = clip.active;
    return true;
  }

  // Circuit Tracks-style page expansion: duplicate Steps 1..16 -> 17..32 and set length = 32.
  void duplicatePage1To2(uint8_t tIdx) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    StepClipboard tmp;
    for (uint8_t s = 0; s < 16; ++s) {
      copyStep(tIdx, s, tmp);
      pasteStep(tIdx, static_cast<uint8_t>(s + 16), tmp);
    }
    tr.length = 32;
    playheadDirty = true;
  }

  // Track copy: pattern + sequencing settings. The target keeps its routing, sound and mute state.
  void copyTrack(uint8_t srcIdx, uint8_t dstIdx) {
    Lock lk(seqMutex);
    srcIdx &= 0x07;
    dstIdx &= 0x07;
    if (srcIdx == dstIdx) return;
    const Track& src = tracks[srcIdx];
    Track& dst = tracks[dstIdx];
    flushTrackNotes(dstIdx);
    StepClipboard tmp;
    for (uint8_t s = 0; s < MAX_STEPS; ++s) {
      copyStep(srcIdx, s, tmp);
      pasteStep(dstIdx, s, tmp);
    }
    dst.length      = src.length;
    dst.clockDivIdx = src.clockDivIdx;
    dst.swing       = src.swing;
    dst.defaultGate = src.defaultGate;
    dst.probBias    = src.probBias;
    dst.defaultNote = src.defaultNote;
    dst.euclid      = src.euclid;
    playheadDirty = true;
    mc::logPrintf("Copied T%d -> T%d", srcIdx + 1, dstIdx + 1);
  }

  void rotatePattern(uint8_t tIdx, int dir) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    uint8_t len = constrain(tr.length, 1, 32);
    if (len <= 1) return;
    if (dir > 0) {
      Step last = tr.steps[len - 1];
      for (int i = len - 1; i > 0; --i) tr.steps[i] = tr.steps[i - 1];
      tr.steps[0] = last;
    } else {
      Step first = tr.steps[0];
      for (int i = 0; i < len - 1; ++i) tr.steps[i] = tr.steps[i + 1];
      tr.steps[len - 1] = first;
    }
  }

  template <typename Fn>
  void withLock(Fn&& fn) {
    Lock lk(seqMutex);
    fn();
  }

  void clearStepLocks(uint8_t tIdx, uint8_t sIdx) {
    Lock lk(seqMutex);
    tracks[tIdx & 0x07].steps[sIdx & 0x1F].clearLocks();
  }

  void clearTrackPattern(uint8_t tIdx) {
    Lock lk(seqMutex);
    tIdx &= 0x07;
    Track& tr = tracks[tIdx];
    for (uint8_t s = 0; s < MAX_STEPS; ++s) {
      clearStepNotes(tIdx, s);
      tr.steps[s].active = false;
      tr.steps[s].clearLocks();
    }
    flushTrackNotes(tIdx);
    playheadDirty = true;
    mc::logPrintf("Cleared pattern T%d (%s)", tIdx + 1, tr.label);
  }

  void flushTrackNotes(uint8_t tIdx) {
    Lock lk(seqMutex);
    const Track& tr = tracks[tIdx & 0x07];
    for (auto& p : noteOffs) {
      if (p.active && p.bus == tr.bus && p.ch == tr.midiCh) {
        voices.noteOff(p.bus, p.ch, p.note, 0);
        p.active = false;
      }
    }
    for (auto& r : ratchets) {
      if (r.active && r.trackIdx == (tIdx & 0x07)) r.active = false;
    }
    for (auto& r : euRatchets) {
      if (r.active && r.trackIdx == (tIdx & 0x07)) r.active = false;
    }
  }

  // --- Euclidean lanes: run next to the step pattern, never written into it ---
  static uint8_t euclidLaneCount(const Track& tr) { return tr.midiCh == 10 ? 16 : 8; }
  mc::seq::EuclidGlobals& euclidGlobals() { return euGlobals; }
  const mc::seq::EuclidGlobals& euclidGlobals() const { return euGlobals; }
  mc::seq::EuclidLane& euclidLane(uint8_t tIdx, uint8_t lane) { return tracks[tIdx & 0x07].euclid.lanes[lane & 0x0F]; }
  const mc::seq::EuclidLane& euclidLane(uint8_t tIdx, uint8_t lane) const { return tracks[tIdx & 0x07].euclid.lanes[lane & 0x0F]; }
  // Current step of a lane (its own length) and the time of its last hit (pad activity).
  uint8_t euclidLanePos(uint8_t tIdx, uint8_t lane) const { return euclidLane(tIdx, lane).pos; }
  uint32_t euclidLaneHitMs(uint8_t tIdx, uint8_t lane) const { return euHitMs[tIdx & 0x07][lane & 0x0F]; }

  void flipEuclidStep(uint8_t tIdx, uint8_t lane, uint8_t step) {
    Lock lk(seqMutex);
    mc::seq::EuclidLane& l = euclidLane(tIdx, lane);
    l.touch(euGlobals);
    l.flips ^= (1UL << (step & 0x1F));
    playheadDirty = true;
  }

  void clearEuclidLane(uint8_t tIdx, uint8_t lane) {
    Lock lk(seqMutex);
    euclidLane(tIdx, lane).reset();
    playheadDirty = true;
  }

  // Remove a note lane from every step (Func + drum lane in the Steps context).
  void eraseNoteLane(uint8_t tIdx, uint8_t note) {
    Lock lk(seqMutex);
    for (uint8_t s = 0; s < MAX_STEPS; ++s) removeStepNote(tIdx, s, note);
  }

  // Remove a single note from a step; the step deactivates when its last note is gone.
  bool removeStepNote(uint8_t tIdx, uint8_t sIdx, uint8_t note) {
    Lock lk(seqMutex);
    Step& st = tracks[tIdx & 0x07].steps[sIdx & 0x1F];
    uint8_t target = note & 0x7F;
    int16_t prev = -1;
    for (int16_t cur = st.headNote; cur >= 0; cur = notePool[cur].next) {
      if (notePool[cur].note == target) {
        if (prev < 0) st.headNote = notePool[cur].next;
        else notePool[prev].next = notePool[cur].next;
        freeNode(cur);
        st.active = (st.headNote >= 0);
        if (!st.active) st.tieSteps = 1;
        return true;
      }
      prev = cur;
    }
    return false;
  }

  // No step and no lane starts while it rests, though the clock runs (a song waits for its first beat, or is over).
  void rest(bool on) { resting = on; }
  // A note of a track that no step holds (a song's clip of free notes), heard as its steps' are: moved by the
  // transposer, silent where the track is, let go in time or with the track's others.
  void playFree(uint8_t tIdx, uint8_t note, uint8_t vel, uint32_t nowTick, uint16_t gateTicks) {
    Lock lk(seqMutex);
    const Track& tr = tracks[tIdx & 0x07];
    if (isTrackEffectivelyMuted(tIdx)) return;
    playNote(tr, transpose.transform(note, tr.transposeFollow, tr.scaleLock), vel, nowTick, gateTicks);
  }

  // --- Performance FX: beat-repeat roll & kill (gap) ---
  // Roll: the tracks in `trackMask` loop `steps` steps starting at the next step that fires.
  void setRoll(uint8_t steps, uint8_t trackMask) {
    Lock lk(seqMutex);
    rollSteps = steps;
    rollMask = steps ? trackMask : 0;
    for (auto& a : rollAnchor) a = ROLL_UNANCHORED;
  }

  void setKillMask(uint8_t mask) {
    killMask = mask;
    syncTrackMutes();
  }
  uint8_t currentKillMask() const { return killMask; }

  // --- NVS Persistence for 8-Track Suitcase Config ---
  struct TrackPersist {
    uint8_t bus;
    uint8_t midiCh;
    uint8_t program;
    uint8_t bank;
    uint8_t flags; // bit0: transposeFollow, bit1: scaleLock
  };

  void saveTrackConfigs() const {
    TrackPersist buf[NUM_TRACKS];
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      buf[i].bus = static_cast<uint8_t>(tracks[i].bus);
      buf[i].midiCh = tracks[i].midiCh;
      buf[i].program = tracks[i].program;
      buf[i].bank = tracks[i].bank;
      buf[i].flags = (tracks[i].transposeFollow ? 1 : 0) | (tracks[i].scaleLock ? 2 : 0);
    }
    store.putBytes("tracks", buf, sizeof(buf));
    mc::logPrintf("Saved 8-track routes to NVS");
  }

  void loadTrackConfigs() {
    TrackPersist buf[NUM_TRACKS];
    if (store.getBytes("tracks", buf, sizeof(buf))) {
      for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
        tracks[i].bus = (buf[i].bus < voices.routeTotal()) ? buf[i].bus : tracks[i].bus;
        tracks[i].midiCh = constrain(buf[i].midiCh, 1, 16);
        tracks[i].program = buf[i].program & 0x7F;
        tracks[i].bank = buf[i].bank & 0x7F;
        tracks[i].transposeFollow = (buf[i].flags & 1) != 0;
        tracks[i].scaleLock = (buf[i].flags & 2) != 0;
      }
    }
  }

private:
  struct PendingNoteOff {
    uint8_t bus = 0;
    uint8_t  ch = 1;
    uint8_t  note = 0;
    uint32_t offTick = 0;
    bool     active = false;
  };

  struct PendingRatchet {
    uint8_t  trackIdx = 0;
    uint8_t  stepIdx = 0;
    uint32_t fireTick = 0;
    uint8_t  remaining = 0;
    uint8_t  intervalTicks = 1;
    uint8_t  gateTicks = 1;
    bool     active = false;
  };

  mc::MasterClock& clock;
  mc::voice::Voices& voices;
  mc::TransposeEngine& transpose;
  const mc::Storage& store;
  SemaphoreHandle_t seqMutex = nullptr;

  Track tracks[NUM_TRACKS];
  StepNote notePool[NOTE_POOL_CAP];
  int16_t freeHead = 0;

  PendingNoteOff noteOffs[64];
  PendingRatchet ratchets[16];

  uint8_t  curGlobalSwing = 50;
  static constexpr uint32_t ROLL_UNANCHORED = 0xFFFFFFFFUL;
  uint8_t  rollSteps = 0;      // Beat-repeat length in steps (0 = off)
  uint8_t  rollMask  = 0;      // Tracks affected by the roll
  uint32_t rollAnchor[NUM_TRACKS] = {};
  uint8_t  rollBase[NUM_TRACKS]   = {};
  volatile uint8_t killMask = 0; // Performance 'Kill': momentarily silenced tracks
  volatile bool recording = false;
  volatile bool resting = false;
  volatile bool playheadDirty = false;
  mc::seq::EuclidGlobals euGlobals;
  struct EuclidRatchet {
    uint8_t  trackIdx = 0;
    uint8_t  note = 0;
    uint8_t  vel = 0;
    uint32_t fireTick = 0;
    uint8_t  remaining = 0;
    uint8_t  intervalTicks = 1;
    uint8_t  gateTicks = 1;
    bool     active = false;
  };
  EuclidRatchet euRatchets[16];
  uint32_t euHitMs[NUM_TRACKS][EuclidRig::LANES] = {};
  uint32_t prngState = 0x12345678U;

  struct Lock {
    SemaphoreHandle_t m;
    explicit Lock(SemaphoreHandle_t mtx) : m(mtx) {
      if (m) xSemaphoreTakeRecursive(m, portMAX_DELAY);
    }
    ~Lock() {
      if (m) xSemaphoreGiveRecursive(m);
    }
  };

  uint8_t nextRand100() {
    prngState = prngState * 1664525U + 1013904223U;
    return static_cast<uint8_t>((prngState >> 16) % 100U);
  }

  void initPool() {
    for (size_t i = 0; i + 1 < NOTE_POOL_CAP; ++i) {
      notePool[i].note = 0;
      notePool[i].vel = 0;
      notePool[i].next = static_cast<int16_t>(i + 1);
    }
    notePool[NOTE_POOL_CAP - 1].next = -1;
    freeHead = 0;
  }

  int16_t allocNode() {
    if (freeHead < 0) return -1;
    int16_t idx = freeHead;
    freeHead = notePool[idx].next;
    notePool[idx].next = -1;
    return idx;
  }

  void freeNode(int16_t idx) {
    if (idx < 0 || idx >= static_cast<int16_t>(NOTE_POOL_CAP)) return;
    notePool[idx].next = freeHead;
    freeHead = idx;
  }

  void initDefaultTracks(const TrackDefault (&defs)[NUM_TRACKS]) {
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      Track& t = tracks[i];
      snprintf(t.label, sizeof(t.label), "%s", defs[i].label);
      t.bus = defs[i].route;
      t.midiCh = defs[i].channel;
      t.program = defs[i].program;
      t.defaultNote = defs[i].note;
      t.transposeFollow = defs[i].transposeFollow;
      t.scaleLock = defs[i].scaleLock;
    }
  }

  void scheduleNoteOff(uint8_t bus, uint8_t ch, uint8_t note, uint32_t offTick) {
    // Update existing slot for same bus/ch/note if already active
    for (auto& p : noteOffs) {
      if (p.active && p.bus == bus && p.ch == ch && p.note == note) {
        p.offTick = offTick;
        return;
      }
    }
    for (auto& p : noteOffs) {
      if (!p.active) {
        p = {bus, ch, note, offTick, true};
        return;
      }
    }
  }

  void flushAllPendingNotes() {
    for (auto& p : noteOffs) {
      if (p.active) {
        voices.noteOff(p.bus, p.ch, p.note, 0);
        p.active = false;
      }
    }
    for (auto& r : ratchets) {
      r.active = false;
    }
    for (auto& r : euRatchets) r.active = false;
  }

  void fireStepNotes(uint8_t tIdx, uint8_t sIdx, uint32_t nowTick, uint16_t gateTicks) {
    Track& tr = tracks[tIdx];
    const Step& st = tr.steps[sIdx];

    // Apply or restore per-step P-locks
    if (st.cutLock != 0xFF) {
      voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, st.cutLock);
      tr.cutLockApplied = true;
    } else if (tr.cutLockApplied) {
      voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, tr.cutoff);
      tr.cutLockApplied = false;
    }

    if (st.resLock != 0xFF) {
      voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Resonance, st.resLock);
      tr.resLockApplied = true;
    } else if (tr.resLockApplied) {
      voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Resonance, tr.resonance);
      tr.resLockApplied = false;
    }

    if (st.fxLock != 0xFF) {
      voices.cc(tr.bus, tr.midiCh, 91, st.fxLock);
      tr.fxLockApplied = true;
    } else if (tr.fxLockApplied) {
      voices.cc(tr.bus, tr.midiCh, 91, tr.reverb);
      tr.fxLockApplied = false;
    }

    int16_t cur = st.headNote;
    while (cur >= 0) {
      const StepNote& sn = notePool[cur];
      int pitched = constrain(static_cast<int>(sn.note) + static_cast<int>(st.pitchOff), 0, 127);
      uint8_t finalNote = transpose.transform(static_cast<uint8_t>(pitched),
                                              tr.transposeFollow, tr.scaleLock);
      uint8_t vel = static_cast<uint8_t>(constrain(
          (static_cast<int>(sn.vel) * static_cast<int>(st.vel)) / 100, 1, 127));
      playNote(tr, finalNote, vel, nowTick, gateTicks);
      cur = sn.next;
    }
  }

  void playNote(const Track& tr, uint8_t note, uint8_t vel, uint32_t nowTick, uint16_t gateTicks) {
    // Prevent double-stacking identical pitch while allowing different pitches to overlap for legato glide
    for (auto& p : noteOffs) {
      if (p.active && p.bus == tr.bus && p.ch == tr.midiCh && p.note == note) {
        voices.noteOff(p.bus, p.ch, p.note, 0);
        p.active = false;
        break;
      }
    }
    voices.noteOn(tr.bus, tr.midiCh, note, vel);
    scheduleNoteOff(tr.bus, tr.midiCh, note, nowTick + max<uint16_t>(1, gateTicks));
  }

  // Every used lane advances one step of its own cycle at its own rate (polymetric, mutating at its
  // cycle end), also while the track is muted, so lanes stay in phase. Gate > 100 %: drums ratchet,
  // melodic notes hold over several steps.
  // `at`: the ticks since the track's origin.
  void fireEuclidLanes(uint8_t tIdx, uint32_t nowTick, uint32_t at, bool muted) {
    Track& tr = tracks[tIdx];
    uint8_t count = euclidLaneCount(tr);
    bool drums = (tr.midiCh == 10);
    for (uint8_t li = 0; li < count; ++li) {
      mc::seq::EuclidLane& l = tr.euclid.lanes[li];
      if (!l.used) continue;
      uint8_t stepTicks = l.rateTicks();
      if (at % stepTicks) continue;
      uint8_t pos = l.advance(prngState);
      if (muted || !l.isActive() || !l.hitAt(pos)) continue;
      uint8_t prob = mc::seq::hitProbability(l, euGlobals);
      if (prob < 100 && nextRand100() >= prob) continue;

      uint8_t vel = mc::seq::hitVelocity(l, pos, euGlobals);
      euHitMs[tIdx][li] = millis();
      if (drums) {
        uint8_t rat = l.ratchets();
        uint8_t interval = max<uint8_t>(1, stepTicks / rat);
        uint16_t gate = (rat > 1) ? max<uint8_t>(1, interval / 2)
                                  : static_cast<uint16_t>(max<int>(1, (stepTicks * l.gate) / 100));
        playNote(tr, mc::gm::DRUM_PAD_NOTES[li], vel, nowTick, gate);
        if (rat > 1) {
          for (auto& r : euRatchets) {
            if (r.active) continue;
            r = {tIdx, mc::gm::DRUM_PAD_NOTES[li], vel, nowTick + interval, static_cast<uint8_t>(rat - 1), interval,
                 static_cast<uint8_t>(gate), true};
            break;
          }
        }
        continue;
      }
      uint16_t gate = static_cast<uint16_t>(max<int>(1, (static_cast<int>(stepTicks) * l.gate) / 100));
      uint8_t notes[mc::seq::EuclidLane::MAX_NOTES];
      uint8_t n = mc::seq::arpNotes(l, l.arpPos++, prngState, notes);
      for (uint8_t i = 0; i < n; ++i) {
        playNote(tr, transpose.transform(notes[i], tr.transposeFollow, tr.scaleLock), vel, nowTick, gate);
      }
    }
  }

public:
  void onClockTick(uint32_t tick) override {
    Lock lk(seqMutex);

    // 1. Process scheduled NoteOffs
    for (auto& p : noteOffs) {
      if (p.active && tick >= p.offTick) {
        voices.noteOff(p.bus, p.ch, p.note, 0);
        p.active = false;
      }
    }

    // 2. Process scheduled Ratchet sub-steps
    for (auto& r : ratchets) {
      if (r.active && tick >= r.fireTick) {
        if (!isTrackEffectivelyMuted(r.trackIdx)) {
          fireStepNotes(r.trackIdx, r.stepIdx, tick, r.gateTicks);
        }
        if (r.remaining > 1) {
          --r.remaining;
          r.fireTick = tick + r.intervalTicks;
        } else {
          r.active = false;
        }
      }
    }

    // 2b. Euclid drum ratchet sub-hits
    for (auto& r : euRatchets) {
      if (!r.active || tick < r.fireTick) continue;
      if (!isTrackEffectivelyMuted(r.trackIdx)) playNote(tracks[r.trackIdx], r.note, r.vel, tick, r.gateTicks);
      if (--r.remaining) r.fireTick = tick + r.intervalTicks;
      else r.active = false;
    }

    if (resting) return;

    // 3. Advance tracks
    for (uint8_t tIdx = 0; tIdx < NUM_TRACKS; ++tIdx) {
      Track& tr = tracks[tIdx];
      uint8_t stepTicks = DIV_TICKS[tr.clockDivIdx % 6];
      uint8_t effSwing = max<uint8_t>(tr.swing, curGlobalSwing);
      uint8_t swingDelay = static_cast<uint8_t>(((effSwing - 50U) * stepTicks) / 50U);
      uint32_t pairTicks = static_cast<uint32_t>(stepTicks) * 2U;
      const uint32_t at = tick - tr.origin;
      uint32_t posInPair = at % pairTicks;

      bool fireEven = (posInPair == 0);
      bool fireOdd  = (posInPair == static_cast<uint32_t>(stepTicks + swingDelay));
      fireEuclidLanes(tIdx, tick, at, isTrackEffectivelyMuted(tIdx)); // lanes keep their own rates
      if (!fireEven && !fireOdd) continue;

      uint32_t stepNum = (at / pairTicks) * 2U + (fireOdd ? 1U : 0U);
      uint8_t len = constrain(tr.length, 1, 32);
      uint8_t sIdx = static_cast<uint8_t>(stepNum % len);
      if (rollSteps && ((rollMask >> tIdx) & 1U)) {
        if (rollAnchor[tIdx] == ROLL_UNANCHORED) {
          rollAnchor[tIdx] = stepNum;
          rollBase[tIdx] = sIdx;
        }
        sIdx = static_cast<uint8_t>((rollBase[tIdx] + (stepNum - rollAnchor[tIdx]) % rollSteps) % len);
      }
      tr.curStep = sIdx;
      playheadDirty = true;

      if (isTrackEffectivelyMuted(tIdx)) continue;
      const Step& st = tr.steps[sIdx];
      if (!st.active || st.headNote < 0) continue;

      int effProb = constrain(static_cast<int>(st.prob) + static_cast<int>(tr.probBias), 0, 100);
      if (effProb < 100 && nextRand100() >= static_cast<uint8_t>(effProb)) continue;

      uint8_t rat = constrain(st.ratchet, 1, 4);
      uint8_t tie = constrain(st.tieSteps, 1, len - sIdx);  // a tie ends with the pattern
      uint8_t gatePct = st.gatePct ? st.gatePct : tr.defaultGate;
      uint8_t subTicks = max<uint8_t>(1, stepTicks / rat);
      uint8_t subGateTicks = max<uint8_t>(1, static_cast<uint8_t>((subTicks * gatePct) / 100));
      uint16_t totalGateTicks = subGateTicks;
      if (rat == 1) {
        if (gatePct >= 100) {
          totalGateTicks = static_cast<uint16_t>(static_cast<uint16_t>(tie) * stepTicks + 1U);
        } else if (tie > 1) {
          totalGateTicks = static_cast<uint16_t>(static_cast<uint16_t>(tie - 1U) * stepTicks + subGateTicks);
        }
      }

      fireStepNotes(tIdx, sIdx, tick, totalGateTicks);

      if (rat > 1) {
        for (auto& r : ratchets) {
          if (!r.active) {
            r = {tIdx, sIdx, tick + subTicks, uint8_t(rat - 1), subTicks, subGateTicks, true};
            break;
          }
        }
      }
    }
  }
};

}  // namespace mc::seq
