// fifth's own sequencer against cells' Lanes playing the same steps and Euclidean lanes (lib brain/track_cells.h): each pattern played
// for four bars by both, every note's start and pitch the same, its start within a tick of the sequencer's (cells
// times a note to the frame, the sequencer to its 24 PPQN tick) and its length within one step. The brain runs natively
// on tools/companion_golden's stubs; cells' piece by the library's Processor, as a track's chain plays it.
// Plan: https://claude.ai/artifact/MqCz6FCcKjcT17EAww9Ztj, step 6.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/brain.h>
#include <microcell/brain/track_cells.h>
#include <microcell/cells/processor.h>
#include "cells/instruments.h"
#include "controls.h"
#include "tape.h"

namespace {

struct Note {
  double at, end;  // ticks
  int key, velocity = 0;
  int cutoff = -1;  // cells': the CC 74 last sent before it (its step's lock, or the track's own)
};

// What a port is sent, by the tick it is sent at
struct Heard : mc::MidiOut {
  double tick = 0;
  std::vector<Note> notes;
  std::map<int, size_t> down;
  void writeRaw(const uint8_t* d, size_t n, bool = true) override {
    for (size_t i = 0; i + 2 < n + 1 && i < n; i += 3) {
      const uint8_t type = d[i] & 0xF0;
      if (type == 0x90 && d[i + 2]) down[d[i + 1]] = notes.size(), notes.push_back({tick, -1, d[i + 1], d[i + 2]});
      else if ((type == 0x80 || type == 0x90) && down.count(d[i + 1])) notes[down[d[i + 1]]].end = tick, down.erase(d[i + 1]);
    }
  }
  bool isActive(uint32_t, uint32_t) const override { return true; }
};

struct Rig {
  mc::Storage storage{"fifth.brain"};
  mc::UsbMidiHost usbMidi;
  Heard busA;
  golden::TapePort busB{"B"}, busC{"C"}, busD{"D"}, busE{"E"}, busF{"F"};
  mc::brain::Brain brain{storage, busA, busB, busC, usbMidi, fifth::FIFTH, &busD, &busE, &busF};
  Rig() {
    brain.wire();
    brain.start();
  }
};

constexpr uint32_t TICKS = 4 * 4 * 24;  // four bars
constexpr double EVERY = 48000.0 * 60 / 120 / 24;
constexpr double LEAD = 4 * 2048;  // frames: the clock starts after them

std::vector<Note> bySequencer(Rig& r) {
  r.busA.notes.clear(), r.busA.down.clear();
  for (uint32_t t = 0; t < TICKS; ++t) r.busA.tick = t, r.brain.sequencer.onClockTick(t);
  return r.busA.notes;
}

std::vector<Note> byCells(Rig& r, uint8_t track, std::string& why) {
  std::vector<mc::cells::steps::Sequence> lanes;
  if (!mc::brain::trackLanes(r.brain.sequencer, track, lanes)) return why = "a step or a lane cells' lanes can't hold", std::vector<Note>{};
  mc::cells::steps::Editor e;
  const std::vector<uint8_t> seed(fifth::cells::instruments::LANES, fifth::cells::instruments::LANES + sizeof(fifth::cells::instruments::LANES));
  const std::vector<uint8_t> code = e.writeLanes(seed, lanes, lanes[0].swing);
  if (code.empty()) return why = e.error(), std::vector<Note>{};
  auto own = std::make_unique<mc::cells::Processor>();  // (a fresh one each time, as a chain's link is begun)
  mc::cells::Processor& p = *own;
  p.follow(mc::cells::Processor::Run::Transport, mc::cells::Processor::Transpose::Off);
  if (!p.begin(code.data(), code.size())) return why = p.error(), std::vector<Note>{};
  std::vector<Note> out;
  std::map<int, size_t> down;
  int cutoff = -1;
  const auto put = [&](const mc::MidiMsg& m, double frame) {
    const double t = (frame - LEAD) / EVERY;
    if (m.isCc() && m.data1 == 74) cutoff = m.data2;
    if (m.isNoteOn()) down[m.data1] = out.size(), out.push_back({t, -1, m.data1, m.data2, cutoff});
    else if (m.isNoteOff() && down.count(m.data1)) out[down[m.data1]].end = t, down.erase(m.data1);
  };
  // (its first notes laid before the clock starts, as a chain's are once built)
  double next = LEAD;
  uint32_t tick = 0;
  for (double now = 0; now < LEAD + TICKS * EVERY; now += 48) {
    const double until = now + 256;
    for (; next < until && tick < TICKS; next += EVERY) p.tick(tick++, next, EVERY);
    p.play(until, put);
    if (p.asked()) p.take();
    else if (p.ahead() < 3 * mc::cells::live::WINDOW) p.lay();
  }
  p.end();
  return out;
}

// A lane of track 1's: `pulses` over `steps`, turned by `rotation`, at RATE_TICKS[rate]
void lane(mc::seq::Sequencer& q, uint8_t li, uint8_t pulses, uint8_t steps, uint8_t rotation, uint8_t rate, void (*more)(mc::seq::EuclidLane&) = nullptr) {
  q.withLock([&] {
    mc::seq::EuclidLane& l = q.euclidLane(0, li);
    l.touch(q.euclidGlobals());
    l.steps = steps, l.pulses = pulses, l.rotation = rotation, l.rate = rate;
    if (more) more(l);
  });
}
// Track 1 a melodic one (its channel not 10)
void melodic(mc::seq::Sequencer& q) {
  q.withLock([&] { q.track(0).midiCh = 1; });
}

struct Pattern {
  const char* name;
  std::function<void(mc::seq::Sequencer&)> set;
};

}  // namespace

