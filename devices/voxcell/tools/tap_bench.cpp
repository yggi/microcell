// Tap-rhythm's bench: scripted finger drumming (patterns, tempos, a hand's looseness, swing, drift, slips) played to
// vox-cell's instrument (fingers landing and lifting, as the device runs it, mc::rhythm::TapRhythm inside) and to
// TapRhythm bare (behind a small host that plays the loop on once the player stops), stopped after every tap
// in turn: what each plays on is scored against the pattern as written.
//   g++ -std=c++17 -O2 -I src -I ../../lib/microcell_core/src tools/tap_bench.cpp -o /tmp/tap_bench && /tmp/tap_bench
//   /tmp/tap_bench <scenario> prints that one's taps, models and continuations
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "instrument.h"
#include <microcell/rhythm/tap_rhythm.h>

using namespace voxcell;
using Inst = instrument::Instrument<480>;
using instrument::Events;
using instrument::Finger;
using Rhythm = mc::rhythm::TapRhythm<4>;

namespace {

constexpr int TICK = 10;  // ms a loop, as the tests run the instrument
// The four channels' places on the screen: kick bottom left, snare bottom right, hat top left, perc top right
constexpr int PLACE[4][2] = {{60, 420}, {420, 420}, {60, 60}, {420, 60}};

struct Hit {
  uint32_t at;
  int ch;
};

struct Scenario {
  const char* name;
  const char* what;
  float stepMs;                 // at the start
  std::vector<std::string> lanes;  // a pattern per channel, 'x' a hit, '.' a rest; all one loop long
  int loops;                    // played
  float jitter;                 // ms, the hand's spread (normal)
  float swing = 0;              // ms the odd steps come late
  float drift = 0;              // the step's length over the whole take, a share (-0.1: 10 % faster by the end)
  float drop = 0, extra = 0;    // a hit left out, a stray hit added, chances
  int startAt = 0;              // the take begins at this step of the loop
};

uint32_t rng = 1;
float uni() {
  rng = rng * 1664525u + 1013904223u;
  return static_cast<float>(rng >> 8) / 16777216.0f;
}
float normal() {
  const float u = std::fmax(uni(), 1e-6f), v = uni();
  return std::sqrt(-2.0f * std::log(u)) * std::cos(6.2831853f * v);
}

// A take: the taps played (jittered, slipped), and the pattern's ideal hits, played and on, for scoring
struct Take {
  std::vector<Hit> played;   // in time order
  std::vector<Hit> ideal;    // every hit of the pattern from the take's start, beyond its end too
  std::vector<int> idealStep;
  std::vector<int> playedStep;  // the step each played tap was meant for (-1: a stray)
  int loop;
};

Take perform(const Scenario& s, uint32_t start, unsigned seed) {
  rng = seed;
  Take t;
  const int L = static_cast<int>(s.lanes[0].size());
  t.loop = L;
  const int played = s.loops * L, total = played + 8 * L;
  // the steps' times: drifting while played, steady after
  std::vector<double> at(total + 1);
  double now = start, step = s.stepMs;
  for (int k = 0; k <= total; ++k) {
    at[k] = now + ((k & 1) ? s.swing : 0);
    if (k < played) step = s.stepMs * (1.0 + s.drift * static_cast<double>(k) / played);
    now += step;
  }
  for (int k = 0; k < total; ++k)
    for (size_t c = 0; c < s.lanes.size(); ++c) {
      const int j = (k + s.startAt) % L;
      if (s.lanes[c][j] != 'x') continue;
      t.ideal.push_back({static_cast<uint32_t>(at[k] + 0.5), static_cast<int>(c)});
      t.idealStep.push_back(k);
      if (k >= played) continue;
      if (k >= L && uni() < s.drop) continue;  // (the first round as written)
      const double when = at[k] + s.jitter * normal();
      t.played.push_back({static_cast<uint32_t>(when / TICK + 0.5) * TICK, static_cast<int>(c)});
      t.playedStep.push_back(k);
    }
  for (int k = L; k < played; ++k)
    if (uni() < s.extra * static_cast<float>(s.lanes.size())) {
      const int c = static_cast<int>(uni() * static_cast<float>(s.lanes.size())) % static_cast<int>(s.lanes.size());
      const double when = at[k] + (uni() - 0.5) * s.stepMs * 0.8 + s.jitter * normal();
      t.played.push_back({static_cast<uint32_t>(when / TICK + 0.5) * TICK, c});
      t.playedStep.push_back(-1);
    }
  // in time order (a stable sort keeps a step's channels in order)
  std::vector<size_t> order(t.played.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return t.played[a].at < t.played[b].at; });
  std::vector<Hit> p;
  std::vector<int> ps;
  for (size_t i : order) p.push_back(t.played[i]), ps.push_back(t.playedStep[i]);
  t.played = p, t.playedStep = ps;
  return t;
}

