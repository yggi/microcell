#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#ifdef ARDUINO
  #include <Arduino.h>
  #include <esp_heap_caps.h>
  #include <freertos/FreeRTOS.h>
  #include <freertos/semphr.h>
  #include "log.h"
#else
  #include <cstdlib>
#endif
#include "clock.h"
#include "midi.h"
#include "scales.h"

namespace mc {

// A loop's bus tag as kept: 0..4, any other its low two bits (as before there was a 4).
inline constexpr uint8_t loopBus(int32_t b) { return static_cast<uint8_t>(b == 4 ? 4 : b & 0x03); }

// Compact 8-byte timed MIDI event for realized event-loop playback (zero per-tick heap).
struct LoopEvent {
  uint32_t tick   = 0; // Loop tick offset (0 .. loopTicks-1, 24 PPQN)
  uint8_t  bus    = 0; // Logical routing bus tag (app-defined, e.g. 0=A, 1=B, 2=C, 3=A+C, 4=D)
  uint8_t  status = 0; // MIDI Channel Voice status (0x80..0xEF)
  uint8_t  data1  = 0; // 0..127
  uint8_t  data2  = 0; // 0..127
};
static_assert(sizeof(LoopEvent) == 8, "mc::LoopEvent must remain 8 bytes");

// Compact 4-byte patch/CC setup message sent on load/hot-swap/start.
struct LoopInitMsg {
  uint8_t bus    = 0;
  uint8_t status = 0;
  uint8_t data1  = 0;
  uint8_t data2  = 0;
};
static_assert(sizeof(LoopInitMsg) == 4, "mc::LoopInitMsg must remain 4 bytes");

enum class LoopSwapMode : uint8_t {
  Immediate = 0,
  Bar       = 1,
  Loop      = 2,
};

// Transport-agnostic sink invoked by EventLoopPlayer on real-time ticks.
class LoopMidiSink {
public:
  virtual ~LoopMidiSink() = default;
  virtual void sendLoopMidi(uint8_t bus, const MidiMsg& msg) = 0;
};

// Reusable, double-buffered, zero-RT-heap MIDI event-loop player subscribed to mc::MasterClock.
// Lock hierarchy: MasterClock::clockMutex -> playerMutex -> MidiOut::txMutex.
// Staging writes use stagingMutex and NEVER hold clockMutex or playerMutex while parsing/sorting.
class EventLoopPlayer : public ClockListener {
public:
  static constexpr size_t   MAX_EVENTS     = 4096;
  static constexpr size_t   MAX_INIT_MSGS  = 64;
  static constexpr size_t   NAME_CAP       = 36;
  static constexpr uint8_t  MAX_BUSES      = 5;
  static constexpr size_t   ACTIVE_NOTE_CAP = 64;

  struct LoopBuffer {
    char        name[NAME_CAP]          = "";
    uint16_t    bpm                     = 120;
    uint16_t    ppqn                    = 24;
    uint32_t    barTicks                = 96;
    uint32_t    loopTicks               = 0;
    uint16_t    initCount               = 0;
    uint32_t    eventCount              = 0;
    LoopInitMsg initMsgs[MAX_INIT_MSGS] = {};
    LoopEvent*  events                  = nullptr;

    void resetMeta() {
      name[0]    = '\0';
      bpm        = 120;
      ppqn       = 24;
      barTicks   = 96;
      loopTicks  = 0;
      initCount  = 0;
      eventCount = 0;
    }

    void setName(const char* s) {
      if (!s) { name[0] = '\0'; return; }
      std::strncpy(name, s, NAME_CAP - 1);
      name[NAME_CAP - 1] = '\0';
    }

    bool addInit(uint8_t bus, uint8_t status, uint8_t d1, uint8_t d2) {
      if (initCount >= MAX_INIT_MSGS) return false;
      if ((status & 0x80) == 0 || status >= 0xF0) return false;
      initMsgs[initCount++] = {
        loopBus(bus),
        status,
        static_cast<uint8_t>(d1 & 0x7F),
        static_cast<uint8_t>(d2 & 0x7F)
      };
      return true;
    }