int main() {
  using mc::seq::Sequencer;
  static Rig rig;
  auto& seq = rig.brain.sequencer;
  // (track 1 alone sounds: the others' steps cleared; its notes go to port A, the SAM's)
  const Pattern patterns[] = {
      {"four on the floor", [](Sequencer& q) { for (uint8_t s : {0, 4, 8, 12}) q.toggleStep(0, s); }},
      {"a line of notes", [](Sequencer& q) {
         const uint8_t notes[] = {48, 55, 60, 63, 67, 70, 72, 58};
         for (uint8_t s = 0; s < 8; ++s) q.setStepOn(0, s * 2, true, notes[s]);
       }},
      {"chords and ties", [](Sequencer& q) {
         q.setStepOn(0, 0, true, 60), q.addStepNote(0, 0, 64, 100), q.addStepNote(0, 0, 67, 100);
         q.setStepTie(0, 0, 4);
         q.setStepOn(0, 8, true, 57), q.addStepNote(0, 8, 60, 100);
         q.setStepOn(0, 12, true, 55);
       }},
      {"gates and velocities", [](Sequencer& q) {
         for (uint8_t s = 0; s < 16; s += 2) q.setStepOn(0, s, true, 50 + s);
         q.withLock([&] {
           for (uint8_t s = 0; s < 16; s += 2) q.track(0).steps[s].gatePct = static_cast<uint8_t>(10 + s * 5), q.track(0).steps[s].vel = static_cast<uint8_t>(40 + s * 4);
         });
       }},
      {"ratchets", [](Sequencer& q) {
         q.setStepOn(0, 0, true, 38), q.setStepOn(0, 6, true, 38);
         q.withLock([&] { q.track(0).steps[0].ratchet = 2, q.track(0).steps[6].ratchet = 3; });
       }},
      {"eighths", [](Sequencer& q) {
         for (uint8_t s = 0; s < 8; ++s) q.setStepOn(0, s, true, 60 + s);
         q.withLock([&] { q.track(0).clockDivIdx = 1, q.track(0).length = 8; });
       }},
      {"32 steps in triplets", [](Sequencer& q) {
         for (uint8_t s = 0; s < 32; s += 3) q.setStepOn(0, s, true, 40 + s);
         q.withLock([&] { q.track(0).clockDivIdx = 5, q.track(0).length = 32; });
       }},
      {"thirty-seconds", [](Sequencer& q) {
         for (uint8_t s = 0; s < 12; ++s) q.setStepOn(0, s, true, 72 - s);
         q.withLock([&] { q.track(0).clockDivIdx = 3, q.track(0).length = 12; });
       }},
      {"swung sixteenths", [](Sequencer& q) {
         for (uint8_t s = 0; s < 16; ++s) q.setStepOn(0, s, true, 60);
         q.withLock([&] { q.track(0).swing = 66; });
       }},
      {"swung eighths, a lane straight", [](Sequencer& q) {
         for (uint8_t s = 0; s < 8; ++s) q.setStepOn(0, s, true, 60);
         q.withLock([&] { q.track(0).clockDivIdx = 1, q.track(0).length = 8, q.track(0).swing = 66; });
         lane(q, 2, 7, 16, 0, 5);
       }},
      // the Euclidean lanes (a drum track's, its pads' notes; a melodic track's, its notes)
      {"euclid: a kick", [](Sequencer& q) { lane(q, 0, 4, 16, 0, 5); }},
      {"euclid: lanes of their own", [](Sequencer& q) {
         lane(q, 0, 3, 8, 0, 3);
         lane(q, 2, 5, 13, 2, 5);
         lane(q, 9, 2, 5, 1, 4, [](mc::seq::EuclidLane& l) { l.vel = 70, l.flips = 0b101; });
       }},
      {"euclid: ratchets, gates", [](Sequencer& q) {
         lane(q, 1, 3, 16, 0, 5, [](mc::seq::EuclidLane& l) { l.gate = 300; });
         lane(q, 4, 4, 8, 1, 3, [](mc::seq::EuclidLane& l) { l.gate = 20; });
       }},
      {"euclid: steps and lanes", [](Sequencer& q) {
         for (uint8_t s : {0, 6, 8, 14}) q.setStepOn(0, s, true, 36);
         lane(q, 2, 7, 16, 0, 5);
       }},
      {"euclid: a chord", [](Sequencer& q) {
         melodic(q), lane(q, 0, 5, 16, 0, 5, [](mc::seq::EuclidLane& l) { l.addNote(60), l.addNote(64), l.addNote(67); });
       }},
      {"euclid: arpeggios", [](Sequencer& q) {
         melodic(q);
         lane(q, 0, 6, 16, 0, 5, [](mc::seq::EuclidLane& l) { l.addNote(60), l.addNote(64), l.addNote(67), l.arp = mc::seq::Arp::Up; });  // (6 hits, 3 notes: one lap)
         lane(q, 2, 2, 8, 3, 3, [](mc::seq::EuclidLane& l) { l.addNote(72), l.addNote(76), l.addNote(79), l.arp = mc::seq::Arp::Down; });  // (three laps)
         lane(q, 1, 3, 12, 0, 3, [](mc::seq::EuclidLane& l) { l.addNote(48), l.addNote(55), l.addNote(58), l.addNote(62), l.arp = mc::seq::Arp::UpDown, l.gate = 150; });
       }},
      {"cutoff locks", [](Sequencer& q) {
         melodic(q);
         for (uint8_t s = 0; s < 16; s += 2) q.setStepOn(0, s, true, 60);
         q.withLock([&] { q.track(0).cutoff = 40, q.track(0).steps[2].cutLock = 100, q.track(0).steps[6].cutLock = 10; });
       }},
      {"euclid: an arpeggio six laps round", [](Sequencer& q) {
         melodic(q);  // (5 hits up and down 4 notes: 96 steps before it starts again, at 1/32 round in the four bars)
         lane(q, 0, 5, 16, 0, 7, [](mc::seq::EuclidLane& l) { l.addNote(60), l.addNote(63), l.addNote(67), l.addNote(70), l.arp = mc::seq::Arp::UpDown; });
       }},
  };
  int failed = 0;
  for (const Pattern& p : patterns) {
    seq.withLock([&] {
      for (uint8_t t = 0; t < 8; ++t) {
        for (uint8_t s = 0; s < 32; ++s) seq.track(t).steps[s].clearLocks(), seq.track(t).steps[s].active = false;
        seq.track(t).length = 16, seq.track(t).clockDivIdx = 2, seq.track(t).swing = 50;
        seq.track(t).transposeFollow = false, seq.track(t).scaleLock = false;
        seq.track(t).midiCh = 10;  // (a drum track: its lanes the pads')
        for (auto& l : seq.track(t).euclid.lanes) l.reset();
      }
      seq.track(0).bus = mc::brain::routes::Sam;
    });
    for (uint8_t t = 0; t < 8; ++t)
      for (uint8_t s = 0; s < 32; ++s)
        while (seq.stepNoteCount(t, s)) seq.toggleStepNote(t, s, static_cast<uint8_t>(seq.stepFirstNote(t, s)));
    p.set(seq);
    std::string why;
    std::vector<Note> want = bySequencer(rig), got = byCells(rig, 0, why);
    // (a chord's notes in any order: by their start, then their pitch)
    for (auto* v : {&want, &got})
      std::stable_sort(v->begin(), v->end(), [](const Note& x, const Note& y) { return std::lround(x.at) != std::lround(y.at) ? x.at < y.at : x.key < y.key; });
    const double step = 24.0 / mc::brain::TRACK_CELLS_RATES[seq.track(0).clockDivIdx % 6];
    std::string wrong = why;
    if (wrong.empty() && want.size() != got.size()) wrong = std::to_string(want.size()) + " notes by the sequencer, " + std::to_string(got.size()) + " by cells";
    for (size_t i = 0; wrong.empty() && i < want.size(); ++i) {
      const Note &a = want[i], &b = got[i];
      char at[160];
      std::snprintf(at, sizeof at, "note %zu: %d (%d) at %.2f to %.2f by the sequencer, %d (%d) at %.2f to %.2f by cells", i, a.key, a.velocity, a.at, a.end, b.key, b.velocity, b.at, b.end);
      if (a.key != b.key || std::abs(a.velocity - b.velocity) > 1 || b.at < a.at - 1 || b.at > a.at + 1 || (a.end >= 0 && b.end >= 0 && std::abs((b.end - b.at) - (a.end - a.at)) > step)) wrong = at;
    }
    // (where cells' piece has lock lines: each note of track 1's steps at its step's cutoff lock, else the track's)
    const bool locks = std::any_of(got.begin(), got.end(), [](const Note& n) { return n.cutoff >= 0; }) &&
                       std::none_of(std::begin(seq.track(0).euclid.lanes), std::end(seq.track(0).euclid.lanes), [](const mc::seq::EuclidLane& l) { return l.used; });
    for (size_t i = 0; wrong.empty() && locks && i < got.size(); ++i) {
      const auto& tr = seq.track(0);
      const int at = static_cast<int>(std::lround(got[i].at / step)) % tr.length;
      const int want = tr.steps[at].cutLock != 0xFF ? tr.steps[at].cutLock : tr.cutoff;
      // (none sent yet: the gear's own, the track's, which the brain sends it)
      const int heard = got[i].cutoff >= 0 ? got[i].cutoff : tr.cutoff;
      if (std::abs(heard - want) > 1) wrong = "note " + std::to_string(i) + ": cutoff " + std::to_string(heard) + ", its step's " + std::to_string(want);
    }
    if (getenv("SHOW")) for (size_t i = 0; i < std::max(want.size(), got.size()); ++i) std::printf("  %6.2f %3d %3d | %6.2f %3d %3d cutoff %d\n", i < want.size() ? want[i].at : -1, i < want.size() ? want[i].key : -1, i < want.size() ? want[i].velocity : -1, i < got.size() ? got[i].at : -1, i < got.size() ? got[i].key : -1, i < got.size() ? got[i].velocity : -1, i < got.size() ? got[i].cutoff : -1);
    std::printf("%s  %-22s %zu notes%s%s\n", wrong.empty() ? "ok  " : "FAIL", p.name, want.size(), wrong.empty() ? "" : ": ", wrong.c_str());
    failed += !wrong.empty();
  }
  return failed ? 1 : 0;
}