// What the pattern plays after the player stops at tap `last` (index into played): its ideal hits after the last
// step played, until `to`
std::vector<Hit> truthAfter(const Take& t, int last, uint32_t to) {
  int step = -1;
  for (int i = 0; i <= last; ++i) step = std::max(step, t.playedStep[i]);
  std::vector<Hit> out;
  for (size_t i = 0; i < t.ideal.size(); ++i)
    if (t.idealStep[i] > step && t.ideal[i].at <= to) out.push_back(t.ideal[i]);
  return out;
}

struct Score {
  int truth = 0, got = 0, matched = 0;
  double err = 0;
  float f1() const { return truth + got ? 2.0f * matched / static_cast<float>(truth + got) : 1.0f; }
};
// Each heard hit matched to the nearest unmatched truth of its channel within 60 ms
Score score(const std::vector<Hit>& truth, const std::vector<Hit>& heard) {
  Score s;
  s.truth = static_cast<int>(truth.size()), s.got = static_cast<int>(heard.size());
  std::vector<bool> used(truth.size());
  for (const Hit& h : heard) {
    int best = -1;
    long bestD = 61;
    for (size_t i = 0; i < truth.size(); ++i) {
      if (used[i] || truth[i].ch != h.ch) continue;
      const long d = std::labs(static_cast<long>(truth[i].at) - static_cast<long>(h.at));
      if (d < bestD) bestD = d, best = static_cast<int>(i);
    }
    if (best >= 0) used[best] = true, ++s.matched, s.err += static_cast<double>(bestD);
  }
  return s;
}

int channelOf(int cell) {
  const int x = (cell % 24) * 20 + 10, y = (cell / 24) * 20 + 10;
  int best = 0;
  long bd = 1L << 30;
  for (int c = 0; c < 4; ++c) {
    const long d = static_cast<long>(x - PLACE[c][0]) * (x - PLACE[c][0]) + static_cast<long>(y - PLACE[c][1]) * (y - PLACE[c][1]);
    if (d < bd) bd = d, best = c;
  }
  return best;
}

// The instrument as the device runs it, played taps[0..last], then left alone until `to`: the loops' hits after
// the last tap
std::vector<Hit> runInstrument(const Take& t, int last, uint32_t to, float* bpm) {
  static Inst in;
  in = Inst{};
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;  // evolve: none, the loop as played
  in.frozen = true;    // the field still: a stopped part's rhythm cells stay where it was played (hits are scored by place)
  std::vector<Hit> heard;
  const uint32_t t0 = t.played[0].at - 200, stop = t.played[last].at;
  int next = 0;
  struct Down {
    uint32_t at;
    int ch;
    uint8_t id;  // a finger keeps its id while down, as the touch panel's do
  };
  uint8_t ids = 0;
  std::vector<Down> down;
  for (uint32_t now = t0 / TICK * TICK; now <= to; now += TICK) {
    while (next <= last && t.played[next].at <= now) down.push_back({now, t.played[next].ch, static_cast<uint8_t>(ids++ % 10)}), ++next;
    Finger f[5];
    int n = 0;
    for (auto it = down.begin(); it != down.end();) {
      if (now - it->at >= 50) {
        it = down.erase(it);
        continue;
      }
      if (n < 5) f[n] = {it->id, static_cast<int16_t>(PLACE[it->ch][0]), static_cast<int16_t>(PLACE[it->ch][1]), 30}, ++n;
      ++it;
    }
    in.update(n ? f : nullptr, n, now);
    const Events e = in.takeEvents();
    if (now > stop + 60)  // past the last finger's lift (a tap that starts the drums sounds as it lifts)
      for (int h = 0; h < e.hits; ++h)
        if (e.hit[h].finger) heard.push_back({now, channelOf(e.hit[h].cell)});
  }
  *bpm = in.beatMs ? 60000.0f / static_cast<float>(in.beatMs) : 0;
  return heard;
}

