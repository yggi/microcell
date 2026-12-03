#pragma once
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <microcell/clock.h>
#include <microcell/event_loop.h>
#include <microcell/params.h>

#ifdef ARDUINO
  #include <Arduino.h>
  #include <LittleFS.h>
  #include <esp_heap_caps.h>
  #include <microcell/log.h>
  #include "gm_names.h"
  #include "midi_router.h"
#endif

// Parsed free() binding from a pushed cells loop JSON payload.
struct CellsFreeBinding {
  char    targetId[32] = "";   // Non-empty -> existing mc::ParamRegistry ID (e.g. "sam.rev_lvl")
  char    label[24]    = "";   // Label for dynamic MIDI-CC slot (cells.f0..cells.f7)
  uint8_t bus          = 0;    // 0=A, 1=B, 2=C, 3=A+C
  uint8_t ch           = 1;    // 1..16
  uint8_t cc           = 74;   // Target outbound MIDI CC
  uint8_t midiCc       = 0xFF; // Optional inbound MIDI CC learn/bind (0..127, 0xFF=unbound)
  int32_t minVal       = 0;
  int32_t maxVal       = 127;
  int32_t value        = 64;
};

struct CellsParseResult {
  static constexpr size_t MAX_FREES = 16;

  bool             ok             = false;
  char             error[64]      = "";
  mc::LoopSwapMode swapMode       = mc::LoopSwapMode::Bar;
  bool             hasBpm         = false;
  bool             applyBpm       = true;
  bool             saveToFlash    = false;
  uint32_t         droppedEvents  = 0;
  size_t           freeCount      = 0;
  CellsFreeBinding frees[MAX_FREES];
};

// Zero-heap, minimal cursor JSON parser for the compact cells-loop/v1 payload.
// Format:
//   {"v":1,"name":"...","bpm":120,"ppqn":24,"barTicks":96,"loopTicks":384,
//    "swap":"bar","applyBpm":true,"save":false,
//    "init":[[bus,st,d1,d2],...],
//    "events":[[tick,bus,st,d1,d2],...],
//    "frees":[{"id":"sam.rev_lvl","val":50},{"label":"Cut","bus":0,"ch":1,"cc":74,"val":80,"min":0,"max":127,"midiCc":21}]}
class CellsLoopJsonParser {
public:
  static bool parse(const char* src, size_t len,
                    mc::EventLoopPlayer::LoopBuffer& dst,
                    uint32_t eventCap,
                    CellsParseResult& out) {
    out = CellsParseResult{};
    if (!src || len == 0) {
      setErr(out, "Empty payload");
      return false;
    }

    Cursor c{src, src + len};
    c.skipWs();
    if (!c.consume('{')) {
      setErr(out, "Expected JSON object");
      return false;
    }

    while (!c.eof()) {
      c.skipWs();
      if (c.consume('}')) break;

      char key[24];
      if (!c.readString(key, sizeof(key))) {
        setErr(out, "Expected object key");
        return false;
      }
      c.skipWs();
      if (!c.consume(':')) {
        setErr(out, "Expected ':'");
        return false;
      }
      c.skipWs();

      if (std::strcmp(key, "name") == 0) {
        char nameBuf[mc::EventLoopPlayer::NAME_CAP];
        if (!c.readString(nameBuf, sizeof(nameBuf))) { setErr(out, "Bad name"); return false; }
        dst.setName(nameBuf);
      } else if (std::strcmp(key, "bpm") == 0) {
        int32_t v = 120;
        if (!c.readInt(v)) { setErr(out, "Bad bpm"); return false; }
        dst.bpm = static_cast<uint16_t>(v < 40 ? 40 : (v > 240 ? 240 : v));
        out.hasBpm = true;
      } else if (std::strcmp(key, "ppqn") == 0) {
        int32_t v = 24;
        if (!c.readInt(v)) { setErr(out, "Bad ppqn"); return false; }
        dst.ppqn = static_cast<uint16_t>(v > 0 ? v : 24);
      } else if (std::strcmp(key, "barTicks") == 0) {
        int32_t v = 96;
        if (!c.readInt(v)) { setErr(out, "Bad barTicks"); return false; }
        dst.barTicks = static_cast<uint32_t>(v > 0 ? v : 96);
      } else if (std::strcmp(key, "loopTicks") == 0) {
        int32_t v = 0;
        if (!c.readInt(v)) { setErr(out, "Bad loopTicks"); return false; }
        dst.loopTicks = static_cast<uint32_t>(v > 0 ? v : 0);
      } else if (std::strcmp(key, "swap") == 0) {
        char sBuf[16];
        if (!c.readString(sBuf, sizeof(sBuf))) { setErr(out, "Bad swap"); return false; }
        if (std::strcmp(sBuf, "immediate") == 0) out.swapMode = mc::LoopSwapMode::Immediate;
        else if (std::strcmp(sBuf, "loop") == 0) out.swapMode = mc::LoopSwapMode::Loop;
        else out.swapMode = mc::LoopSwapMode::Bar;
      } else if (std::strcmp(key, "applyBpm") == 0) {
        if (!c.readBool(out.applyBpm)) { setErr(out, "Bad applyBpm"); return false; }
      } else if (std::strcmp(key, "save") == 0) {
        if (!c.readBool(out.saveToFlash)) { setErr(out, "Bad save"); return false; }
      } else if (std::strcmp(key, "init") == 0) {
        if (!parseInitArray(c, dst)) { setErr(out, "Bad init array"); return false; }
      } else if (std::strcmp(key, "events") == 0) {
        if (!parseEventArray(c, dst, eventCap, out.droppedEvents)) { setErr(out, "Bad events array"); return false; }
      } else if (std::strcmp(key, "frees") == 0) {
        if (!parseFreesArray(c, out)) { setErr(out, "Bad frees array"); return false; }
      } else {
        if (!c.skipValue()) { setErr(out, "Malformed value"); return false; }
      }

      c.skipWs();
      if (c.consume(',')) continue;
      if (c.consume('}')) break;
      setErr(out, "Expected ',' or '}'");
      return false;
    }

    if (dst.loopTicks == 0) {
      setErr(out, "loopTicks must be > 0");
      return false;
    }
    if (dst.name[0] == '\0') {
      dst.setName("cells");
    }
    out.ok = true;
    return true;
  }

private:
  struct Cursor {
    const char* p;
    const char* end;

