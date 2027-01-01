#pragma once
// The whole play chosen (controls.h play.whole): one a host sent (slots.h), or a song made into one (songs.h), its parts' instruments on the engines in place
// of the channels' own (channels.h) and its notes played by the clock, with no host (the library's cells/play.h).
//
// Two tasks. The loop takes one up and gives it up (service()): the one before is taken from the player, the new one read,
// its instruments built by the loader as any are, the clock kept waiting meanwhile, and once they are there the player
// has it. The midi task plays (play()), and is the only one that touches the player.
#include <Arduino.h>
#include <microcell/cells/instrument.h>
#include <microcell/cells/play.h>
#include <microcell/engine/port.h>
#include <microcell/log.h>

#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "clock.h"
#include "controls.h"
#include "loader.h"

namespace protocell::plays {

// The numbers its instruments go by at the loader, PARTS for each time one is taken up, so none is taken for another's
static constexpr int PROGRAMS = 4096, TAKES = 1024;

// The loop's, but for `current`
inline std::unique_ptr<mc::cells::play::Play> play;  // what is there, or being built for
inline uint8_t slot = 0;                            // which it is, 1 to WHOLES, past those a song; 0: none
inline std::string name, error;                     // and why it can't be played
inline bool again = false;                          // its slot was written since
inline bool built = false;                          // its instruments are there, or were refused
inline int take = 0;
inline std::atomic<const mc::cells::play::Play*> current{nullptr}, seen{nullptr};  // what the player is to have, and has

// A number as it is said: "play 3", "song 1"
inline std::string called(uint8_t s) { return s > WHOLES ? "song " + std::to_string(s - WHOLES) : "play " + std::to_string(s); }

// The slot's own written or erased
inline void renew(uint8_t s) { again = again || s == slot; }

// Whether this device can play it; false and why
inline bool check(const std::vector<uint8_t>& code, std::string& why) {
  mc::cells::play::Play p;
  if (!p.read(code)) return why = p.why(), false;
  if (p.parts.size() > PARTS) return why = "it has " + std::to_string(p.parts.size()) + " parts, and " + std::to_string(PARTS) + " play at once", false;
  for (const mc::cells::play::Part& part : p.parts) {
    auto in = std::make_unique<mc::cells::Instrument>();
    if (!in->check(p.code(part), part.codeSize)) return why = part.name + ": " + in->why(), false;
  }
  return true;
}

// The instrument of one of its parts, for the loader
inline void find(loader::Piece& p) {
  const size_t k = static_cast<size_t>(p.program - PROGRAMS) % PARTS;
  if (!play || k >= play->parts.size()) return;
  const mc::cells::play::Part& part = play->parts[k];
  p.name = part.name;
  p.code.assign(play->code(part), play->code(part) + part.codeSize);
}

// Each turn of the loop, before the loader's: the play in slot `wanted` taken up. `read(slot, name, code, why)` false
// where there is none; `taken(play or null, first program)` gives the engines to its parts, or back.
template <typename Read, typename Taken>
inline void service(uint8_t wanted, Read&& read, Taken&& taken) {
  if (wanted != slot || again) {
    current = nullptr;
    clock::held = true;
    if (seen.load(std::memory_order_acquire) || loader::busy()) return;  // (the next turn: its notes are let go first, and find() reads it)
    slot = wanted, again = built = false, error.clear(), name.clear();
    play.reset();
    if (slot) {
      std::vector<uint8_t> code;
      auto next = std::make_unique<mc::cells::play::Play>();
      if (!read(slot, name, code, error)) error = error.empty() ? "nothing was sent for it" : error;
      else if (!next->read(std::move(code))) error = next->why();
      else play = std::move(next);
      if (!error.empty()) mc::logPrintf("%s: %s", called(slot).c_str(), error.c_str());
    }
    if (play) take = (take + 1) % TAKES;
    taken(play.get(), PROGRAMS + take * PARTS);
    return;
  }
  if (built || (built = !play)) return void(clock::held = false);
  for (size_t k = 0; k < play->parts.size(); ++k)
    if (loader::busy(static_cast<int>(k)) || loader::loaded[k].index != PROGRAMS + take * PARTS + static_cast<int>(k)) return;
  for (size_t k = 0; k < play->parts.size(); ++k)
    for (const mc::cells::play::Knob& knob : play->parts[k].knobs)
      for (int i = 0; i < loader::loaded[k].knobCount; ++i)
        if (loader::loaded[k].knobs[i] == knob.name) audio::parts[k].turn(i, knob.value / 255.0f);
  current.store(play.get(), std::memory_order_release);
  built = true;
}

// ---- the midi task's

inline mc::cells::play::Player player;

inline void tick(uint32_t n, double frame, double every) {
  if (player.playing()) player.tick(n, frame, every);
}
// Every millisecond, after the clock: what is due before frame `until`, for `ports`, none where it is `muted`; `struck`
// told each note that starts. True once a play has come to its end.
template <typename Struck>
inline bool run(mc::engine::Port* ports, bool running, bool muted, double until, Struck&& struck) {
  const auto put = [&](int part, const mc::MidiMsg& m, double frame) {
    if (muted && m.isNoteOn()) return;
    if (m.isNoteOn()) struck(part, m);
    if (frame < 0) ports[part].send(m);
    else ports[part].put(m, static_cast<uint32_t>(std::llround(frame)));
  };
  if (const mc::cells::play::Play* p = current.load(std::memory_order_acquire); p != player.playing()) player.use(p, put);
  seen.store(player.playing(), std::memory_order_release);
  if (!running) return player.stop(put), false;
  player.play(until, put);
  return player.over();
}

}  // namespace protocell::plays