    bool addEvent(uint32_t tick, uint8_t bus, uint8_t status, uint8_t d1, uint8_t d2, uint32_t cap) {
      if (!events || eventCount >= cap) return false;
      if ((status & 0x80) == 0 || status >= 0xF0) return false;
      events[eventCount++] = {
        tick,
        loopBus(bus),
        status,
        static_cast<uint8_t>(d1 & 0x7F),
        static_cast<uint8_t>(d2 & 0x7F)
      };
      return true;
    }
  };

  struct StatusSnapshot {
    bool     loaded          = false;
    bool     muted           = false;
    bool     transposeFollow = true;
    bool     swapPending     = false;
    bool     usingPsram      = false;
    char     name[NAME_CAP]  = "";
    uint16_t bpm             = 120;
    uint16_t ppqn            = 24;
    uint32_t barTicks        = 96;
    uint32_t loopTicks       = 0;
    uint32_t eventCount      = 0;
    uint16_t initCount       = 0;
    uint32_t capacity        = 0;
    uint32_t playTick        = 0;
    uint32_t currentBar      = 0;
    uint32_t totalBars       = 0;
  };

  EventLoopPlayer(LoopMidiSink& sinkRef, TransposeEngine* transposePtr = nullptr)
      : sink(sinkRef), transpose(transposePtr) {}

  ~EventLoopPlayer() override {
    for (int i = 0; i < 2; ++i) {
      if (slots[i].events) {
#ifdef ARDUINO
        heap_caps_free(slots[i].events);
#else
        std::free(slots[i].events);
#endif
        slots[i].events = nullptr;
      }
    }
  }

  bool begin(size_t maxEvents = MAX_EVENTS) {
    if (initialized) return true;
#ifdef ARDUINO
    if (!playerMutex)  playerMutex  = xSemaphoreCreateRecursiveMutex();
    if (!stagingMutex) stagingMutex = xSemaphoreCreateMutex();
#endif
    capacity = (maxEvents == 0 || maxEvents > MAX_EVENTS) ? MAX_EVENTS : maxEvents;
    const size_t bytes = capacity * sizeof(LoopEvent);
    bool psramOk = false;

    for (int i = 0; i < 2; ++i) {
#ifdef ARDUINO
      slots[i].events = static_cast<LoopEvent*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
      if (slots[i].events) {
        psramOk = true;
      } else {
        // Fallback to smaller DRAM allocation if PSRAM unavailable
        if (i == 0 && capacity > 1024) capacity = 1024;
        slots[i].events = static_cast<LoopEvent*>(heap_caps_malloc(capacity * sizeof(LoopEvent), MALLOC_CAP_8BIT));
      }
#else
      slots[i].events = static_cast<LoopEvent*>(std::malloc(bytes));
#endif
      slots[i].resetMeta();
    }

    if (!slots[0].events || !slots[1].events) {
      capacity = 0;
      return false;
    }
    inPsram = psramOk;
    initialized = true;
#ifdef ARDUINO
    logPrintf("EventLoopPlayer ready (%u ev x2 in %s)",
              static_cast<unsigned>(capacity), inPsram ? "PSRAM" : "DRAM");
#endif
    return true;
  }

  uint32_t eventCapacity() const { return static_cast<uint32_t>(capacity); }
  bool usesPsram() const { return inPsram; }

  // Acquire staging buffer safely from Core 0 (never holds clockMutex or playerMutex).
  LoopBuffer* acquireStaging() {
    if (!initialized) return nullptr;
#ifdef ARDUINO
    if (stagingMutex) xSemaphoreTake(stagingMutex, portMAX_DELAY);
#endif
    uint8_t sIdx = static_cast<uint8_t>(1U - activeIdx);
    slots[sIdx].resetMeta();
    return &slots[sIdx];
  }

  // Abort a staging write without arming swap.
  void releaseStagingAbort() {
#ifdef ARDUINO
    if (stagingMutex) xSemaphoreGive(stagingMutex);
#endif
  }

