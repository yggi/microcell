#pragma once
// What a part's notes pass before its instrument: a processor of cells' in each of a device's parts, begun, renewed, built
// beside the one that plays and handed over, planned and played (Places). This only holds the places, one a part, and says
// who does what when; what a processor does with keys and ticks is processor.h's. The device gives it what it runs on
// (Host): its clock, its memory, a turn on its loader's task, its log, where it keeps what was there over a crash.
//
// Three tasks, the device's:
//   the loop      begins and ends them (service()), the reading done on the loader's task between two instruments
//   the planner   lays the notes ahead, a part at a time (plan(), in a loop of the device's, above its own loop)
//   the midi task plays: keys in, ticks in, notes to the part's port (note(), tick(), play())
// A piece changed for another while it plays: the next is built beside it, however long that takes, and then takes its
// place at the beat it is at. Another piece chosen while one runs waits for that to come round, and starts there from its
// own top. Where there is no room for two, the one that plays is given up first, and what is laid ahead of it plays on.
//
// Lifted from devices/protocell/src/processors.h @ 03640d0, the device's own calls made the Host's. Pure.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 5.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <new>
#include <string>
#include <type_traits>
#include <vector>

#include "../engine/port.h"
#include "processor.h"

namespace mc::cells::places {

// Whose turn it is with a part's piece
enum class State : uint8_t {
  Empty,     // the loop's: nothing there
  Building,  // the loader's task's
  Ready,     // the planner's
  Renewing,  // the planner's: more laid ahead, then the piece given up for the next, while the player plays on
  Waiting,   // the loop's: the player plays what is laid, the next piece is to be built
  Stopping,  // the midi task's: to let go what sounds
  Ending,    // the planner's: to give its memory back
};

// How many windows are laid ahead before a piece is given up for the next, no room being there for both: some 250 ms,
// and silence for as long as the build takes longer
inline constexpr int COVER = 6;

// The piece built beside the one that plays
enum class Beside : uint8_t {
  None,
  Built,   // the loop's: to be handed over, or not wanted any more
  Refused, // the loop's: it can't be played, `error` says why
  Tight,   // the loop's: no room for both
  Handed,  // the planner's: to take the other's place
};

struct Place {
  mc::cells::Processor* p = nullptr;  // in PSRAM, made at the start
  std::atomic<State> state{State::Empty};
  std::atomic<Beside> beside{Beside::None};
  std::atomic<bool> on{false};  // the midi task gives it keys and ticks
  uint16_t slot = 0;            // what is there, or was refused (controls.h processorSlot); the loop's
  bool renew = false;           // and it was written anew
  uint16_t next = 0;            // what is built beside it
  bool tight = false;           // no room for that: this one is given up first
  bool waits = false, goes = false;  // another is wanted, once this comes round; and that is near
  std::string name, error;      // why it isn't there: the loader's while Building
  uint32_t buildMs = 0, worstUs = 0, windows = 0;
  uint64_t us = 0;    // the planner's time since the last look
  uint32_t late = 0;  // windows laid after they were due
};
// What a device gives them:
//   static uint64_t nowUs();  static uint32_t millis();  static void log(const char* fmt, ...);
//   static void toPsram(bool);           where the memory a processor takes while built goes, and back
//   static bool roomLeft();              whether there is room past a built one for the notes it plays
//   static bool lend(void (*work)());    `work` on the loader's task, false where that is busy
//   static bool busy();                  the loader's task building an instrument
//   static void keep(int link, uint16_t slot);  what link `link` plays now, for the device to tell after a crash
//
// A part's notes may pass a chain of them, up to CHAIN, each one's notes the next one's keys, the last one's the part's
// instrument's (a link: part * CHAIN + its place in the chain). A link that plays nothing is passed over. What the loop
// begins, renews and ends is a link (service(), before(), the Host's keep()); what the midi task plays to is a part.
template <int PARTS, class H, int CHAIN = 1>
struct Places {
  static constexpr int LINKS = PARTS * CHAIN;
  static inline Place places[LINKS];  // each one's processor the device's, made at its start (`p`)
  static inline bool running = false;  // the device's planner runs step(): set by it once it does

  static inline bool on(int part) { return places[part].on.load(std::memory_order_acquire); }

  // A piece's bytecode and name: `find(slot, code)`, or `find(link, slot, code)` where the device's piece depends on the
  // link it is for (fifth's own steps of a track)
  template <typename Find>
  static std::string ask(Find& find, int link, uint16_t slot, std::vector<uint8_t>& code) {
    if constexpr (std::is_invocable_v<Find&, int, uint16_t, std::vector<uint8_t>&>) return find(link, slot, code);
    else return find(slot, code);
  }