    bool eof() const { return p >= end; }

    void skipWs() {
      while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    }

    bool consume(char ch) {
      if (p < end && *p == ch) { ++p; return true; }
      return false;
    }

    bool readString(char* out, size_t cap) {
      if (!consume('"')) return false;
      size_t n = 0;
      while (p < end) {
        char ch = *p++;
        if (ch == '"') {
          if (cap > 0) out[n] = '\0';
          return true;
        }
        if (ch == '\\' && p < end) {
          char esc = *p++;
          if (esc == 'n') ch = '\n';
          else if (esc == 't') ch = '\t';
          else ch = esc;
        }
        if (cap > 0 && n + 1 < cap) {
          out[n++] = ch;
        }
      }
      return false;
    }

    bool readInt(int32_t& outVal) {
      skipWs();
      if (eof()) return false;
      bool neg = false;
      if (*p == '-') { neg = true; ++p; }
      if (eof() || !std::isdigit(static_cast<unsigned char>(*p))) return false;
      int64_t acc = 0;
      while (!eof() && std::isdigit(static_cast<unsigned char>(*p))) {
        acc = acc * 10 + (*p - '0');
        ++p;
      }
      // Tolerate fractional decimals (e.g. 120.5 -> truncate/round safely)
      if (!eof() && *p == '.') {
        ++p;
        if (!eof() && std::isdigit(static_cast<unsigned char>(*p)) && (*p >= '5')) acc += 1;
        while (!eof() && std::isdigit(static_cast<unsigned char>(*p))) ++p;
      }
      outVal = static_cast<int32_t>(neg ? -acc : acc);
      return true;
    }