// TapRhythm behind the smallest host: the taps in; once the player stops (missed()), the loop played on from the
// step missed, late, and then on its steps, each channel where its chance is at least a half
std::vector<Hit> runRhythm(const Take& t, int last, uint32_t to, Rhythm& r) {
  r.reset();
  for (int i = 0; i <= last; ++i) r.tap(t.played[i].at, static_cast<uint8_t>(t.played[i].ch));
  std::vector<Hit> heard;
  int32_t from = INT32_MIN;
  const uint32_t stop = t.played[last].at;
  // (a step it is this sure of it plays on time, as the player would have)
  int32_t next = r.locked() ? r.stepAt(stop + static_cast<uint32_t>(r.late()) + 1) : 0;
  for (uint32_t now = stop / TICK * TICK + TICK; now <= to; now += TICK) {
    if (from == INT32_MIN) {
      if (!r.locked()) continue;
      while (r.timeOf(next) <= now && from == INT32_MIN) {
        if (r.wanted(next) >= 0.9f) from = next;
        else ++next;
      }
      if (from == INT32_MIN) from = r.missed(now);
      if (from == INT32_MIN) continue;
      for (int c = 0; c < 4; ++c)
        if (r.chance(c, from) >= 0.5f) heard.push_back({now, c});
      ++from;
    }
    while (r.timeOf(from) <= now) {
      for (int c = 0; c < 4; ++c)
        if (r.chance(c, from) >= 0.5f) heard.push_back({now, c});
      ++from;
    }
  }
  return heard;
}

const Scenario SCENARIOS[] = {
    {"floor", "four on the floor, 120 bpm", 500, {"x"}, 16, 12},
    {"heart", "a slow beat, 60 bpm", 1000, {"x"}, 10, 15},
    {"lubdub", "lub-dub, 16ths at 120", 125, {"x.....x........."}, 4, 10},
    {"tresillo", "tresillo 3-3-2, 16ths at 100", 150, {"x..x..x."}, 6, 10},
    {"clave", "son clave, 16ths at 100", 150, {"x..x..x...x.x..."}, 4, 10},
    {"rock", "kick, snare, hats, 8ths at 110", 136, {"x.......x.x.....", "....x.......x...", "x.x.x.x.x.x.x.x."}, 4, 12},
    {"shuffle", "12/8 shuffle, 90 bpm", 222, {"x.....x.....", "...x.....x..", "x.xx.xx.xx.x"}, 4, 12},
    {"swing", "swung 16ths (.62), 120", 125, {"x...x...", "", "xxxxxxxx"}, 6, 8, 30},
    {"drift", "kick and offbeat hat, 100 -> 112 bpm", 150, {"x...", "", "..x."}, 24, 10, 0, -0.107f},
    {"sloppy", "rock beat, loose (22 ms), slips", 136, {"x.......x.x.....", "....x.......x...", "x.x.x.x.x.x.x.x."}, 6, 22, 0, 0, 0.06f, 0.03f},
    {"five", "5/8: kick on 1 and 4, hats on 8ths", 150, {"x..x.", "", "xxxxx"}, 8, 10},
    {"offone", "son clave begun on its 3rd hit", 150, {"x..x..x...x.x..."}, 4, 10, 0, 0, 0, 0, 6},
};

}  // namespace

