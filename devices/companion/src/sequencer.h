#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <cstring>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "midi_router.h"
#include "remote_log.h"
#include "scales.h"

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
  uint8_t gatePct  = 75;     // 5..100 (100 = tie)
  uint8_t prob     = 100;    // 0..100%
  uint8_t cutLock  = 0xFF;   // 0xFF = Off, 0..127 = locked cutoff
  uint8_t resLock  = 0xFF;   // 0xFF = Off, 0..127 = locked resonance
  uint8_t fxLock   = 0xFF;   // 0xFF = Off, 0..127 = locked reverb send
  uint8_t ratchet  = 1;      // 1..4

  bool hasLocks() const {
    return pitchOff != 0 || cutLock != 0xFF || resLock != 0xFF ||
           fxLock != 0xFF || ratchet > 1 || prob < 100;
  }

  void clearLocks() {
    pitchOff = 0;
    vel = 100;
    gatePct = 75;
    prob = 100;
    cutLock = 0xFF;
    resLock = 0xFF;
    fxLock = 0xFF;
    ratchet = 1;
  }
};

struct EuclidConfig {
  uint8_t  steps     = 16;   // 1..32
  uint8_t  pulses    = 4;    // 0..steps
  uint8_t  rotation  = 0;    // 0..steps-1
  uint8_t  baseNote  = 60;
  uint8_t  accentVel = 110;
  uint8_t  prob      = 100;
  uint8_t  seed      = 1;
  uint32_t xorMask   = 0;    // Manual step toggles on top of Euclidean pattern
};

struct Track {
  char         label[8]        = "TRK";
  BusRoute     bus             = BusRoute::BusA_Sam;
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
  bool         cutLockApplied  = false;
  bool         resLockApplied  = false;
  bool         fxLockApplied   = false;

  EuclidConfig euclid;
  Step         steps[32];
};

class Sequencer {
public:
  static constexpr size_t NUM_TRACKS    = 8;
  static constexpr size_t MAX_STEPS     = 32;
  static constexpr size_t NOTE_POOL_CAP = 2048; // 8 KB static DRAM pool

  static constexpr uint8_t DIV_TICKS[6]     = {24, 12, 6, 3, 8, 4};
  static constexpr const char* DIV_NAMES[6] = {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};

  Sequencer(MidiRouter& r, TransposeEngine& tr) : router(r), transpose(tr) {
    initPool();
    initDefaultTracks();
  }

  void begin() {
    seqMutex = xSemaphoreCreateRecursiveMutex();
    loadTrackConfigs();
    applyInitialSamVoices();

    esp_timer_create_args_t args = {};
    args.callback = &Sequencer::onTimerStatic;
    args.arg = this;
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "midi_clk_24ppqn";
    esp_timer_create(&args, &clockTimer);
  }

  Track& track(uint8_t idx) { return tracks[idx & 0x07]; }
  const Track& track(uint8_t idx) const { return tracks[idx & 0x07]; }
  TransposeEngine& transposer() { return transpose; }
  const TransposeEngine& transposer() const { return transpose; }

  uint16_t bpm() const { return curBpm; }
  uint8_t globalSwing() const { return curGlobalSwing; }
  bool isPlaying() const { return playing; }
  bool isRecording() const { return recording; }
  uint32_t tickCount() const { return totalTicks; }

  void setBpm(uint16_t newBpm) {
    newBpm = static_cast<uint16_t>(constrain(static_cast<int>(newBpm), 40, 240));
    curBpm = newBpm;
    if (playing && clockTimer) {
      esp_timer_restart(clockTimer, usPerTick());
    }
  }

  void setGlobalSwing(uint8_t sw) {
    curGlobalSwing = static_cast<uint8_t>(constrain(static_cast<int>(sw), 50, 75));
  }

  void togglePlay() {
    if (playing) stop();
    else start();
  }