    bool readBool(bool& outVal) {
      skipWs();
      if (end - p >= 4 && std::memcmp(p, "true", 4) == 0) { p += 4; outVal = true; return true; }
      if (end - p >= 5 && std::memcmp(p, "false", 5) == 0) { p += 5; outVal = false; return true; }
      int32_t iv = 0;
      if (readInt(iv)) { outVal = (iv != 0); return true; }
      return false;
    }

    bool skipValue() {
      skipWs();
      if (eof()) return false;
      char ch = *p;
      if (ch == '"') {
        char dummy[4];
        return readString(dummy, sizeof(dummy));
      }
      if (ch == '{') {
        ++p;
        while (!eof()) {
          skipWs();
          if (consume('}')) return true;
          char k[4];
          if (!readString(k, sizeof(k))) return false;
          skipWs();
          if (!consume(':')) return false;
          if (!skipValue()) return false;
          skipWs();
          if (consume(',')) continue;
          if (consume('}')) return true;
          return false;
        }
        return false;
      }
      if (ch == '[') {
        ++p;
        while (!eof()) {
          skipWs();
          if (consume(']')) return true;
          if (!skipValue()) return false;
          skipWs();
          if (consume(',')) continue;
          if (consume(']')) return true;
          return false;
        }
        return false;
      }
      while (!eof() && *p != ',' && *p != '}' && *p != ']' &&
             *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        ++p;
      }
      return true;
    }
  };

  static void setErr(CellsParseResult& out, const char* msg) {
    std::strncpy(out.error, msg, sizeof(out.error) - 1);
    out.error[sizeof(out.error) - 1] = '\0';
  }

  static bool parseInitArray(Cursor& c, mc::EventLoopPlayer::LoopBuffer& dst) {
    if (!c.consume('[')) return false;
    while (!c.eof()) {
      c.skipWs();
      if (c.consume(']')) return true;
      if (!c.consume('[')) return false;
      int32_t v[4] = {0, 0, 0, 0};
      for (int i = 0; i < 4; ++i) {
        if (!c.readInt(v[i])) return false;
        c.skipWs();
        if (i < 3) {
          if (!c.consume(',')) return false;
        }
      }
      if (!c.consume(']')) return false;
      dst.addInit(static_cast<uint8_t>(v[0]), static_cast<uint8_t>(v[1]),
                  static_cast<uint8_t>(v[2]), static_cast<uint8_t>(v[3]));
      c.skipWs();
      if (c.consume(',')) continue;
      if (c.consume(']')) return true;
      return false;
    }
    return false;
  }

  static bool parseEventArray(Cursor& c, mc::EventLoopPlayer::LoopBuffer& dst,
                              uint32_t cap, uint32_t& dropped) {
    if (!c.consume('[')) return false;
    while (!c.eof()) {
      c.skipWs();
      if (c.consume(']')) return true;
      if (!c.consume('[')) return false;
      int32_t v[5] = {0, 0, 0, 0, 0};
      for (int i = 0; i < 5; ++i) {
        if (!c.readInt(v[i])) return false;
        c.skipWs();
        if (i < 4) {
          if (!c.consume(',')) return false;
        }
      }
      if (!c.consume(']')) return false;
      uint32_t tick = v[0] > 0 ? static_cast<uint32_t>(v[0]) : 0U;
      if (!dst.addEvent(tick, static_cast<uint8_t>(v[1]), static_cast<uint8_t>(v[2]),
                        static_cast<uint8_t>(v[3]), static_cast<uint8_t>(v[4]), cap)) {
        ++dropped;
      }
      c.skipWs();
      if (c.consume(',')) continue;
      if (c.consume(']')) return true;
      return false;
    }
    return false;
  }