int main(int argc, char** argv) {
  const char* only = argc > 1 ? argv[1] : nullptr;
  static Rhythm r;
  std::printf("%-9s %-8s %5s %6s %6s %6s %7s   %s\n", "take", "learner", "lock", "F1end", "F1mean", "err ms", "bpm", "what");
  for (const Scenario& sc : SCENARIOS) {
    if (only && std::strcmp(only, sc.name)) continue;
    Scenario s = sc;
    for (auto& l : s.lanes)
      if (l.empty()) l.assign(s.lanes[0].size(), '.');
    const Take t = perform(s, 2000, 7);
    const int L = t.loop;
    const float loopMs = s.stepMs * static_cast<float>(L);
    for (int who = 0; who < 2; ++who) {
      // stopped after each tap: the score of what plays on
      int lock = -1;
      float f1sum = 0;
      int f1n = 0;
      Score end;
      float bpm = 0;
      const int taps = static_cast<int>(t.played.size());
      for (int last = 2; last < taps; ++last) {
        const uint32_t stop = t.played[last].at;
        const uint32_t horizon = static_cast<uint32_t>(std::fmin(8000.0f, std::fmax(4000.0f, 2.0f * loopMs)));
        const uint32_t to = stop + horizon;
        const std::vector<Hit> truth = truthAfter(t, last, to - 100);
        std::vector<Hit> heard = who == 0 ? runInstrument(t, last, to - 100, &bpm) : runRhythm(t, last, to - 100, r);
        if (who == 1) bpm = r.locked() ? r.model().bpm() : 0;
        const Score sco = score(truth, heard);
        const float f = sco.f1();
        if (f >= 0.9f) {
          if (lock < 0) lock = last + 1;
        } else {
          lock = -1;
        }
        if (t.played[last].at - t.played[0].at >= 2 * loopMs) f1sum += f, ++f1n;
        if (last == taps - 1) end = sco;
        if (only) {
          std::printf("%s after %d taps (%u): F1 %.2f, %d heard of %d", who ? "rhythm" : "instr", last + 1, stop, f, sco.got, sco.truth);
          if (who == 1 && r.locked()) {
            const auto& m = r.model();
            std::printf(" | step %.1f loop %d beat %d swing %.0f sigma %.1f gain %.1f", m.step, m.loop, m.beat, m.swing, m.sigma, m.gain());
          } else if (who == 1) {
            std::printf(" | not locked (gain %.1f)", r.model().gain());
          }
          std::printf("\n");
        }
      }
      if (who == 1 && only) {
        char text[512];
        r.describe(text, sizeof text);
        std::printf("%s", text);
      }
      std::printf("%-9s %-8s %5d %6.2f %6.2f %6.1f %7.1f   %s\n", s.name, who ? "rhythm" : "instr", lock, end.f1(),
                  f1n ? f1sum / static_cast<float>(f1n) : 0.0f, end.matched ? end.err / end.matched : 0.0, bpm, s.what);
    }
  }
  // Taps at random (gaps of 100 to 1000 ms), on one channel and on three: how often each evidence locks on them,
  // and how many taps a steady beat (500 ms, 8 ms loose) needs to lock with it
  if (!only)
    for (float bits : {8.0f, 10.0f, 12.0f}) {
      int locks[2] = {}, taps = 0;
      for (int channels : {1, 3})
        for (unsigned run = 1; run <= 50; ++run) {
          r.reset();
          r.lockBits = bits;
          rng = run * 2654435761u;
          uint32_t at = 1000;
          for (int i = 0; i < 60; ++i) {
            at += 100 + static_cast<uint32_t>(uni() * 900.0f);
            r.tap(at, static_cast<uint8_t>(static_cast<int>(uni() * static_cast<float>(channels)) % channels));
            locks[channels == 3] += r.locked();
          }
        }
      r.reset();
      rng = 3;
      for (taps = 1; taps < 20 && !r.locked(); ++taps) r.tap(1000 + 500 * static_cast<uint32_t>(taps) + static_cast<uint32_t>(8.0f * normal() + 20), 0);
      std::printf("evidence %2.0f bits: random taps locked %.1f %% (one channel), %.1f %% (three); a steady beat locks on tap %d\n",
                  static_cast<double>(bits), locks[0] / 30.0, locks[1] / 30.0, taps - 1);
    }
  return 0;
}