#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

// A realtime task's time, pure: its block (an audio task's DMA buffer, a screen's frame) timed against the
// block's budget, split into named sections (pads, reverb, a voice's layers; touch, drawing). The task that
// runs the blocks writes; another task reads, without a lock:
//   - a report since the last one (Report: each section's mean and worst a block, the blocks over budget,
//     the underruns, what the host was doing in the worst block), taken by asking the writer to hand over
//     its sums at its next block's end (take()); a task that times itself takes its own at once (takeNow());
//   - a short window closed by the writer every `windowBlocks` (Window), for a governor on the writer's side
//     (governor.h) to shed load before the sound breaks up.
// The clock is the host's (esp_timer_get_time on an ESP32), in microseconds; without one nothing is timed.
// Part of microcell's realtime backbone (rt/): meter, governor, parts, console, probe, report.
namespace mc::rt {

using Clock = uint64_t (*)();

struct Stat {
  uint64_t sumUs = 0;
  uint32_t worstUs = 0, count = 0;
  void add(uint32_t us) {
    sumUs += us;
    if (us > worstUs) worstUs = us;
    ++count;
  }
};

// The writer's closed window: what a governor reads
struct Window {
  uint32_t blocks = 0, meanUs = 0, worstUs = 0, budgetUs = 0;
  uint32_t over = 0;       // blocks longer than the budget
  uint32_t underruns = 0;  // the output's, in the window
  float load() const { return budgetUs ? static_cast<float>(meanUs) / static_cast<float>(budgetUs) : 0.0f; }
};

static constexpr size_t MAX_SECTIONS = 16;

struct Report {
  const char* name = "";
  uint32_t budgetUs = 0, blocks = 0, over = 0, underruns = 0;
  uint64_t spanUs = 0;  // the report's length in the host's time (0: no clock)
  Stat block;
  size_t sections = 0;
  const char* names[MAX_SECTIONS] = {};
  Stat section[MAX_SECTIONS];
  const char* worstWhile = nullptr;  // what the host said it was doing in the worst block
  bool answered = true;              // false: the writer ran no block to hand its sums over (stalled, or not started)