  // Validate, sort, and arm swap of the populated staging buffer.
  // Call with clockPlaying=false (or SwapMode::Immediate when stopped) for instant activation.
  bool commitStaging(LoopSwapMode swapMode, bool clockPlaying) {
    uint8_t sIdx = static_cast<uint8_t>(1U - activeIdx);
    LoopBuffer& buf = slots[sIdx];

    if (buf.loopTicks == 0) {
      releaseStagingAbort();
      return false;
    }
    if (buf.barTicks == 0) buf.barTicks = 96;
    if (buf.ppqn == 0) buf.ppqn = 24;
    if (buf.bpm < 40) buf.bpm = 40;
    if (buf.bpm > 240) buf.bpm = 240;

    // Clamp event ticks into [0, loopTicks-1] and sort deterministically outside playerMutex
    for (uint32_t i = 0; i < buf.eventCount; ++i) {
      if (buf.events[i].tick >= buf.loopTicks) {
        buf.events[i].tick = buf.events[i].tick % buf.loopTicks;
      }
    }
    if (buf.eventCount > 1) {
      std::sort(buf.events, buf.events + buf.eventCount, [](const LoopEvent& a, const LoopEvent& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        uint8_t pa = eventOrderPriority(a.status, a.data2);
        uint8_t pb = eventOrderPriority(b.status, b.data2);
        if (pa != pb) return pa < pb;
        if (a.bus != b.bus) return a.bus < b.bus;
        if (a.status != b.status) return a.status < b.status;
        return a.data1 < b.data1;
      });
    }

    {
      PlayerLock lk(playerMutex);
      bool activeEmpty = (slots[activeIdx].loopTicks == 0);
      if (!clockPlaying || activeEmpty || swapMode == LoopSwapMode::Immediate) {
        flushActiveNotesLocked();
        activeIdx = sIdx;
        clearCueLocked();
        pendingSwap = false;
        emitInitLocked(slots[activeIdx]);
        if (clockPlaying && slots[activeIdx].loopTicks > 0) {
          realignCursorLocked(lastClockTick);
        } else {
          playCursor = 0;
          lastLoopTick = 0;
        }
        stateDirty = true;
      } else {
        pendingSwapMode = swapMode;
        pendingSwap = true;
        stateDirty = true;
      }
    }

#ifdef ARDUINO
    if (stagingMutex) xSemaphoreGive(stagingMutex);
#endif
    return true;
  }

  // Copy latest committed slot (pending swap target if armed, else active) for flash persistence outside RT clock.
  bool copyActiveTo(LoopBuffer& outHeader, LoopEvent* outEvents, uint32_t maxOut) {
    PlayerLock lk(playerMutex);
    uint8_t idx = pendingSwap ? static_cast<uint8_t>(1U - activeIdx) : activeIdx;
    const LoopBuffer& src = slots[idx];
    if (src.loopTicks == 0 || src.eventCount > maxOut) return false;
    outHeader.setName(src.name);
    outHeader.bpm        = src.bpm;
    outHeader.ppqn       = src.ppqn;
    outHeader.barTicks   = src.barTicks;
    outHeader.loopTicks  = src.loopTicks;
    outHeader.initCount  = src.initCount;
    outHeader.eventCount = src.eventCount;
    if (src.initCount > 0) {
      std::memcpy(outHeader.initMsgs, src.initMsgs, src.initCount * sizeof(mc::LoopInitMsg));
    }
    if (src.eventCount > 0 && outEvents && src.events) {
      std::memcpy(outEvents, src.events, src.eventCount * sizeof(mc::LoopEvent));
    }
    return true;
  }

  void clear() {
    PlayerLock lk(playerMutex);
    flushActiveNotesLocked();
    pendingSwap = false;
    slots[activeIdx].resetMeta();
    clearCueLocked();
    playCursor = 0;
    lastLoopTick = 0;
    stateDirty = true;
  }

  void setMuted(bool m) {
    PlayerLock lk(playerMutex);
    if (muted == m) return;
    muted = m;
    if (muted) {
      flushActiveNotesLocked();
    } else if (slots[activeIdx].loopTicks > 0) {
      emitInitLocked(slots[activeIdx]);
    }
    stateDirty = true;
  }

  bool toggleMuted() {
    PlayerLock lk(playerMutex);
    setMuted(!muted);
    return muted;
  }

  void setTransposeFollow(bool follow) {
    PlayerLock lk(playerMutex);
    if (transposeFollow == follow) return;
    transposeFollow = follow;
    stateDirty = true;
  }

  bool toggleTransposeFollow() {
    PlayerLock lk(playerMutex);
    transposeFollow = !transposeFollow;
    stateDirty = true;
    return transposeFollow;
  }