  static inline int next = 0;  // the part the loader's task builds for, and the piece
  static inline std::vector<uint8_t> code;

  static inline void build() {
    Place& at = places[next];
    const uint32_t t0 = H::millis();
    H::toPsram(true);
    try {
      if (at.p->begin(code.data(), code.size())) {
        if (!H::roomLeft()) at.p->end(), at.error = "it needs more memory than there is";
      } else {
        at.error = at.p->error();
      }
    } catch (const std::bad_alloc&) {
      at.error = "it needs more memory than there is";
    }
    H::toPsram(false);
    at.buildMs = H::millis() - t0;
    if (!at.error.empty()) H::log("processor: %s: %s", at.name.c_str(), at.error.c_str());
    const bool fine = at.error.empty();
    if (fine) at.on.store(true, std::memory_order_release);
    at.state.store(fine ? State::Ready : on(next) ? State::Stopping : State::Empty, std::memory_order_release);
  }

  // The next piece built while the one there plays on
  static inline void buildBeside() {
    Place& at = places[next];
    const uint32_t t0 = H::millis();
    Beside got = Beside::Tight;
    std::string why;
    H::toPsram(true);
    try {
      if (!at.p->prepare(code.data(), code.size(), why)) got = Beside::Refused;
      else if (H::roomLeft()) got = Beside::Built;
    } catch (const std::bad_alloc&) {
    }
    if (got == Beside::Tight) at.p->discard();
    H::toPsram(false);
    at.buildMs = H::millis() - t0;
    if (got == Beside::Refused) at.error = why, H::log("processor: %s: %s", at.name.c_str(), why.c_str());
    at.beside.store(got, std::memory_order_release);
  }

  // The piece another took the place of, given back
  static inline void clear() { places[next].p->clear(); }

  // One piece of work, the most urgent first: a part about to run out of notes, then new keys, then the notes to come
  static inline bool plan() {
    using mc::cells::live::WINDOW;
    static int turn = 0;
    for (Place& at : places) {
      const State s = at.state.load(std::memory_order_acquire);
      const bool handed = s == State::Ready && at.beside.load(std::memory_order_acquire) == Beside::Handed;
      if (s != State::Ending && s != State::Renewing && !handed) continue;
      const long covers = at.p->covers();
      if (handed) {
        // (what is laid plays until the new one's first notes are there, or up to where that starts)
        if (at.p->ahead() < (covers < 0 ? 2 * WINDOW : covers) && at.p->lay()) return true;
        at.p->adopt();
        at.beside.store(Beside::None, std::memory_order_release);
        return true;
      }
      if (s == State::Renewing && at.p->ahead() < (covers < 0 ? COVER * WINDOW : covers) && at.p->lay()) return true;
      at.p->end();
      at.state.store(s == State::Ending ? State::Empty : State::Waiting, std::memory_order_release);
      return true;
    }
    for (int what = 0; what < 3; ++what)
      for (int k = 0; k < LINKS; ++k) {
        const int part = (turn + k) % LINKS;
        Place& at = places[part];
        if (at.state.load(std::memory_order_acquire) != State::Ready) continue;
        const long ahead = at.p->ahead();
        if (what == 0 ? ahead >= WINDOW : what == 1 ? !at.p->asked() : ahead >= 3 * WINDOW) continue;
        const uint64_t t0 = H::nowUs();
        if (!(what == 1 ? at.p->take() : at.p->lay())) continue;
        const uint32_t us = static_cast<uint32_t>(H::nowUs() - t0);
        at.us += us, ++at.windows, at.late += what == 0 && ahead < 0;
        if (us > at.worstUs) at.worstUs = us;
        turn = part + 1;
        return true;
      }
    return false;
  }

  // ---- the loop's: every part given the piece at the slot `wanted(part)` says (0: none), `find(slot, code)` its name and
  // its bytecode; one at a time, once no instrument is being built

  // A slot was written anew: taken up again wherever it plays
  static inline void renew(uint16_t slot) {
    for (Place& at : places) at.renew = at.renew || at.slot == slot || (at.beside.load(std::memory_order_acquire) != Beside::None && at.next == slot);
  }

  // The slot a part plays while another waits for its turn; else 0
  static inline uint16_t before(int part) {
    const Place& at = places[part];
    return at.waits || (at.beside.load(std::memory_order_acquire) != Beside::None && at.next != at.slot) ? at.slot : 0;
  }

