#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// A hardware test's bookkeeping, pure: how each check stands, and the lines the report prints.
// Moved from devices/fifth/src/checks.h @ 7eb0874 (fifth's bring-up spike), the device's name now a
// parameter of the report lines so every device's test speaks the same way:
//   "<device> check <id> <status>: <detail>"  and  "<device> summary 12 pass, 1 FAIL, 2 skipped, 1 open"
namespace mc::hwtest {

enum class Status : uint8_t {
  Untested = 0,  // not opened yet
  Running,       // opened, waiting for the hardware (or for you)
  Pass,
  Fail,
  Skipped,       // you said it doesn't apply to this unit (no card, nothing wired to it yet)
};

// How a check decides: by itself from what it reads, or by your word (you see or hear it).
enum class Verdict : uint8_t { Auto = 0, Yours };

struct CheckDecl {
  const char* id;     // stable, used in the report: "usb_host"
  const char* label;  // on screen: "USB-A host"
  const char* what;   // one line: what it proves
  Verdict verdict;
};

struct CheckState {
  Status status = Status::Untested;
  char detail[96] = "";  // what was read, in a line
  uint32_t changedMs = 0;
};

inline const char* statusWord(Status s) {
  switch (s) {
    case Status::Untested: return "untested";
    case Status::Running:  return "running";
    case Status::Pass:     return "pass";
    case Status::Fail:     return "FAIL";
    case Status::Skipped:  return "skipped";
  }
  return "?";
}

// Moves a check to a status; a pass or fail stays until retested, a running check only moves on.
// Returns true when something changed, so the caller prints a report line.
inline bool setStatus(CheckState& st, Status s, const char* detail, uint32_t nowMs) {
  const bool detailChanged = detail && std::strncmp(st.detail, detail, sizeof(st.detail) - 1) != 0;
  if (st.status == s && !detailChanged) return false;
  st.status = s;
  if (detail) {
    std::strncpy(st.detail, detail, sizeof(st.detail) - 1);
    st.detail[sizeof(st.detail) - 1] = '\0';
  }
  st.changedMs = nowMs;
  return true;
}

// Only the detail changes (a live reading), the status stays. True when it changed.
inline bool setDetail(CheckState& st, const char* detail) {
  if (!detail || std::strncmp(st.detail, detail, sizeof(st.detail) - 1) == 0) return false;
  std::strncpy(st.detail, detail, sizeof(st.detail) - 1);
  st.detail[sizeof(st.detail) - 1] = '\0';
  return true;
}

struct Tally {
  uint8_t pass = 0, fail = 0, skipped = 0, open = 0;
};

inline Tally tally(const CheckState* states, size_t n) {
  Tally t;
  for (size_t i = 0; i < n; ++i) {
    switch (states[i].status) {
      case Status::Pass: ++t.pass; break;
      case Status::Fail: ++t.fail; break;
      case Status::Skipped: ++t.skipped; break;
      default: ++t.open; break;
    }
  }
  return t;
}

// One report line: "fifth check usb_host pass: 2 devices, 1 MIDI (Launchkey Mini MK4) at 12 Mbit/s"
inline int reportLine(char* out, size_t cap, const char* device, const CheckDecl& d, const CheckState& st) {
  return std::snprintf(out, cap, "%s check %s %s%s%s", device, d.id, statusWord(st.status),
                       st.detail[0] ? ": " : "", st.detail);
}

// The summary line: "fifth summary 12 pass, 1 FAIL, 2 skipped, 1 open"
inline int summaryLine(char* out, size_t cap, const char* device, const Tally& t) {
  return std::snprintf(out, cap, "%s summary %u pass, %u FAIL, %u skipped, %u open", device, t.pass,
                       t.fail, t.skipped, t.open);
}

// A level, 0..1, as a bar of `width` cells for a text line: "[####------]".
inline void levelBar(char* out, size_t cap, float level, uint8_t width = 10) {
  if (cap < static_cast<size_t>(width) + 3) {
    if (cap) out[0] = '\0';
    return;
  }
  if (level < 0) level = 0;
  if (level > 1) level = 1;
  const uint8_t filled = static_cast<uint8_t>(level * width + 0.5f);
  out[0] = '[';
  for (uint8_t i = 0; i < width; ++i) out[1 + i] = i < filled ? '#' : '-';
  out[1 + width] = ']';
  out[2 + width] = '\0';
}

// Jitter of a periodic tick, in microseconds: the worst lateness and earliness against the period,
// and the mean absolute deviation. Pure, fed one timestamp at a time.
class JitterMeter {
public:
  void reset(uint32_t periodUs) {
    period = periodUs;
    last = 0;
    have = false;
    worst = 0;
    sumAbs = 0;
    count = 0;
  }
  void tick(int64_t nowUs) {
    if (have) {
      const int64_t dev = (nowUs - last) - static_cast<int64_t>(period);
      const int64_t a = dev < 0 ? -dev : dev;
      if (a > worst) worst = a;
      sumAbs += a;
      ++count;
    }
    last = nowUs;
    have = true;
  }
  uint32_t worstUs() const { return static_cast<uint32_t>(worst); }
  uint32_t meanUs() const { return count ? static_cast<uint32_t>(sumAbs / count) : 0; }
  uint32_t ticks() const { return count; }

private:
  uint32_t period = 1000;
  int64_t last = 0;
  bool have = false;
  int64_t worst = 0;
  int64_t sumAbs = 0;
  uint32_t count = 0;
};

}  // namespace mc::hwtest