  void flushActiveNotes() {
    PlayerLock lk(playerMutex);
    flushActiveNotesLocked();
  }

  // --- Performance cueing (bar-grid aligned, keeps the in-bar phase) ---
  // Jump the playhead to `bar` (0-based); takes effect on the next clock tick.
  void cueToBar(uint32_t bar) {
    PlayerLock lk(playerMutex);
    const LoopBuffer& b = slots[activeIdx];
    if (b.loopTicks == 0) return;
    uint32_t barT  = b.barTicks ? b.barTicks : 96U;
    uint32_t bars  = (b.loopTicks + barT - 1U) / barT;
    uint32_t cur   = (lastLoopTick / barT) % bars;
    uint32_t shift = (((bar % bars) + bars - cur) % bars) * barT;
    cueOffset = (cueOffset + shift) % b.loopTicks;
    flushActiveNotesLocked();
    stateDirty = true;
  }

  // Loop `bars` bars from `startBar` while set. bars == 0 releases the window and the piece
  // continues where it would have been without the loop (slip mode).
  void setLoopWindow(uint32_t startBar, uint32_t bars) {
    PlayerLock lk(playerMutex);
    const LoopBuffer& b = slots[activeIdx];
    uint32_t barT = b.barTicks ? b.barTicks : 96U;
    if (b.loopTicks == 0 || bars == 0) {
      if (windowLen != 0) flushActiveNotesLocked();
      windowStart = 0;
      windowLen = 0;
    } else {
      uint32_t start = (startBar * barT) % b.loopTicks;
      uint32_t len = bars * barT;
      if (start + len > b.loopTicks) len = b.loopTicks - start;
      windowStart = start;
      windowLen = len;
      flushActiveNotesLocked();
    }
    stateDirty = true;
  }

  void resetCue() {
    PlayerLock lk(playerMutex);
    if (cueOffset != 0 || windowLen != 0) flushActiveNotesLocked();
    cueOffset = 0;
    windowStart = 0;
    windowLen = 0;
    stateDirty = true;
  }

  bool isLoopWindowActive() const { return windowLen != 0; }
  uint32_t loopWindowStartBar() const {
    uint32_t barT = slots[activeIdx].barTicks ? slots[activeIdx].barTicks : 96U;
    return windowStart / barT;
  }

  bool isLoaded() const { return initialized && slots[activeIdx].loopTicks > 0; }
  bool isMuted() const { return muted; }
  bool isTransposeFollow() const { return transposeFollow; }
  bool isSwapPending() const { return pendingSwap; }
  const char* pieceName() const { return slots[activeIdx].name; }

  bool consumeDirty() {
    bool d = stateDirty;
    stateDirty = false;
    return d;
  }

  StatusSnapshot snapshot() {
    StatusSnapshot s;
    PlayerLock lk(playerMutex);
    const LoopBuffer& b = slots[activeIdx];
    s.loaded          = initialized && (b.loopTicks > 0);
    s.muted           = muted;
    s.transposeFollow = transposeFollow;
    s.swapPending     = pendingSwap;
    s.usingPsram      = inPsram;
    std::strncpy(s.name, b.name, NAME_CAP - 1);
    s.name[NAME_CAP - 1] = '\0';
    s.bpm             = b.bpm;
    s.ppqn            = b.ppqn;
    s.barTicks        = b.barTicks ? b.barTicks : 96;
    s.loopTicks       = b.loopTicks;
    s.eventCount      = b.eventCount;
    s.initCount       = b.initCount;
    s.capacity        = static_cast<uint32_t>(capacity);
    s.playTick        = lastLoopTick;
    s.currentBar      = s.barTicks ? (lastLoopTick / s.barTicks) : 0;
    s.totalBars       = (b.loopTicks && s.barTicks) ? ((b.loopTicks + s.barTicks - 1U) / s.barTicks) : 0;
    return s;
  }

  // --- mc::ClockListener (called inside MasterClock::clockMutex on 24 PPQN timer) ---
  void onClockStart() override {
    PlayerLock lk(playerMutex);
    lastClockTick = 0;
    lastLoopTick = 0;
    playCursor = 0;
    if (pendingSwap) {
      flushActiveNotesLocked();
      activeIdx = static_cast<uint8_t>(1U - activeIdx);
      pendingSwap = false;
      stateDirty = true;
    }
    if (slots[activeIdx].loopTicks > 0 && !muted) {
      emitInitLocked(slots[activeIdx]);
    }
  }

