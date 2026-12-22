#pragma once
#include <cmath>
#include <cstdint>

// The beat on the audio's own timeline: 24 ticks a quarter note, each at a frame of the engine stage's (port.h), at a
// tempo of the device's own or following the MIDI clock a host sends. What plays by it is told each tick a little ahead,
// so it can be queued for its exact frame whatever the task that asks is doing (Port::put). Pure, and one task's.
namespace mc::engine {

// Time read on one core as frames of the audio on the other. The stage says how many frames it has rendered, a block at
// a time; the microseconds between say where in the block a moment falls. The steps are averaged out, about half a block
// behind the newest.
class FrameTime {
public:
  void begin(uint32_t rate) { perUs = rate / 1e6, seen = false; }

  // Now, as frames since the start: `rendered` the stage's clock (it may wrap; this doesn't), `us` the time it was read
  double at(uint32_t rendered, uint64_t us) {
    if (!seen) return seen = true, last = rendered, frames = rendered, lastUs = us, now = static_cast<double>(frames);
    frames += static_cast<int32_t>(rendered - last), last = rendered;
    now += static_cast<double>(us - lastUs) * perUs, lastUs = us;
    const double off = static_cast<double>(frames) - now;
    now += std::fabs(off) > FAR ? off : off / SLOW;  // (far: the audio stood still, or this wasn't asked for long)
    return now;
  }
  // The frames rendered, as at() counts them
  int64_t rendered() const { return frames; }

private:
  static constexpr double SLOW = 256, FAR = 1024;
  bool seen = false;
  uint32_t last = 0;
  int64_t frames = 0;
  uint64_t lastUs = 0;
  double now = 0, perUs = 0.048;
};

class Beat {
public:
  static constexpr uint32_t PER_BEAT = 24;

  // `early`: how many frames before a host's tick its own is due, for what the sound still waits in after the stage
  void begin(uint32_t r, double early = 0) { *this = Beat(), rate = r, ahead = early, own = framesAt(120); }

  // Its own tempo, from the next tick on
  void setBpm(double bpm) { own = framesAt(bpm < 1 ? 1 : bpm); }
  // Whose it is; a change stops it
  void follow(bool host) {
    if (host != hosts) hosts = host, running_ = false;
  }
  bool following() const { return hosts; }
  bool running() const { return running_; }
  // The ticks told since the start
  uint32_t ticks() const { return tick; }
  // The tempo it goes at: the host's as heard, 0 before two of its ticks
  double bpm() const { return hosts ? (locked() ? rate * 60.0 / (PER_BEAT * period) : 0) : rate * 60.0 / (PER_BEAT * own); }

  // Its own, from `frame`; nothing while it follows a host
  void start(double frame) {
    if (!hosts) running_ = true, tick = 0, next = frame;
  }
  void stop() { running_ = false; }

  // ---- what the host sends, at the frame it was heard
  void hostStart() {
    if (hosts) running_ = true, tick = due = 0;
  }
  void hostContinue() {
    if (hosts) running_ = true;
  }
  void hostStop() {
    if (hosts) running_ = false;
  }
  // A clock message. Its times wander (a USB frame, the host's own tasks): each is weighed against where the line
  // through the ones before says it would be, fully at first, by a thirty-second's share later.
  void hostTick(double frame) {
    if (running_ && hosts) ++due;
    if (heard == 0) return void((heard = 1, est = frame));
    const double wait = frame - est;
    if (heard == 1) return void((heard = 2, period = wait, est = frame));
    const double err = wait - period;
    if (std::fabs(err) > period / 4) return void((heard = 1, est = frame));  // (another tempo, or it had stopped: anew)
    const double n = heard < MOST ? heard++ : MOST;
    est += period + err * 2 * (2 * n + 1) / ((n + 1) * (n + 2));
    period += err * 6 / ((n + 1) * (n + 2));
    if (heard >= MOST) {
      worst = std::fabs(err) > worst ? std::fabs(err) : worst;
      squares += err * err, ++counted;
    }
  }
  // How far the host's ticks fell from where they were expected, in frames, since the last look
  struct Wander {
    uint32_t ticks = 0;
    double mean = 0, worst = 0;  // (the mean of the squares, its root)
  };
  Wander takeWander() {
    const Wander w{counted, counted ? std::sqrt(squares / counted) : 0, worst};
    squares = worst = 0, counted = 0;
    return w;
  }

  // Every tick due before `until` that wasn't told yet: `f(tick, frame)`. A host's next tick is told before it is heard,
  // from its tempo so far, and never one more: where the host falls silent, so does this.
  template <typename F>
  void take(double now, double until, F&& f) {
    if (!running_) return;
    if (!hosts) {
      for (; next < until; next += own) f(tick++, next);
      return;
    }
    while (tick < due || (tick == due && locked() && now < est + period * 1.5)) {
      const double at = est + (static_cast<double>(tick) + 1 - due) * period - (locked() ? ahead : 0);
      if (at >= until) return;
      f(tick++, at);
    }
  }

private:
  static constexpr double MOST = 32;
  double rate = 48000, own = 1000, next = 0, ahead = 0;
  bool hosts = false, running_ = false;
  uint32_t tick = 0;  // the next to tell
  // The host's: the ticks heard since its start, how many the line rests on, the newest's place on it, and its slope
  uint32_t due = 0;
  double heard = 0, est = 0, period = 0;
  double squares = 0, worst = 0;
  uint32_t counted = 0;

  bool locked() const { return heard >= 2; }
  double framesAt(double bpm) const { return rate * 60.0 / (bpm * PER_BEAT); }
};

}  // namespace mc::engine