  // A part that plays, and wants another piece or its own as it was written anew: built beside it, handed over once it is
  // there, another one only as the one there comes round. False: nothing here for it, or no room, the piece given up first.
  template <typename Find>
  static inline bool exchange(int part, uint16_t want, Find&& find) {
    Place& at = places[part];
    const Beside b = at.beside.load(std::memory_order_acquire);
    if (b == Beside::Handed) return true;
    const bool wants = want && (want != at.slot || at.renew);
    const auto drop = [&] {
      if (b == Beside::Built) at.p->discard();
      if (b == Beside::Refused) at.error.clear();
      at.beside.store(Beside::None, std::memory_order_release);
      if (at.waits) at.waits = false, at.p->turnNext(false);
      at.renew = at.next == at.slot;
      H::keep(part, at.slot);
    };
    if (b != Beside::None && (!wants || want != at.next || (at.renew && want != at.slot))) {
      drop();  // (wanted no more, or written anew while it waited)
      return want != 0;
    }
    if (!wants) return false;
    if (b == Beside::Tight) return at.tight = true, drop(), false;
    if (b == Beside::Refused) {
      at.slot = want, at.beside.store(Beside::None, std::memory_order_release);
      if (at.waits) at.waits = false, at.p->turnNext(false);
      at.state.store(State::Stopping, std::memory_order_release);
      return true;
    }
    if (b == Beside::None) {
      if (at.tight) return false;
      at.name = ask(find, part, want, code);
      if (code.empty()) return false;
      next = part, at.next = want, at.error.clear();
      H::keep(part, want);
      if (want == at.slot) at.renew = false;
      if (!H::lend(buildBeside)) at.renew = at.renew || want == at.slot;  // (the next turn)
      return true;
    }
    if (want != at.slot) {
      if (!at.waits) at.waits = true, at.p->turnNext(true);
      if (!at.p->turnsNow()) return true;
      at.p->turns(true), at.waits = false, at.slot = want;
    }
    at.beside.store(Beside::Handed, std::memory_order_release);
    return true;
  }

  template <typename Wanted, typename Find>
  static inline void service(Wanted&& wanted, Find&& find) {
    if (!running || H::busy()) return;
    for (Place& at : places) {
      if (at.state.load(std::memory_order_acquire) != State::Ready || at.beside.load(std::memory_order_acquire) != Beside::None || !at.p->spent()) continue;
      next = static_cast<int>(&at - places);
      if (H::lend(clear)) return;
    }
    for (int part = 0; part < LINKS; ++part) {
      Place& at = places[part];
      uint16_t want = wanted(part);
      const State s = at.state.load(std::memory_order_acquire);
      if (s == State::Ready && exchange(part, want, find)) {
        if (H::busy()) return;
        continue;
      }
      if (want && at.slot && want != at.slot && on(part) && !at.goes) {
        if (!at.waits) at.waits = true, at.p->turnNext(true);
        if (s == State::Ready && at.p->turnsNow()) at.goes = true, at.p->turns(true);
        else want = at.slot;
      } else if (at.waits && !at.goes) {  // (wanted no more, or nothing plays there now)
        at.waits = false, at.p->turnNext(false);
      }
      // (its piece given up for another, and then wanted again after all: built again)
      if (want == at.slot && !at.renew && s != State::Renewing && s != State::Waiting) continue;
      if (!want && (s == State::Empty || s == State::Ready || s == State::Waiting)) {
        at.slot = 0, at.renew = at.waits = at.goes = at.tight = false, at.error.clear();
        at.p->turnNext(false), at.p->turns(false);
        H::keep(part, 0);
        if (s != State::Empty) at.state.store(State::Stopping, std::memory_order_release);
        continue;
      }
      if (s == State::Ready) at.state.store(State::Renewing, std::memory_order_release);
      if (s != State::Empty && s != State::Waiting) continue;
      at.name = ask(find, part, want, code);
      at.slot = want, at.renew = false, at.error.clear();
      if (code.empty()) {
        at.error = "nothing was sent for it";
        if (s == State::Waiting) at.state.store(State::Stopping, std::memory_order_release);
        continue;
      }
      next = part;
      H::keep(part, want);
      at.state.store(State::Building, std::memory_order_release);
      if (!H::lend(build)) at.renew = true, at.state.store(s, std::memory_order_release);  // (the next turn)
      else at.waits = at.goes = at.tight = false;
      return;
    }
  }

  // ---- the midi task's

  // A note for its part, at its frame; a frame before the start: at once
  struct Put {
    mc::engine::Port& port;
    void operator()(const mc::MidiMsg& m, double frame) const {
      if (frame < 0) port.send(m);
      else port.put(m, static_cast<uint32_t>(std::llround(frame)));
    }
  };