  void onClockStop() override {
    PlayerLock lk(playerMutex);
    flushActiveNotesLocked();
    playCursor = 0;
    lastLoopTick = 0;
    if (pendingSwap) {
      activeIdx = static_cast<uint8_t>(1U - activeIdx);
      pendingSwap = false;
    }
    stateDirty = true;
  }

  void onClockTick(uint32_t tick) override {
    PlayerLock lk(playerMutex);
    lastClockTick = tick;

    // 1. Check quantized hot-swap before firing events on this tick
    bool justSwapped = false;
    if (pendingSwap) {
      const LoopBuffer& cur = slots[activeIdx];
      uint32_t barT = cur.barTicks ? cur.barTicks : 96U;
      bool atBoundary = (cur.loopTicks == 0) ||
                        (pendingSwapMode == LoopSwapMode::Immediate) ||
                        (pendingSwapMode == LoopSwapMode::Bar  && (tick % barT) == 0) ||
                        (pendingSwapMode == LoopSwapMode::Loop && (tick % cur.loopTicks) == 0);
      if (atBoundary) {
        flushActiveNotesLocked();
        activeIdx = static_cast<uint8_t>(1U - activeIdx);
        clearCueLocked();
        pendingSwap = false;
        if (!muted) emitInitLocked(slots[activeIdx]);
        realignCursorLocked(tick);
        justSwapped = true;
        stateDirty = true;
      }
    }

    const LoopBuffer& buf = slots[activeIdx];
    if (buf.loopTicks == 0 || buf.eventCount == 0 || !buf.events) return;

    uint32_t loopTick = positionForTick(tick, buf);
    if (!justSwapped && tick > 0 && loopTick <= lastLoopTick) {
      // Wrapping a performance loop window cuts notes whose note-offs lie beyond the window
      if (windowLen != 0) flushActiveNotesLocked();
      playCursor = 0;
    }
    lastLoopTick = loopTick;

    // Advance cursor up to loopTick (handles jump/realign safely)
    while (playCursor < buf.eventCount && buf.events[playCursor].tick < loopTick) {
      ++playCursor;
    }
    while (playCursor < buf.eventCount && buf.events[playCursor].tick == loopTick) {
      if (!muted) {
        emitEventLocked(buf.events[playCursor]);
      }
      ++playCursor;
    }
  }

private:
  struct ActiveNote {
    uint8_t bus        = 0;
    uint8_t ch         = 1;
    uint8_t origNote   = 0;
    uint8_t playedNote = 0;
    bool    active     = false;
  };

  struct PlayerLock {
#ifdef ARDUINO
    SemaphoreHandle_t m;
    explicit PlayerLock(SemaphoreHandle_t mtx) : m(mtx) {
      if (m) xSemaphoreTakeRecursive(m, portMAX_DELAY);
    }
    ~PlayerLock() {
      if (m) xSemaphoreGiveRecursive(m);
    }
#else
    explicit PlayerLock(void*) {}
#endif
  };

  LoopMidiSink& sink;
  TransposeEngine* transpose = nullptr;

#ifdef ARDUINO
  SemaphoreHandle_t playerMutex  = nullptr;
  SemaphoreHandle_t stagingMutex = nullptr;
#else
  void* playerMutex = nullptr;
#endif

  LoopBuffer slots[2];
  size_t     capacity = 0;
  bool       initialized = false;
  bool       inPsram = false;

  volatile uint8_t      activeIdx       = 0;
  volatile bool         pendingSwap     = false;
  volatile LoopSwapMode pendingSwapMode = LoopSwapMode::Bar;
  volatile bool         muted           = false;
  volatile bool         transposeFollow = true;
  volatile bool         stateDirty      = false;

  uint32_t playCursor    = 0;
  uint32_t cueOffset     = 0; // Bar-aligned playhead offset on top of the master clock
  uint32_t windowStart   = 0; // Performance loop window in ticks (windowLen == 0 = off)
  uint32_t windowLen     = 0;
  uint32_t lastClockTick = 0;
  uint32_t lastLoopTick  = 0;

