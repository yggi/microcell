#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>

#include "console.h"

// A device's automated measurement, pure: a plan of steps, each a line of console commands (console.h: parts
// off and on, a fixture's notes, a clock), then a wait for the sound to settle, then a measured span; at the end a
// table, a row a step, each column's change from the plan's first step beside it. The device says what a span
// measures (its meters' reports, rt/meter.h): `start` as a span begins, `finish` as it ends, filling the columns'
// values (and printing what more it likes). Non-blocking: the device's loop ticks it.
//   probe [PLAN] [SETTLE_MS MEASURE_MS]   runs a plan (the first by default)
//   probe stop                            ends it, its teardown run
//   probes                                lists the plans
//   measure [MS]                          one span as things are, its row printed
// Rows go to the console as "<device> probe <plan> <label>: ..." so a script can read them.
// Part of microcell's realtime backbone (rt/): meter, governor, parts, console, probe, report.
namespace mc::rt {

class Probe {
public:
  static constexpr int MAX_PLANS = 8, MAX_STEPS = 32, MAX_COLUMNS = 8;
  struct Step {
    const char* label;
    const char* commands;  // console commands, ';' between them ("" for none)
  };
  struct Plan {
    const char* name = "";
    const char* what = "";
    const char* setup = "";     // run before its first step
    const char* teardown = "";  // run after its last (or a stop)
    const Step* steps = nullptr;
    int count = 0;
  };

  // The columns the device measures (names, a short word each), and its two hooks
  const char* columns[MAX_COLUMNS] = {};
  int columnCount = 0;
  std::function<void()> start;                                  // a span begins: reset what it measures
  std::function<void(const char* label, float* values)> finish;  // it ends: the columns' values
  uint32_t settleMs = 3000, measureMs = 5000;

  explicit Probe(Console& c) : c_(c) {}

  bool plan(const Plan& p) {
    if (plans_ >= MAX_PLANS || p.count < 1) return false;
    plan_[plans_] = p;
    if (plan_[plans_].count > MAX_STEPS) plan_[plans_].count = MAX_STEPS;
    ++plans_;
    return true;
  }

  void attach() {
    c_.add("probe", "[PLAN|stop] [SETTLE_MS MEASURE_MS]", "runs a measurement plan (probes lists them)", [this](const Console::Args& a) {
      if (a.is(1, "stop")) return stop();
      int p = 0;
      int next = 1;
      if (a.count > 1 && !isNumber(a[1])) {
        p = find(a[1]);
        next = 2;
        if (p < 0) return c_.printf("probe: no plan \"%s\" (probes lists them)", a[1]);
      }
      // (times given are this run's: the next plan runs at the defaults again)
      long settle = settleMs, measure = measureMs;
      if (!a.num(next, settle) || !a.num(next + 1, measure)) settle = settleMs, measure = measureMs;
      run(plan_[p], static_cast<uint32_t>(settle), static_cast<uint32_t>(measure));
    });
    c_.add("probes", "", "the measurement plans", [this](const Console::Args&) {
      for (int p = 0; p < plans_; ++p) c_.printf("probe %s: %d steps, %s", plan_[p].name, plan_[p].count, plan_[p].what);
    });
    c_.add("measure", "[MS]", "measures one span as things are", [this](const Console::Args& a) {
      long ms = measureMs;
      a.num(1, ms);
      single_ = {"now", ""};
      one_ = {"measure", "one span as things are", "", "", &single_, 1};
      run(one_, 0, static_cast<uint32_t>(ms));
    });
  }

  // From the device's loop
  void tick(uint32_t nowMs) {
    now_ = nowMs;
    if (!active_) return;
    if (phase_ == Phase::Settle && nowMs - since_ >= settle_) {
      if (start) start();
      phase_ = Phase::Measure, since_ = nowMs;
    } else if (phase_ == Phase::Measure && nowMs - since_ >= measure_) {
      float* v = values_[step_];
      for (int k = 0; k < MAX_COLUMNS; ++k) v[k] = 0;
      if (finish) finish(cur_->steps[step_].label, v);
      row(step_);
      if (++step_ >= cur_->count) return done(true);
      enter(nowMs);
    }
  }