  uint32_t meanUs() const { return blocks ? static_cast<uint32_t>(block.sumUs / blocks) : 0; }
  float load() const { return budgetUs ? static_cast<float>(meanUs()) / static_cast<float>(budgetUs) : 0.0f; }
  // a section's mean a block (not a call: a section run twice a block counts both)
  uint32_t meanUs(size_t s) const { return blocks && s < sections ? static_cast<uint32_t>(section[s].sumUs / blocks) : 0; }
  // blocks a second over the span
  float rate() const { return spanUs ? static_cast<float>(blocks) * 1e6f / static_cast<float>(spanUs) : 0.0f; }
  int find(const char* n) const {
    for (size_t s = 0; s < sections; ++s)
      if (names[s] && std::strcmp(names[s], n) == 0) return static_cast<int>(s);
    return -1;
  }
};

template <size_t SECTIONS = MAX_SECTIONS> class Meter {
  static_assert(SECTIONS <= MAX_SECTIONS, "a meter's sections fit a report");

public:
  explicit Meter(const char* name = "", uint32_t budgetUs = 0, Clock clock = nullptr) : name_(name), budget_(budgetUs), clock_(clock) {}

  // Before the writer starts: the clock, the budget, the window's length and the sections (an index each, -1 past SECTIONS)
  void setClock(Clock c) { clock_ = c; }
  void setBudget(uint32_t us) { budget_ = us; }
  void setWindow(uint32_t blocks) { windowBlocks_ = blocks ? blocks : 1; }
  int add(const char* section) {
    if (count_ >= SECTIONS) return -1;
    names_[count_] = section;
    return static_cast<int>(count_++);
  }
  int find(const char* section) const {
    for (size_t s = 0; s < count_; ++s)
      if (std::strcmp(names_[s], section) == 0) return static_cast<int>(s);
    return -1;
  }
  size_t sections() const { return count_; }
  const char* sectionName(size_t s) const { return s < count_ ? names_[s] : ""; }
  const char* name() const { return name_; }
  uint32_t budget() const { return budget_; }
  bool timed() const { return clock_ != nullptr; }
  Clock clock() const { return clock_; }
  uint64_t now() const { return clock_ ? clock_() : 0; }

  // What the host is doing (another task may set it: "drawing", "saving"); kept with the worst block
  const char* volatile doing = "idle";

  // ---- the writer

  void blockStart() { t0_ = now(); }
  // A section's time, in this block
  void record(int s, uint32_t us) {
    if (s >= 0 && static_cast<size_t>(s) < count_) acc_.section[s].add(us);
  }
  // Times a section from here to the end of its scope
  class Scope {
  public:
    Scope(Meter& m, int s) : m_(m), s_(s), t_(m.now()) {}
    ~Scope() { m_.record(s_, static_cast<uint32_t>(m_.now() - t_)); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

  private:
    Meter& m_;
    int s_;
    uint64_t t_;
  };
  // The block's end: `underrunsTotal` is the output's count since it began (0 where there is none). Hands the sums
  // to a reader that asked; true when a window closed (window()).
  bool blockEnd(uint32_t underrunsTotal = 0) {
    const uint64_t t = now();
    const uint32_t us = static_cast<uint32_t>(t - t0_);
    // (counted from the first block: what the output lost before its task started is not a block's)
    if (!primed_) underrunsSeen_ = underrunsTotal, primed_ = true;
    const uint32_t late = underrunsTotal - underrunsSeen_;
    underrunsSeen_ = underrunsTotal;
    if (acc_.block.count == 0) acc_.since = t0_;
    acc_.block.add(us);
    acc_.underruns += late;
    if (budget_ && us > budget_) ++acc_.over;
    if (us >= acc_.block.worstUs) acc_.worstWhile = doing;
    win_.add(us);
    winUnderruns_ += late;
    if (budget_ && us > budget_) ++winOver_;
    if (asked_.load(std::memory_order_acquire) != handed_.load(std::memory_order_relaxed)) {
      fill(published_, acc_, t);
      acc_ = Acc{};
      handed_.store(asked_.load(std::memory_order_relaxed), std::memory_order_release);
    }
    if (win_.count < windowBlocks_) return false;
    window_.blocks = win_.count;
    window_.meanUs = static_cast<uint32_t>(win_.sumUs / win_.count);
    window_.worstUs = win_.worstUs;
    window_.budgetUs = budget_;
    window_.over = winOver_;
    window_.underruns = winUnderruns_;
    win_ = Stat{}, winOver_ = 0, winUnderruns_ = 0;
    return true;
  }
  // The window blockEnd() last closed
  const Window& window() const { return window_; }

  // ---- a reader on another task

  // Asks the writer for its sums and waits for them: `wait` (a short sleep) between looks, `tries` of them at most.
  // Without an answer (the writer stalled, or never started) the report says so (answered false) and holds nothing.
  bool take(Report& r, void (*wait)(), int tries = 50) {
    const uint32_t ticket = asked_.fetch_add(1, std::memory_order_acq_rel) + 1;
    for (int i = 0; i < tries && handed_.load(std::memory_order_acquire) != ticket; ++i)
      if (wait) wait();
    if (handed_.load(std::memory_order_acquire) != ticket) {
      r = Report{};
      named(r);
      r.answered = false;
      return false;
    }
    r = published_;
    return true;
  }
  // The writer's own report, taken at once (the writer and the reader the same task)
  Report takeNow() {
    Report r;
    fill(r, acc_, now());
    acc_ = Acc{};
    return r;
  }

private:
  struct Acc {
    Stat block;
    Stat section[SECTIONS];
    uint32_t over = 0, underruns = 0;
    uint64_t since = 0;
    const char* worstWhile = nullptr;
  };
  void named(Report& r) const {
    r.name = name_;
    r.budgetUs = budget_;
    r.sections = count_;
    for (size_t s = 0; s < count_; ++s) r.names[s] = names_[s];
  }
  void fill(Report& r, const Acc& a, uint64_t t) const {
    named(r);
    r.blocks = a.block.count;
    r.block = a.block;
    for (size_t s = 0; s < count_; ++s) r.section[s] = a.section[s];
    r.over = a.over;
    r.underruns = a.underruns;
    r.spanUs = a.block.count && t > a.since ? t - a.since : 0;
    r.worstWhile = a.worstWhile;
    r.answered = true;
  }

  const char* name_;
  uint32_t budget_ = 0;
  Clock clock_ = nullptr;
  const char* names_[SECTIONS] = {};
  size_t count_ = 0;
  uint64_t t0_ = 0;
  Acc acc_;
  Report published_;
  std::atomic<uint32_t> asked_{0}, handed_{0};
  uint32_t underrunsSeen_ = 0;
  bool primed_ = false;
  uint32_t windowBlocks_ = 256;
  Stat win_;
  uint32_t winOver_ = 0, winUnderruns_ = 0;
  Window window_;
};

}  // namespace mc::rt