  // Stuck-note & pitch-bend safety state (zero heap)
  ActiveNote activeNotes[ACTIVE_NOTE_CAP] = {};
  uint32_t   noteBitmap[MAX_BUSES][16][4] = {}; // Fallback 128-bit mask per (bus, ch)
  uint16_t   bentChMask[MAX_BUSES]        = {}; // Bitmask of channels (0..15) with non-center bend

  static uint8_t eventOrderPriority(uint8_t status, uint8_t d2) {
    uint8_t t = status & 0xF0;
    if (t == 0x80 || (t == 0x90 && d2 == 0)) return 0; // NoteOff first (clean retrigger)
    if (t == 0xC0) return 1;                           // Program Change
    if (t == 0xB0) return 2;                           // CC
    if (t == 0xE0) return 3;                           // Pitch Bend before NoteOn
    if (t == 0x90) return 4;                           // NoteOn last
    return 5;
  }

  void setBit(uint8_t bus, uint8_t ch, uint8_t note) {
    uint8_t b = loopBus(bus);
    uint8_t c = static_cast<uint8_t>((ch - 1) & 0x0F);
    uint8_t n = note & 0x7F;
    noteBitmap[b][c][n >> 5] |= (1UL << (n & 31));
  }

  void clearBit(uint8_t bus, uint8_t ch, uint8_t note) {
    uint8_t b = loopBus(bus);
    uint8_t c = static_cast<uint8_t>((ch - 1) & 0x0F);
    uint8_t n = note & 0x7F;
    noteBitmap[b][c][n >> 5] &= ~(1UL << (n & 31));
  }

  bool getBit(uint8_t bus, uint8_t ch, uint8_t note) const {
    uint8_t b = loopBus(bus);
    uint8_t c = static_cast<uint8_t>((ch - 1) & 0x0F);
    uint8_t n = note & 0x7F;
    return (noteBitmap[b][c][n >> 5] & (1UL << (n & 31))) != 0;
  }

  void clearCueLocked() {
    cueOffset = 0;
    windowStart = 0;
    windowLen = 0;
  }

  uint32_t positionForTick(uint32_t tick, const LoopBuffer& buf) const {
    uint32_t t = tick + cueOffset;
    if (windowLen != 0 && windowStart + windowLen <= buf.loopTicks) {
      return windowStart + (t % windowLen);
    }
    return t % buf.loopTicks;
  }

  void realignCursorLocked(uint32_t tick) {
    const LoopBuffer& buf = slots[activeIdx];
    if (buf.loopTicks == 0 || buf.eventCount == 0 || !buf.events) {
      playCursor = 0;
      lastLoopTick = 0;
      return;
    }
    uint32_t target = positionForTick(tick, buf);
    lastLoopTick = target;
    // Binary search first event with tick >= target
    uint32_t lo = 0, hi = buf.eventCount;
    while (lo < hi) {
      uint32_t mid = lo + ((hi - lo) >> 1);
      if (buf.events[mid].tick < target) lo = mid + 1;
      else hi = mid;
    }
    playCursor = lo;
  }

  void emitInitLocked(const LoopBuffer& buf) {
    for (uint16_t i = 0; i < buf.initCount; ++i) {
      const auto& m = buf.initMsgs[i];
      MidiMsg msg = {0, m.status, m.data1, m.data2};
      sink.sendLoopMidi(m.bus, msg);
    }
  }