  bool running() const { return active_; }
  const char* current() const { return active_ ? cur_->steps[step_].label : ""; }

  void stop() {
    if (active_) done(false);
  }

private:
  enum class Phase : uint8_t { Settle, Measure };

  static bool isNumber(const char* w) { return w[0] >= '0' && w[0] <= '9'; }
  int find(const char* name) const {
    for (int p = 0; p < plans_; ++p)
      if (std::strcmp(plan_[p].name, name) == 0) return p;
    return -1;
  }
  void run(const Plan& p, uint32_t settle, uint32_t measure) {
    if (active_) done(false);
    cur_ = &p;
    settle_ = settle, measure_ = measure;
    active_ = true;
    step_ = 0;
    c_.printf("probe %s: %d steps, %lu ms to settle and %lu measured each (about %lu s)", p.name, p.count,
              static_cast<unsigned long>(settle), static_cast<unsigned long>(measure),
              static_cast<unsigned long>((settle + measure) * static_cast<uint32_t>(p.count) / 1000));
    if (p.setup && p.setup[0]) c_.run(p.setup);
    enter(now_);
  }
  void enter(uint32_t nowMs) {
    const Step& s = cur_->steps[step_];
    if (s.commands && s.commands[0]) c_.run(s.commands);
    phase_ = Phase::Settle, since_ = nowMs;
    if (settle_ == 0) {
      if (start) start();
      phase_ = Phase::Measure;
    }
  }
  void row(int s) {
    char l[160];
    size_t n = 0;
    for (int k = 0; k < columnCount && n + 1 < sizeof(l); ++k) {
      const float v = values_[s][k], d = v - values_[0][k];
      n += static_cast<size_t>(s ? std::snprintf(l + n, sizeof(l) - n, "%s%s %.1f (%+.1f)", k ? ", " : "", columns[k], static_cast<double>(v), static_cast<double>(d))
                                 : std::snprintf(l + n, sizeof(l) - n, "%s%s %.1f", k ? ", " : "", columns[k], static_cast<double>(v)));
    }
    c_.printf("probe %s %s: %s", cur_->name, cur_->steps[s].label, l);
  }
  void done(bool whole) {
    active_ = false;
    if (whole && cur_->count > 1) {
      c_.printf("probe %s: done; each row's change is from its first step (%s)", cur_->name, cur_->steps[0].label);
      char l[160];
      size_t n = static_cast<size_t>(std::snprintf(l, sizeof(l), "%-20s", "step"));
      for (int k = 0; k < columnCount && n + 1 < sizeof(l); ++k) n += static_cast<size_t>(std::snprintf(l + n, sizeof(l) - n, " %16s", columns[k]));
      c_.printf("table %s", l);
      for (int s = 0; s < cur_->count; ++s) {
        n = static_cast<size_t>(std::snprintf(l, sizeof(l), "%-20s", cur_->steps[s].label));
        for (int k = 0; k < columnCount && n + 1 < sizeof(l); ++k)
          n += static_cast<size_t>(std::snprintf(l + n, sizeof(l) - n, " %8.1f %+7.1f", static_cast<double>(values_[s][k]),
                                                 static_cast<double>(values_[s][k] - values_[0][k])));
        c_.printf("table %s", l);
      }
    } else if (!whole) {
      c_.printf("probe %s: stopped at %s", cur_->name, cur_->steps[step_].label);
    }
    if (cur_->teardown && cur_->teardown[0]) c_.run(cur_->teardown);
  }

  Console& c_;
  Plan plan_[MAX_PLANS];
  int plans_ = 0;
  Step single_{"now", ""};
  Plan one_;
  const Plan* cur_ = nullptr;
  bool active_ = false;
  Phase phase_ = Phase::Settle;
  int step_ = 0;
  uint32_t now_ = 0, since_ = 0, settle_ = 0, measure_ = 0;
  float values_[MAX_STEPS][MAX_COLUMNS] = {};
};

}  // namespace mc::rt