  // The first link of a part's chain that plays, or -1: what its keys go to
  static inline int first(int part) {
    for (int k = part * CHAIN; k < (part + 1) * CHAIN; ++k)
      if (on(k)) return k;
    return -1;
  }
  static inline bool hand(mc::cells::Processor& p, const mc::MidiMsg& m) {
    if (m.isNoteOn()) return p.noteOn(m.data1, m.data2), true;
    if (m.isNoteOff()) return p.noteOff(m.data1);  // (one struck before it was there: the instrument's)
    return m.type() == 0xA0;  // (a key's pressure: that key doesn't sound)
  }
  // Another link's note, at its frame (one played at once, as a chain is let go: now)
  static inline void hand(mc::cells::Processor& p, const mc::MidiMsg& m, double frame) {
    if (frame < 0) hand(p, m);
    else if (m.isNoteOn()) p.noteOn(m.data1, m.data2, frame);
    else if (m.isNoteOff()) p.noteOff(m.data1, frame);
  }
  // A message for a part's instrument: true where its chain takes it instead
  static inline bool note(int part, const mc::MidiMsg& m) {
    const int k = first(part);
    return k >= 0 && hand(*places[k].p, m);
  }
  // How a link's processor is handed its keys from now on (the first of a chain's by the part's keys, a later one's by the
  // notes of the one before it)
  static inline void follow(int link, uint8_t run, uint8_t transpose) {
    if (on(link)) places[link].p->follow(static_cast<mc::cells::Processor::Run>(run), static_cast<mc::cells::Processor::Transpose>(transpose));
  }
  // Where a part's pattern is, in ticks since its top (its chain's first that plays); -1 while it stands
  static inline int32_t place(int part) {
    const int k = first(part);
    return k >= 0 ? places[k].p->heard() : -1;
  }
  // A key struck on the instrument itself, left to the hand for so many ticks
  static inline void leave(int part, uint8_t key, double ticks) {
    for (int k = part * CHAIN; k < (part + 1) * CHAIN; ++k)
      if (on(k)) places[k].p->leave(key, ticks);
  }
  static inline void letGo(int part) {
    for (int k = part * CHAIN; k < (part + 1) * CHAIN; ++k)
      if (on(k)) places[k].p->letGo();
  }
  static inline void tick(uint32_t n, double frame, double every) {
    for (int k = 0; k < LINKS; ++k)
      if (on(k)) places[k].p->tick(n, frame, every);
  }
  static inline uint32_t chained[PARTS] = {};  // of each part, the links that played at the last play()
  // Where a link's notes go: the next link of its chain that plays, as its keys, or the part's port
  struct Pass {
    mc::engine::Port& port;
    mc::cells::Processor* next;
    void operator()(const mc::MidiMsg& m, double frame) const {
      if (next) hand(*next, m, frame);
      else Put{port}(m, frame);
    }
  };
  // Every millisecond, after the clock: what is due before frame `until` played, `running` saying whether the clock is.
  // Each chain from its first link on, so that a note one plays is the next one's key before that plays. True while keys
  // are held that want the clock, all of whose first notes are there (the first link of each chain alone holds keys).
  static inline bool play(mc::engine::Port* ports, bool running, double until) {
    bool holding = false, set = true;
    for (int part = 0; part < PARTS; ++part) {
      // (a link that begins or ends between two: the keys the ones after it hold were another's notes, let go)
      uint32_t mask = 0;
      for (int k = 0; k < CHAIN; ++k) mask |= on(part * CHAIN + k) ? 1u << k : 0;
      if (mask != chained[part]) {
        for (int k = part * CHAIN; k < (part + 1) * CHAIN; ++k)
          if (on(k) && k != first(part)) places[k].p->letGo();
        chained[part] = mask;
      }
      for (int k = part * CHAIN; k < (part + 1) * CHAIN; ++k) {
        Place& at = places[k];
        if (!on(k)) continue;
        int to = k + 1;
        while (to < (part + 1) * CHAIN && !on(to)) ++to;
        const Pass put{ports[part], to < (part + 1) * CHAIN ? places[to].p : nullptr};
        if (at.state.load(std::memory_order_acquire) == State::Stopping) {
          at.p->letGo(), at.p->stop(put);
          at.on.store(false, std::memory_order_release);
          at.state.store(State::Ending, std::memory_order_release);
          continue;
        }
        if (!running && at.p->ticking()) at.p->stop(put);
        at.p->play(until, put);
        if (k == first(part) && at.p->holding()) holding = true, set = set && at.p->set();
      }
    }
    return holding && (running || set);
  }

  // The planner's loop's work, the most urgent first; false: nothing to do this turn
  static bool step() {
    H::toPsram(true);
    bool did = false;
    try {
      did = plan();
    } catch (const std::bad_alloc&) {
      static bool said = false;
      if (!said) said = true, H::log("processor: no memory for the notes to come");
    }
    return did;
  }
};

}  // namespace mc::cells::places