  void emitEventLocked(const LoopEvent& ev) {
    uint8_t bus = loopBus(ev.bus);
    uint8_t t = ev.status & 0xF0;
    uint8_t ch = static_cast<uint8_t>((ev.status & 0x0F) + 1);

    if (t == 0x90 && ev.data2 > 0) {
      uint8_t origNote = ev.data1 & 0x7F;
      uint8_t playedNote = origNote;
      if (transpose && transposeFollow && ch != 10) {
        playedNote = transpose->transform(origNote, true, true);
      }

      // If same (bus, ch, origNote) is already sounding, cleanly release its previous playedNote first
      int freeSlot = -1;
      for (size_t i = 0; i < ACTIVE_NOTE_CAP; ++i) {
        if (activeNotes[i].active) {
          if (activeNotes[i].bus == bus && activeNotes[i].ch == ch && activeNotes[i].origNote == origNote) {
            sink.sendLoopMidi(bus, MidiMsg::noteOff(ch, activeNotes[i].playedNote, 0));
            clearBit(bus, ch, activeNotes[i].playedNote);
            activeNotes[i].active = false;
            freeSlot = static_cast<int>(i);
            break;
          }
        } else if (freeSlot < 0) {
          freeSlot = static_cast<int>(i);
        }
      }

      sink.sendLoopMidi(bus, MidiMsg::noteOn(ch, playedNote, ev.data2 & 0x7F));
      setBit(bus, ch, playedNote);
      if (freeSlot >= 0) {
        activeNotes[freeSlot] = {bus, ch, origNote, playedNote, true};
      }
      return;
    }

    if (t == 0x80 || (t == 0x90 && ev.data2 == 0)) {
      uint8_t origNote = ev.data1 & 0x7F;
      uint8_t vel = ev.data2 & 0x7F;
      for (size_t i = 0; i < ACTIVE_NOTE_CAP; ++i) {
        if (activeNotes[i].active &&
            activeNotes[i].bus == bus &&
            activeNotes[i].ch == ch &&
            activeNotes[i].origNote == origNote) {
          uint8_t playedNote = activeNotes[i].playedNote;
          activeNotes[i].active = false;
          clearBit(bus, ch, playedNote);
          sink.sendLoopMidi(bus, MidiMsg::noteOff(ch, playedNote, vel));
          return;
        }
      }
      // Fallback if >64 simultaneous voices overflowed table
      if (getBit(bus, ch, origNote)) {
        clearBit(bus, ch, origNote);
        sink.sendLoopMidi(bus, MidiMsg::noteOff(ch, origNote, vel));
      }
      return;
    }

    if (t == 0xE0) {
      // Track non-center pitch bend so stop/mute/swap recenters cleanly
      uint16_t bend14 = static_cast<uint16_t>((ev.data1 & 0x7F) | ((ev.data2 & 0x7F) << 7));
      uint16_t bit = static_cast<uint16_t>(1U << ((ch - 1) & 0x0F));
      if (bend14 == 8192U) bentChMask[bus] &= static_cast<uint16_t>(~bit);
      else                 bentChMask[bus] |= bit;
    }

    MidiMsg msg = {0, ev.status, static_cast<uint8_t>(ev.data1 & 0x7F), static_cast<uint8_t>(ev.data2 & 0x7F)};
    sink.sendLoopMidi(bus, msg);
  }

  void flushActiveNotesLocked() {
    // 1. Release all tracked active notes
    for (size_t i = 0; i < ACTIVE_NOTE_CAP; ++i) {
      if (activeNotes[i].active) {
        sink.sendLoopMidi(activeNotes[i].bus,
                          MidiMsg::noteOff(activeNotes[i].ch, activeNotes[i].playedNote, 0));
        clearBit(activeNotes[i].bus, activeNotes[i].ch, activeNotes[i].playedNote);
        activeNotes[i].active = false;
      }
    }

    // 2. Scan fallback bitmap for any overflowed notes
    for (uint8_t b = 0; b < MAX_BUSES; ++b) {
      for (uint8_t c = 0; c < 16; ++c) {
        for (uint8_t w = 0; w < 4; ++w) {
          uint32_t bits = noteBitmap[b][c][w];
          if (!bits) continue;
          noteBitmap[b][c][w] = 0;
          for (uint8_t bit = 0; bit < 32; ++bit) {
            if (bits & (1UL << bit)) {
              uint8_t note = static_cast<uint8_t>((w << 5) | bit);
              sink.sendLoopMidi(b, MidiMsg::noteOff(static_cast<uint8_t>(c + 1), note, 0));
            }
          }
        }
      }
    }

    // 3. Recenter pitch bend on any channel that was bent
    for (uint8_t b = 0; b < MAX_BUSES; ++b) {
      uint16_t mask = bentChMask[b];
      if (!mask) continue;
      bentChMask[b] = 0;
      for (uint8_t c = 0; c < 16; ++c) {
        if (mask & (1U << c)) {
          sink.sendLoopMidi(b, MidiMsg::pitchBend(static_cast<uint8_t>(c + 1), 0x00, 0x40));
        }
      }
    }
  }
};

} // namespace mc