  static bool parseFreesArray(Cursor& c, CellsParseResult& out) {
    if (!c.consume('[')) return false;
    while (!c.eof()) {
      c.skipWs();
      if (c.consume(']')) return true;
      if (!c.consume('{')) return false;
      CellsFreeBinding fb;
      while (!c.eof()) {
        c.skipWs();
        if (c.consume('}')) break;
        char k[20];
        if (!c.readString(k, sizeof(k))) return false;
        c.skipWs();
        if (!c.consume(':')) return false;
        c.skipWs();

        int32_t iv = 0;
        if (std::strcmp(k, "id") == 0) {
          if (!c.readString(fb.targetId, sizeof(fb.targetId))) return false;
        } else if (std::strcmp(k, "label") == 0) {
          if (!c.readString(fb.label, sizeof(fb.label))) return false;
        } else if (std::strcmp(k, "bus") == 0) {
          if (!c.readInt(iv)) return false;
          fb.bus = static_cast<uint8_t>(iv & 0x03);
        } else if (std::strcmp(k, "ch") == 0) {
          if (!c.readInt(iv)) return false;
          fb.ch = static_cast<uint8_t>(iv < 1 ? 1 : (iv > 16 ? 16 : iv));
        } else if (std::strcmp(k, "cc") == 0) {
          if (!c.readInt(iv)) return false;
          fb.cc = static_cast<uint8_t>(iv & 0x7F);
        } else if (std::strcmp(k, "midiCc") == 0) {
          if (!c.readInt(iv)) return false;
          fb.midiCc = (iv >= 0 && iv <= 127) ? static_cast<uint8_t>(iv) : 0xFF;
        } else if (std::strcmp(k, "min") == 0) {
          if (!c.readInt(fb.minVal)) return false;
        } else if (std::strcmp(k, "max") == 0) {
          if (!c.readInt(fb.maxVal)) return false;
        } else if (std::strcmp(k, "val") == 0) {
          if (!c.readInt(fb.value)) return false;
        } else {
          if (!c.skipValue()) return false;
        }
        c.skipWs();
        if (c.consume(',')) continue;
        if (c.consume('}')) break;
        return false;
      }
      if (out.freeCount < CellsParseResult::MAX_FREES) {
        out.frees[out.freeCount++] = fb;
      }
      c.skipWs();
      if (c.consume(',')) continue;
      if (c.consume(']')) return true;
      return false;
    }
    return false;
  }
};

#ifdef ARDUINO

// Connects mc::EventLoopPlayer to atom-companion's MidiRouter, mc::ParamRegistry (free() slots),
// and LittleFS persistence (/cells_loop.bin on the existing 1.5 MB spiffs partition).
class CellsBridge : public mc::LoopMidiSink {
public:
  static constexpr size_t MAX_DYNAMIC_FREES = 8;
  static constexpr const char* SAVE_PATH    = "/cells_loop.bin";
  static constexpr uint32_t FILE_MAGIC      = 0x31564C43UL; // "CLV1"

  CellsBridge(mc::MasterClock& clockRef, MidiRouter& routerRef,
              mc::TransposeEngine& trRef, mc::ParamRegistry& paramsRef)
      : clock(clockRef), router(routerRef), params(paramsRef), player(*this, &trRef) {}

  bool begin() {
    bool ok = player.begin(mc::EventLoopPlayer::MAX_EVENTS);
    fsReady = LittleFS.begin(true);
    if (fsReady) {
      hasSavedFile = LittleFS.exists(SAVE_PATH);
      if (hasSavedFile) {
        if (loadFromFlash()) {
          mc::logPrintf("Cells loop restored from flash: %s", player.pieceName());
        }
      }
    } else {
      mc::logPrintf("CellsBridge: LittleFS mount failed");
    }
    return ok;
  }

  mc::EventLoopPlayer& loopPlayer() { return player; }
  const mc::EventLoopPlayer& loopPlayer() const { return player; }
  bool isSavedOnFlash() const { return hasSavedFile; }

