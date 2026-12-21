#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>

#include "meter.h"

// A realtime task's governor, pure: it reads the meter's windows (meter.h) and sheds load before the output
// breaks up, then gives it back once there is room again. What it sheds is the device's: steps, each a way to
// play cheaper (fewer notes of a voice, drums thinned, a tail choked, a lower rate), tried in the order they
// were added; a step sheds again and again until it says it can't (its act returns false), then the next one
// is tried. They are given back in the reverse order, one at a time.
//
//   shed     a window late (an underrun): one step, every window while it stays late; its mean over `shedAbove`
//            of the budget: one step, then `settle` windows to see what it bought (its cost, learnt: the load before less the load after, at most `maxCost`)
//   restore  `restoreAfter` windows in a row with the load plus the last step's cost under `restoreBelow`;
//            a step shed again soon after it came back waits twice as long the next time (up to 8 times)
//
// Its health, for a screen or a log: Late while an underrun is recent, Strained while the load is high or a
// step is shed, Ok otherwise. Runs on the writer's task (the steps' acts run there too); the host reads the
// rest from any task. `automatic` off holds what is shed (a probe measures without it moving).
namespace mc::rt {

enum class Health : uint8_t { Ok, Strained, Late };

inline const char* healthWord(Health h) {
  return h == Health::Late ? "late" : h == Health::Strained ? "strained" : "ok";
}

class Governor {
public:
  using Act = std::function<bool(bool shed)>;  // shed (true) or give back (false); false: nothing to do
  struct Policy {
    float shedAbove = 0.9f;        // of the budget, a window's mean
    float restoreBelow = 0.7f;     // the load plus the step's cost, to give it back
    float strainAbove = 0.8f;      // Strained from here
    uint32_t settle = 2;           // windows after a shed before another
    uint32_t restoreAfter = 16;    // calm windows before a step comes back
    uint32_t lateHold = 8;         // windows Late shows after an underrun
    float maxCost = 0.3f;          // what a step is believed to cost at most (the load falls for other reasons too)
  };
  static constexpr int STEPS = 8, DEPTH = 24;

  Policy policy;
  volatile bool automatic = true;

  // The steps, before the writer starts; -1 past STEPS
  int add(const char* name, Act act) {
    if (count_ >= STEPS) return -1;
    steps_[count_] = {name, std::move(act)};
    return count_++;
  }

  // A closed window (on the writer's task). True when a step was shed or given back.
  bool window(const Window& w) {
    const float load = w.load();
    last_ = load;
    ++windows_;
    if (w.underruns) underruns_ = underruns_ + w.underruns, lateFor_ = policy.lateHold;
    else if (lateFor_) --lateFor_;
    // what the last shed bought, once it settled
    if (learnIn_ && --learnIn_ == 0 && depth_ > 0) {
      const float c = loadAtShed_ - load;
      cost_[depth_ - 1] = c < 0 ? 0 : c > policy.maxCost ? policy.maxCost : c;
    }
    const bool settling = settleFor_ > 0;
    if (settleFor_) --settleFor_;
    // what another task asked for (ask()), done here on the writer's
    const int want = asked_;
    asked_ = 0;
    bool changed = want > 0 ? shed(load) : want == -1 ? restore() : false;
    if (want < -1) changed = depth_ > 0, restoreAll();
    health_ = lateFor_ ? Health::Late : (load > policy.strainAbove || depth_ > 0) ? Health::Strained : Health::Ok;
    if (changed || !automatic) return changed;
    if (w.underruns || (load > policy.shedAbove && !settling)) {  // (late: no waiting to see what the last one bought)
      calm_ = 0;
      return shed(load);
    }
    if (depth_ == 0) return false;
    if (load + cost_[depth_ - 1] < policy.restoreBelow) ++calm_;
    else calm_ = 0;
    if (calm_ < policy.restoreAfter * backoff_[depth_ - 1]) return false;
    calm_ = 0;
    return restore();
  }

  // From another task (a console): +1 shed a step, -1 give one back, -2 give all back; done at the next window
  void ask(int what) { asked_ = what; }

  // Sheds the next step now (true: one was), on the writer's task
  bool shed(float loadNow = 0) {
    if (depth_ >= DEPTH) return false;
    for (int s = 0; s < count_; ++s) {
      if (!steps_[s].act || !steps_[s].act(true)) continue;
      // shed again soon after it came back: it waits longer to come back next time
      if (restoredAt_[depth_] && windows_ - restoredAt_[depth_] < policy.restoreAfter * 2 && backoff_[depth_] < 8) backoff_[depth_] *= 2;
      stack_[depth_] = static_cast<int8_t>(s);
      cost_[depth_] = 0;
      ++depth_;
      ++sheds_;
      loadAtShed_ = loadNow;
      learnIn_ = policy.settle;
      settleFor_ = policy.settle;
      std::snprintf(change_, sizeof(change_), "shed %s at %d%%", steps_[s].name, static_cast<int>(loadNow * 100 + 0.5f));
      return true;
    }
    return false;
  }
  // Gives the last shed step back now (true: one was), on the writer's task
  bool restore() {
    if (depth_ == 0) return false;
    const int s = stack_[--depth_];
    restoredAt_[depth_] = windows_;
    if (steps_[s].act) steps_[s].act(false);
    ++restores_;
    std::snprintf(change_, sizeof(change_), "gave back %s at %d%%", steps_[s].name, static_cast<int>(last_ * 100 + 0.5f));
    return true;
  }
  void restoreAll() {
    while (restore()) {
    }
  }

  Health health() const { return health_; }
  int depth() const { return depth_; }       // steps shed now
  int count() const { return count_; }
  const char* stepName(int s) const { return s >= 0 && s < count_ ? steps_[s].name : ""; }
  // how many times step s is shed now
  int shedOf(int s) const {
    int n = 0;
    for (int d = 0; d < depth_; ++d) n += stack_[d] == s;
    return n;
  }
  float load() const { return last_; }       // the last window's
  uint32_t underruns() const { return underruns_; }
  uint32_t sheds() const { return sheds_; }
  uint32_t restores() const { return restores_; }
  const char* lastChange() const { return change_; }  // "" before any

private:
  struct Step {
    const char* name = "";
    Act act;
  };
  Step steps_[STEPS];
  int count_ = 0;
  int8_t stack_[DEPTH] = {};
  float cost_[DEPTH] = {};
  uint32_t backoff_[DEPTH] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
  uint32_t restoredAt_[DEPTH] = {};
  volatile int depth_ = 0;
  uint32_t windows_ = 0, calm_ = 0, settleFor_ = 0, learnIn_ = 0, lateFor_ = 0;
  float loadAtShed_ = 0;
  volatile float last_ = 0;
  volatile Health health_ = Health::Ok;
  volatile uint32_t underruns_ = 0, sheds_ = 0, restores_ = 0;
  volatile int asked_ = 0;
  char change_[48] = "";
};

}  // namespace mc::rt
