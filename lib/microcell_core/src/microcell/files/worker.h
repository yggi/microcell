#pragma once
// Work a task hands to another: a card's or a flash's reads and writes, which take tens of milliseconds, done away from
// the task that answers a host and plays the controller. One job at a time. Whoever gives it polls it from its own loop
// and does what follows there, so what the giver keeps is touched by the giver alone. Pure; a device's task is
// worker_esp.h.
#include <atomic>
#include <cstdint>
#include <functional>
#include <utility>

namespace mc::files {

class Job {
public:
  bool idle() const { return state.load(std::memory_order_acquire) == Idle; }
  // The giver's: what is done elsewhere, and what follows here once it is
  void set(std::function<void()> work, std::function<void()> after) {
    work_ = std::move(work), after_ = std::move(after);
    state.store(Given, std::memory_order_release);
  }
  // The giver's, each turn: what follows, once
  void poll() {
    if (state.load(std::memory_order_acquire) != Done) return;
    const std::function<void()> then = std::move(after_);
    work_ = nullptr, after_ = nullptr;
    state.store(Idle, std::memory_order_release);
    then();
  }
  // The worker's
  void run() {
    if (state.load(std::memory_order_acquire) != Given) return;
    work_();
    state.store(Done, std::memory_order_release);
  }

private:
  enum State : uint8_t { Idle, Given, Done };
  std::atomic<uint8_t> state{Idle};
  std::function<void()> work_, after_;
};

class Worker {
public:
  virtual ~Worker() = default;
  virtual void give(Job& job) = 0;  // job.run() called, now or on another task
};

// Where there is no task for it: done at once
class AtOnce : public Worker {
public:
  void give(Job& job) override { job.run(); }
};

}  // namespace mc::files