  // Register cells.mute, cells.transpose, and 8 reusable dynamic CC free() param slots.
  void registerParams() {
    params.addBool("cells.mute", "Cells Loop Mute", "Cells", this,
      [](void* c) -> int32_t { return static_cast<CellsBridge*>(c)->player.isMuted() ? 1 : 0; },
      [](void* c, int32_t v) { static_cast<CellsBridge*>(c)->player.setMuted(v != 0); });

    params.addBool("cells.transpose", "Cells Transpose", "Cells", this,
      [](void* c) -> int32_t { return static_cast<CellsBridge*>(c)->player.isTransposeFollow() ? 1 : 0; },
      [](void* c, int32_t v) { static_cast<CellsBridge*>(c)->player.setTransposeFollow(v != 0); });

    static const char* const FREE_IDS[MAX_DYNAMIC_FREES] = {
      "cells.f0", "cells.f1", "cells.f2", "cells.f3",
      "cells.f4", "cells.f5", "cells.f6", "cells.f7"
    };
    for (size_t i = 0; i < MAX_DYNAMIC_FREES; ++i) {
      freeSlots[i].bridge = this;
      freeSlots[i].label[0] = '\0';
      freeSlotParamIdx[i] = static_cast<int>(params.size());
      params.addInt(
        FREE_IDS[i], freeSlots[i].label, "Cells free()", 0, 127, &freeSlots[i],
        [](void* ctx) -> int32_t { return static_cast<DynamicFreeSlot*>(ctx)->value; },
        [](void* ctx, int32_t v) {
          auto* slot = static_cast<DynamicFreeSlot*>(ctx);
          slot->value = v;
          if (slot->bridge && slot->active) {
            slot->bridge->emitFreeSlotCc(*slot);
          }
        });
    }
  }

  // mc::LoopMidiSink (called on RT 24 PPQN timer under MasterClock::clockMutex -> playerMutex)
  void sendLoopMidi(uint8_t busRaw, const mc::MidiMsg& msg) override {
    BusRoute bus = (busRaw <= 3) ? static_cast<BusRoute>(busRaw) : BusRoute::BusA_Sam;
    uint8_t t = msg.type();
    uint8_t ch = msg.channel();

    switch (t) {
      case 0x90:
        if (msg.data2 > 0) router.noteOn(bus, ch, msg.data1, msg.data2);
        else               router.noteOff(bus, ch, msg.data1, 0);
        break;
      case 0x80:
        router.noteOff(bus, ch, msg.data1, msg.data2);
        break;
      case 0xB0:
        // Never send CC 0 Bank Select to SAM2695 Ch 10 Rhythm
        if (ch == 10 && msg.data1 == 0 && (bus == BusRoute::BusA_Sam || bus == BusRoute::BusA_And_C)) {
          if (bus == BusRoute::BusA_And_C) router.cc(BusRoute::BusC_Ext, ch, 0, msg.data2);
          return;
        }
        router.cc(bus, ch, msg.data1, msg.data2);
        break;
      case 0xC0:
        if (ch == 10 && (bus == BusRoute::BusA_Sam || bus == BusRoute::BusA_And_C)) {
          router.setProgram(BusRoute::BusA_Sam, 10, 0, gm::sanitizeDrumKit(msg.data1));
          if (bus == BusRoute::BusA_And_C) router.setProgram(BusRoute::BusC_Ext, 10, 0, msg.data1);
        } else {
          router.setProgram(bus, ch, 0, msg.data1);
        }
        break;
      case 0xD0:
        router.channelPressure(bus, ch, msg.data1);
        break;
      case 0xE0:
        router.pitchBend(bus, ch, msg.data1, msg.data2);
        break;
      default:
        break;
    }
  }

  // Parse compact JSON loop into PSRAM staging buffer, commit swap, apply free() params, and optionally save.
  bool ingestLoopJson(const char* data, size_t len, CellsParseResult& res) {
    auto* st = player.acquireStaging();
    if (!st) {
      std::strncpy(res.error, "Player not initialized", sizeof(res.error) - 1);
      return false;
    }
    if (!CellsLoopJsonParser::parse(data, len, *st, player.eventCapacity(), res)) {
      player.releaseStagingAbort();
      return false;
    }

    uint16_t pieceBpm = st->bpm;
    char pieceNameCopy[mc::EventLoopPlayer::NAME_CAP];
    std::strncpy(pieceNameCopy, st->name, sizeof(pieceNameCopy) - 1);
    pieceNameCopy[sizeof(pieceNameCopy) - 1] = '\0';
    uint32_t evCount = st->eventCount;
    uint32_t loopT = st->loopTicks;

    if (!player.commitStaging(res.swapMode, clock.isPlaying())) {
      std::strncpy(res.error, "Commit failed", sizeof(res.error) - 1);
      return false;
    }

    if (res.hasBpm && res.applyBpm) {
      clock.setBpm(pieceBpm);
    }

    applyFreeBindings(res);

    if (res.saveToFlash) {
      saveToFlash();
    }

    std::strncpy(lastPushedName, pieceNameCopy, sizeof(lastPushedName) - 1);
    lastPushedName[sizeof(lastPushedName) - 1] = '\0';
    pushPopupPending = true;

    mc::logPrintf("Cells loop loaded: %s (%lu ev, %lu ticks, %u BPM)",
                  pieceNameCopy, static_cast<unsigned long>(evCount),
                  static_cast<unsigned long>(loopT), pieceBpm);
    return true;
  }