  void start() {
    Lock lk(seqMutex);
    if (playing) return;
    totalTicks = 0;
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      tracks[i].curStep = 0;
    }
    playing = true;
    router.sendClockStart();
    if (clockTimer) {
      esp_timer_start_periodic(clockTimer, usPerTick());
    }
    playheadDirty = true;
    logPrintf("Clock START (%u BPM)", curBpm);
  }

  void stop() {
    Lock lk(seqMutex);
    if (!playing) return;
    if (clockTimer) {
      esp_timer_stop(clockTimer);
    }
    playing = false;
    recording = false;
    flushAllPendingNotes();
    router.sendClockStop();
    playheadDirty = true;
    logPrintf("Clock STOP");
  }

  void toggleRecord() {
    Lock lk(seqMutex);
    recording = !recording;
    playheadDirty = true;
  }

  void panic() {
    Lock lk(seqMutex);
    flushAllPendingNotes();
    router.panic();
  }

  bool consumePlayheadDirty() {
    bool d = playheadDirty;
    playheadDirty = false;
    return d;
  }

  // --- Track Mute / Solo helpers ---
  bool anyTrackSolo() const {
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      if (tracks[i].solo) return true;
    }
    return false;
  }

  bool isTrackEffectivelyMuted(uint8_t idx) const {
    const auto& t = tracks[idx & 0x07];
    if (anyTrackSolo()) return !t.solo;
    return t.muted;
  }

  void syncTrackMutes() {
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      bool m = isTrackEffectivelyMuted(i);
      router.cc(tracks[i].bus, tracks[i].midiCh, 7, m ? 0 : tracks[i].volume);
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

  bool toggleStep(uint8_t tIdx, uint8_t sIdx) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    Step& st = tr.steps[sIdx & 0x1F];
    st.active = !st.active;
    if (st.active && st.headNote < 0) {
      addStepNote(tIdx, sIdx, tr.defaultNote, st.vel);
    }
    return st.active;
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
    tr.euclid.xorMask = 0;
    flushTrackNotes(tIdx);
    playheadDirty = true;
    logPrintf("Cleared pattern T%d (%s)", tIdx + 1, tr.label);
  }

  void flushTrackNotes(uint8_t tIdx) {
    Lock lk(seqMutex);
    const Track& tr = tracks[tIdx & 0x07];
    for (auto& p : noteOffs) {
      if (p.active && p.bus == tr.bus && p.ch == tr.midiCh) {
        router.noteOff(p.bus, p.ch, p.note, 0);
        p.active = false;
      }
    }
    for (auto& r : ratchets) {
      if (r.active && r.trackIdx == (tIdx & 0x07)) r.active = false;
    }
  }

  // --- Bjorklund Euclidean Pattern Generator (Downbeat-first + XOR override) ---
  void applyEuclidean(uint8_t tIdx) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    EuclidConfig& ec = tr.euclid;
    uint8_t n = constrain(ec.steps, 1, 32);
    uint8_t k = constrain(ec.pulses, 0, n);
    uint8_t rot = (n > 0) ? (ec.rotation % n) : 0;
    tr.length = n;

    bool pat[32] = {};
    if (k > 0) {
      // Downbeat-first Bresenham/Bjorklund pulse distribution (E(4,16) -> steps 1,5,9,13)
      int bucket = n - k;
      for (uint8_t i = 0; i < n; ++i) {
        bucket += k;
        if (bucket >= n) {
          bucket -= n;
          pat[(i + rot) % n] = true;
        }
      }
    }

    uint32_t rng = static_cast<uint32_t>(ec.seed) * 2654435761U + 17U;
    for (uint8_t i = 0; i < n; ++i) {
      bool manualXor = ((ec.xorMask >> i) & 1U) != 0;
      bool hit = pat[i] ^ manualXor;
      Step& st = tr.steps[i];
      st.active = hit;
      st.prob = ec.prob;
      if (hit) {
        rng = rng * 1664525U + 1013904223U;
        uint8_t vel = (i == 0 || ((rng >> 24) & 3) == 0)
                          ? ec.accentVel
                          : static_cast<uint8_t>(max<int>(35, static_cast<int>(ec.accentVel) - 25));
        st.vel = vel;
        clearStepNotes(tIdx, i);
        addStepNote(tIdx, i, ec.baseNote, vel);
      }
    }
    for (uint8_t i = n; i < MAX_STEPS; ++i) {
      tr.steps[i].active = false;
    }
  }

  void toggleEuclideanXor(uint8_t tIdx, uint8_t stepIdx) {
    Lock lk(seqMutex);
    Track& tr = tracks[tIdx & 0x07];
    tr.euclid.xorMask ^= (1UL << (stepIdx & 0x1F));
    applyEuclidean(tIdx);
  }

  // --- NVS Persistence for 8-Track Suitcase Config ---
  struct TrackPersist {
    uint8_t bus;
    uint8_t midiCh;
    uint8_t program;
    uint8_t bank;
    uint8_t flags; // bit0: transposeFollow, bit1: scaleLock
  };

  void saveTrackConfigs() const {
    Preferences p;
    if (!p.begin("keycomp", false)) return;
    TrackPersist buf[NUM_TRACKS];
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      buf[i].bus = static_cast<uint8_t>(tracks[i].bus);
      buf[i].midiCh = tracks[i].midiCh;
      buf[i].program = tracks[i].program;
      buf[i].bank = tracks[i].bank;
      buf[i].flags = (tracks[i].transposeFollow ? 1 : 0) | (tracks[i].scaleLock ? 2 : 0);
    }
    p.putBytes("tracks", buf, sizeof(buf));
    p.end();
    logPrintf("Saved 8-track routes to NVS");
  }

  void loadTrackConfigs() {
    Preferences p;
    if (!p.begin("keycomp", true)) return;
    TrackPersist buf[NUM_TRACKS];
    if (p.getBytes("tracks", buf, sizeof(buf)) == sizeof(buf)) {
      for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
        tracks[i].bus = (buf[i].bus <= 3) ? static_cast<BusRoute>(buf[i].bus) : tracks[i].bus;
        tracks[i].midiCh = constrain(buf[i].midiCh, 1, 16);
        tracks[i].program = buf[i].program & 0x7F;
        tracks[i].bank = buf[i].bank & 0x7F;
        tracks[i].transposeFollow = (buf[i].flags & 1) != 0;
        tracks[i].scaleLock = (buf[i].flags & 2) != 0;
      }
    }
    p.end();
  }

