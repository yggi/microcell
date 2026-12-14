#pragma once
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "../event_loop.h"

// A Cells loop as pushed to a device (cells-loop/v1, compact JSON), parsed into an EventLoopPlayer's
// staging buffer without a heap: its timing, its init and timed events on buses, its free() bindings.
// Pure. Moved here from companion (devices/companion/src/cells_bridge.h), its first user.
namespace mc::cells {

// Parsed free() binding from a pushed cells loop JSON payload.
struct FreeBinding {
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

struct ParseResult {
  static constexpr size_t MAX_FREES = 16;

  bool             ok             = false;
  char             error[64]      = "";
  mc::LoopSwapMode swapMode       = mc::LoopSwapMode::Bar;
  bool             hasBpm         = false;
  bool             applyBpm       = true;
  bool             saveToFlash    = false;
  uint32_t         droppedEvents  = 0;
  size_t           freeCount      = 0;
  FreeBinding frees[MAX_FREES];
};

// Zero-heap, minimal cursor JSON parser for the compact cells-loop/v1 payload.
// Format:
//   {"v":1,"name":"...","bpm":120,"ppqn":24,"barTicks":96,"loopTicks":384,
//    "swap":"bar","applyBpm":true,"save":false,
//    "init":[[bus,st,d1,d2],...],
//    "events":[[tick,bus,st,d1,d2],...],
//    "frees":[{"id":"sam.rev_lvl","val":50},{"label":"Cut","bus":0,"ch":1,"cc":74,"val":80,"min":0,"max":127,"midiCc":21}]}
class LoopJsonParser {
public:
  static bool parse(const char* src, size_t len,
                    mc::EventLoopPlayer::LoopBuffer& dst,
                    uint32_t eventCap,
                    ParseResult& out) {
    out = ParseResult{};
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

  static void setErr(ParseResult& out, const char* msg) {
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

  static bool parseFreesArray(Cursor& c, ParseResult& out) {
    if (!c.consume('[')) return false;
    while (!c.eof()) {
      c.skipWs();
      if (c.consume(']')) return true;
      if (!c.consume('{')) return false;
      FreeBinding fb;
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
      if (out.freeCount < ParseResult::MAX_FREES) {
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

}  // namespace mc::cells