  void clearLoop() {
    player.clear();
    clearDynamicFreeSlots();
    mc::logPrintf("Cells loop cleared");
  }

  // Persist active loop to LittleFS strictly outside clockMutex/playerMutex.
  bool saveToFlash() {
    if (!fsReady || !player.isLoaded()) return false;

    const uint32_t cap = player.eventCapacity();
    auto* tmpEvents = static_cast<mc::LoopEvent*>(
        heap_caps_malloc(cap * sizeof(mc::LoopEvent), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!tmpEvents) {
      tmpEvents = static_cast<mc::LoopEvent*>(heap_caps_malloc(cap * sizeof(mc::LoopEvent), MALLOC_CAP_8BIT));
    }
    if (!tmpEvents) return false;

    mc::EventLoopPlayer::LoopBuffer hdr;
    bool copied = player.copyActiveTo(hdr, tmpEvents, cap);
    if (!copied) {
      heap_caps_free(tmpEvents);
      return false;
    }

    DiskHeader dh{};
    dh.magic      = FILE_MAGIC;
    dh.version    = 1;
    dh.bpm        = hdr.bpm;
    dh.ppqn       = hdr.ppqn;
    dh.barTicks   = hdr.barTicks;
    dh.loopTicks  = hdr.loopTicks;
    dh.initCount  = hdr.initCount;
    dh.eventCount = hdr.eventCount;
    dh.flags      = (player.isTransposeFollow() ? 1U : 0U);
    std::strncpy(dh.name, hdr.name, sizeof(dh.name) - 1);

    uint32_t crc = crc32Update(0xFFFFFFFFUL, reinterpret_cast<const uint8_t*>(hdr.initMsgs),
                               hdr.initCount * sizeof(mc::LoopInitMsg));
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(tmpEvents),
                      hdr.eventCount * sizeof(mc::LoopEvent));
    dh.crc32 = ~crc;

    File f = LittleFS.open(SAVE_PATH, FILE_WRITE);
    bool ok = false;
    if (f) {
      size_t w1 = f.write(reinterpret_cast<const uint8_t*>(&dh), sizeof(dh));
      size_t w2 = hdr.initCount ? f.write(reinterpret_cast<const uint8_t*>(hdr.initMsgs),
                                          hdr.initCount * sizeof(mc::LoopInitMsg)) : 0;
      size_t w3 = hdr.eventCount ? f.write(reinterpret_cast<const uint8_t*>(tmpEvents),
                                           hdr.eventCount * sizeof(mc::LoopEvent)) : 0;
      f.close();
      ok = (w1 == sizeof(dh)) &&
           (w2 == hdr.initCount * sizeof(mc::LoopInitMsg)) &&
           (w3 == hdr.eventCount * sizeof(mc::LoopEvent));
    }

    heap_caps_free(tmpEvents);
    if (ok) {
      hasSavedFile = true;
      mc::logPrintf("Cells loop saved to flash (%lu ev)", static_cast<unsigned long>(hdr.eventCount));
    } else {
      mc::logPrintf("Cells loop flash save failed");
    }
    return ok;
  }