private:
  struct PendingNoteOff {
    BusRoute bus = BusRoute::BusA_Sam;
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

  MidiRouter& router;
  TransposeEngine& transpose;
  SemaphoreHandle_t seqMutex = nullptr;
  esp_timer_handle_t clockTimer = nullptr;

  Track tracks[NUM_TRACKS];
  StepNote notePool[NOTE_POOL_CAP];
  int16_t freeHead = 0;

  PendingNoteOff noteOffs[64];
  PendingRatchet ratchets[16];

  uint16_t curBpm = 120;
  uint8_t  curGlobalSwing = 50;
  volatile bool playing = false;
  volatile bool recording = false;
  volatile uint32_t totalTicks = 0;
  volatile bool playheadDirty = false;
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

  uint64_t usPerTick() const {
    return 60000000ULL / (static_cast<uint64_t>(curBpm) * 24ULL);
  }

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

  void initDefaultTracks() {
    struct Def {
      const char* lbl;
      BusRoute bus;
      uint8_t ch;
      uint8_t prog;
      uint8_t note;
      bool trFollow;
      bool scLock;
    };
    const Def defs[NUM_TRACKS] = {
      {"SAM 1", BusRoute::BusA_Sam, 1,  33, 48, true,  true},  // Finger Bass
      {"SAM 2", BusRoute::BusA_Sam, 2,  4,  60, true,  true},  // E.Piano 1
      {"SAM 3", BusRoute::BusA_Sam, 3,  81, 60, true,  true},  // Saw Lead
      {"DRUMS", BusRoute::BusA_Sam, 10, 0,  36, false, false}, // Standard Kit
      {"EXT 1", BusRoute::BusC_Ext, 1,  0,  48, true,  true},  // Circuit Synth 1
      {"EXT 2", BusRoute::BusC_Ext, 2,  0,  60, true,  true},  // Circuit Synth 2
      {"EXT 3", BusRoute::BusC_Ext, 4,  0,  60, true,  true},  // NTS-1 mk2
      {"EXT 4", BusRoute::BusC_Ext, 5,  0,  60, false, false}, // FM-1 / EP-133
    };
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      Track& t = tracks[i];
      snprintf(t.label, sizeof(t.label), "%s", defs[i].lbl);
      t.bus = defs[i].bus;
      t.midiCh = defs[i].ch;
      t.program = defs[i].prog;
      t.defaultNote = defs[i].note;
      t.transposeFollow = defs[i].trFollow;
      t.scaleLock = defs[i].scLock;
      t.euclid.baseNote = defs[i].note;
      t.euclid.pulses = (i == 3) ? 4 : 0;
    }
  }

  void applyInitialSamVoices() {
    for (uint8_t i = 0; i < NUM_TRACKS; ++i) {
      const Track& t = tracks[i];
      if (t.bus == BusRoute::BusA_Sam || t.bus == BusRoute::BusA_And_C) {
        router.setProgram(BusRoute::BusA_Sam, t.midiCh, t.bank, t.program);
        router.cc(BusRoute::BusA_Sam, t.midiCh, 7, t.volume);
      }
    }
  }

  void scheduleNoteOff(BusRoute bus, uint8_t ch, uint8_t note, uint32_t offTick) {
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
        router.noteOff(p.bus, p.ch, p.note, 0);
        p.active = false;
      }
    }
    for (auto& r : ratchets) {
      r.active = false;
    }
  }

  void fireStepNotes(uint8_t tIdx, uint8_t sIdx, uint32_t nowTick, uint8_t gateTicks) {
    Track& tr = tracks[tIdx];
    const Step& st = tr.steps[sIdx];

    // Apply or restore per-step P-locks
    if (st.cutLock != 0xFF) {
      router.setFilterCutoff(tr.bus, tr.midiCh, st.cutLock);
      tr.cutLockApplied = true;
    } else if (tr.cutLockApplied) {
      router.setFilterCutoff(tr.bus, tr.midiCh, tr.cutoff);
      tr.cutLockApplied = false;
    }

    if (st.resLock != 0xFF) {
      router.setFilterResonance(tr.bus, tr.midiCh, st.resLock);
      tr.resLockApplied = true;
    } else if (tr.resLockApplied) {
      router.setFilterResonance(tr.bus, tr.midiCh, tr.resonance);
      tr.resLockApplied = false;
    }

    if (st.fxLock != 0xFF) {
      router.cc(tr.bus, tr.midiCh, 91, st.fxLock);
      tr.fxLockApplied = true;
    } else if (tr.fxLockApplied) {
      router.cc(tr.bus, tr.midiCh, 91, tr.reverb);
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
      // Prevent double-stacking identical pitch while allowing different pitches to overlap for legato glide
      for (auto& p : noteOffs) {
        if (p.active && p.bus == tr.bus && p.ch == tr.midiCh && p.note == finalNote) {
          router.noteOff(p.bus, p.ch, p.note, 0);
          p.active = false;
          break;
        }
      }
      router.noteOn(tr.bus, tr.midiCh, finalNote, vel);
      scheduleNoteOff(tr.bus, tr.midiCh, finalNote, nowTick + max<uint8_t>(1, gateTicks));
      cur = sn.next;
    }
  }

  static void onTimerStatic(void* arg) {
    static_cast<Sequencer*>(arg)->onClockTick();
  }

  void onClockTick() {
    if (!playing) return;
    Lock lk(seqMutex);
    if (!playing) return;

    uint32_t tick = totalTicks;
    router.sendClockTick();

    if (transpose.onClockTick(tick)) {
      playheadDirty = true;
    }

    // 1. Process scheduled NoteOffs
    for (auto& p : noteOffs) {
      if (p.active && tick >= p.offTick) {
        router.noteOff(p.bus, p.ch, p.note, 0);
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

    // 3. Advance tracks
    for (uint8_t tIdx = 0; tIdx < NUM_TRACKS; ++tIdx) {
      Track& tr = tracks[tIdx];
      uint8_t stepTicks = DIV_TICKS[tr.clockDivIdx % 6];
      uint8_t effSwing = max<uint8_t>(tr.swing, curGlobalSwing);
      uint8_t swingDelay = static_cast<uint8_t>(((effSwing - 50U) * stepTicks) / 50U);
      uint32_t pairTicks = static_cast<uint32_t>(stepTicks) * 2U;
      uint32_t posInPair = tick % pairTicks;

      bool fireEven = (posInPair == 0);
      bool fireOdd  = (posInPair == static_cast<uint32_t>(stepTicks + swingDelay));
      if (!fireEven && !fireOdd) continue;

      uint32_t stepNum = (tick / pairTicks) * 2U + (fireOdd ? 1U : 0U);
      uint8_t len = constrain(tr.length, 1, 32);
      uint8_t sIdx = static_cast<uint8_t>(stepNum % len);
      tr.curStep = sIdx;
      playheadDirty = true;

      if (isTrackEffectivelyMuted(tIdx)) continue;
      const Step& st = tr.steps[sIdx];
      if (!st.active || st.headNote < 0) continue;

      int effProb = constrain(static_cast<int>(st.prob) + static_cast<int>(tr.probBias), 0, 100);
      if (effProb < 100 && nextRand100() >= static_cast<uint8_t>(effProb)) continue;

      uint8_t rat = constrain(st.ratchet, 1, 4);
      uint8_t gatePct = st.gatePct ? st.gatePct : tr.defaultGate;
      uint8_t subTicks = max<uint8_t>(1, stepTicks / rat);
      uint8_t gateTicks = max<uint8_t>(1, static_cast<uint8_t>((subTicks * gatePct) / 100));
      if (gatePct >= 100 && rat == 1) gateTicks = stepTicks + 1; // 1-tick overlap for legato glide

      fireStepNotes(tIdx, sIdx, tick, gateTicks);

      if (rat > 1) {
        for (auto& r : ratchets) {
          if (!r.active) {
            r = {tIdx, sIdx, tick + subTicks, uint8_t(rat - 1), subTicks, gateTicks, true};
            break;
          }
        }
      }
    }

    totalTicks = tick + 1;
  }
};