  bool loadFromFlash() {
    if (!fsReady || !LittleFS.exists(SAVE_PATH)) return false;
    File f = LittleFS.open(SAVE_PATH, FILE_READ);
    if (!f) return false;

    DiskHeader dh{};
    if (f.read(reinterpret_cast<uint8_t*>(&dh), sizeof(dh)) != sizeof(dh) ||
        dh.magic != FILE_MAGIC || dh.version != 1 ||
        dh.loopTicks == 0 || dh.initCount > mc::EventLoopPlayer::MAX_INIT_MSGS ||
        dh.eventCount > player.eventCapacity()) {
      f.close();
      return false;
    }

    auto* st = player.acquireStaging();
    if (!st) { f.close(); return false; }

    st->setName(dh.name);
    st->bpm        = dh.bpm;
    st->ppqn       = dh.ppqn;
    st->barTicks   = dh.barTicks;
    st->loopTicks  = dh.loopTicks;
    st->initCount  = dh.initCount;
    st->eventCount = dh.eventCount;

    bool readOk = true;
    if (dh.initCount > 0) {
      readOk = (f.read(reinterpret_cast<uint8_t*>(st->initMsgs),
                       dh.initCount * sizeof(mc::LoopInitMsg)) == dh.initCount * sizeof(mc::LoopInitMsg));
    }
    if (readOk && dh.eventCount > 0) {
      readOk = (f.read(reinterpret_cast<uint8_t*>(st->events),
                       dh.eventCount * sizeof(mc::LoopEvent)) == dh.eventCount * sizeof(mc::LoopEvent));
    }
    f.close();

    if (!readOk) {
      player.releaseStagingAbort();
      return false;
    }

    uint32_t crc = crc32Update(0xFFFFFFFFUL, reinterpret_cast<const uint8_t*>(st->initMsgs),
                               dh.initCount * sizeof(mc::LoopInitMsg));
    crc = crc32Update(crc, reinterpret_cast<const uint8_t*>(st->events),
                      dh.eventCount * sizeof(mc::LoopEvent));
    if ((~crc) != dh.crc32) {
      player.releaseStagingAbort();
      mc::logPrintf("Cells flash CRC mismatch");
      return false;
    }

    player.setTransposeFollow((dh.flags & 1U) != 0);
    if (!player.commitStaging(mc::LoopSwapMode::Immediate, clock.isPlaying())) {
      return false;
    }
    if (dh.bpm >= 40 && dh.bpm <= 240) {
      clock.setBpm(dh.bpm);
    }
    hasSavedFile = true;
    return true;
  }

  bool deleteFlashSlot() {
    if (!fsReady) return false;
    if (LittleFS.exists(SAVE_PATH)) {
      LittleFS.remove(SAVE_PATH);
    }
    hasSavedFile = false;
    return true;
  }

  bool consumePushPopup(char* outName, size_t cap) {
    if (!pushPopupPending) return false;
    pushPopupPending = false;
    std::strncpy(outName, lastPushedName, cap - 1);
    outName[cap - 1] = '\0';
    return true;
  }

  void appendStatusJson(String& out) {
    auto s = player.snapshot();
    out += "{\"loaded\":"; out += s.loaded ? "true" : "false";
    out += ",\"name\":\""; mc::ParamRegistry::appendJsonEscaped(out, s.name);
    out += "\",\"bpm\":"; out += String(s.bpm);
    out += ",\"ppqn\":"; out += String(s.ppqn);
    out += ",\"barTicks\":"; out += String(s.barTicks);
    out += ",\"loopTicks\":"; out += String(s.loopTicks);
    out += ",\"events\":"; out += String(s.eventCount);
    out += ",\"inits\":"; out += String(s.initCount);
    out += ",\"cap\":"; out += String(s.capacity);
    out += ",\"playTick\":"; out += String(s.playTick);
    out += ",\"bar\":"; out += String(s.currentBar);
    out += ",\"bars\":"; out += String(s.totalBars);
    out += ",\"muted\":"; out += s.muted ? "true" : "false";
    out += ",\"transpose\":"; out += s.transposeFollow ? "true" : "false";
    out += ",\"swapPending\":"; out += s.swapPending ? "true" : "false";
    out += ",\"psram\":"; out += s.usingPsram ? "true" : "false";
    out += ",\"saved\":"; out += hasSavedFile ? "true" : "false";
    out += '}';
  }

private:
  struct DynamicFreeSlot {
    CellsBridge* bridge    = nullptr;
    bool         active    = false;
    char         label[24] = "";
    uint8_t      bus       = 0;
    uint8_t      ch        = 1;
    uint8_t      cc        = 74;
    int32_t      minVal    = 0;
    int32_t      maxVal    = 127;
    int32_t      value     = 64;
  };

  struct DiskHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t bpm;
    uint16_t ppqn;
    uint16_t initCount;
    uint32_t barTicks;
    uint32_t loopTicks;
    uint32_t eventCount;
    uint32_t flags;
    uint32_t crc32;
    char     name[mc::EventLoopPlayer::NAME_CAP];
  };

  mc::MasterClock&    clock;
  MidiRouter&         router;
  mc::ParamRegistry&  params;
  mc::EventLoopPlayer player;

  DynamicFreeSlot freeSlots[MAX_DYNAMIC_FREES];
  int             freeSlotParamIdx[MAX_DYNAMIC_FREES] = {-1, -1, -1, -1, -1, -1, -1, -1};

  bool          fsReady          = false;
  volatile bool hasSavedFile     = false;
  volatile bool pushPopupPending = false;
  char          lastPushedName[mc::EventLoopPlayer::NAME_CAP] = "";

  static uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
      crc ^= data[i];
      for (int b = 0; b < 8; ++b) {
        crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
      }
    }
    return crc;
  }

  void clearDynamicFreeSlots() {
    for (size_t i = 0; i < MAX_DYNAMIC_FREES; ++i) {
      freeSlots[i].active = false;
      freeSlots[i].label[0] = '\0';
      int pIdx = freeSlotParamIdx[i];
      if (pIdx >= 0 && static_cast<size_t>(pIdx) < params.size()) {
        params.at(static_cast<size_t>(pIdx)).midiCc = 0xFF;
      }
    }
  }

  void emitFreeSlotCc(const DynamicFreeSlot& slot) {
    int32_t span = slot.maxVal - slot.minVal;
    uint8_t v7 = (span > 0)
        ? static_cast<uint8_t>(constrain(((slot.value - slot.minVal) * 127L + span / 2) / span, 0L, 127L))
        : static_cast<uint8_t>(constrain(slot.value, 0L, 127L));
    BusRoute bus = (slot.bus <= 3) ? static_cast<BusRoute>(slot.bus) : BusRoute::BusA_Sam;
    router.cc(bus, slot.ch, slot.cc, v7);
  }

  void applyFreeBindings(const CellsParseResult& res) {
    clearDynamicFreeSlots();
    size_t dynIdx = 0;
    for (size_t i = 0; i < res.freeCount; ++i) {
      const auto& fb = res.frees[i];
      if (fb.targetId[0] != '\0') {
        params.setById(fb.targetId, fb.value);
        if (fb.midiCc <= 127) {
          params.bindCc(fb.targetId, fb.midiCc, 0);
        }
      } else if (fb.label[0] != '\0' && dynIdx < MAX_DYNAMIC_FREES) {
        auto& slot = freeSlots[dynIdx];
        std::strncpy(slot.label, fb.label, sizeof(slot.label) - 1);
        slot.label[sizeof(slot.label) - 1] = '\0';
        slot.bus    = fb.bus;
        slot.ch     = fb.ch;
        slot.cc     = fb.cc;
        slot.minVal = fb.minVal;
        slot.maxVal = (fb.maxVal > fb.minVal) ? fb.maxVal : (fb.minVal + 127);
        slot.value  = constrain(fb.value, slot.minVal, slot.maxVal);
        slot.active = true;

        int pIdx = freeSlotParamIdx[dynIdx];
        if (pIdx >= 0 && static_cast<size_t>(pIdx) < params.size()) {
          auto& pd = params.at(static_cast<size_t>(pIdx));
          pd.minVal = slot.minVal;
          pd.maxVal = slot.maxVal;
          pd.midiCc = fb.midiCc;
          pd.midiCh = 0;
        }
        emitFreeSlotCc(slot);
        ++dynIdx;
      }
    }
  }
};

#endif // ARDUINO
