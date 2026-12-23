// A whole play (cells/play.h): its bytes read, and what is no play refused; its notes at their frames whatever the clock
// does, each one's end sent, its laps and its end.
// play.txt beside it is one in hexadecimal, which cell-universe's encoder is held to; MC_PLAY=write writes it again.
#include <unity.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <microcell/cells/instrument.h>
#include <microcell/cells/play.h>

#include "../../tools/cells_bench/src/instruments.h"

using namespace mc::cells::play;
using Bytes = std::vector<uint8_t>;

void setUp() {}
void tearDown() {}

struct N {
  uint32_t at, length;
  uint8_t key, velocity;
};
struct Made {
  uint8_t channel, level;
  std::string name;
  std::vector<Knob> knobs;
  Bytes code;
  std::vector<N> notes;
};
static void number(Bytes& b, uint32_t v, int size) {
  for (int k = 0; k < size; ++k) b.push_back(static_cast<uint8_t>(v >> 8 * k));
}
static void text(Bytes& b, const std::string& s) { b.push_back(static_cast<uint8_t>(s.size())), b.insert(b.end(), s.begin(), s.end()); }
static void time(Bytes& b, uint32_t v) {
  for (; v > 127; v >>= 7) b.push_back(static_cast<uint8_t>(v | 128));
  b.push_back(static_cast<uint8_t>(v));
}
static Bytes bytesOf(uint32_t ticks, uint32_t tempo, uint32_t length, bool loops, const std::vector<Made>& parts) {
  Bytes b = {'C', 'P', 'L', '1'};
  number(b, ticks, 2), number(b, tempo, 2), number(b, length, 4), b.push_back(loops), b.push_back(static_cast<uint8_t>(parts.size()));
  for (const Made& p : parts) {
    b.push_back(p.channel), b.push_back(p.level), text(b, p.name);
    b.push_back(static_cast<uint8_t>(p.knobs.size()));
    for (const Knob& k : p.knobs) text(b, k.name), b.push_back(k.value);
    number(b, static_cast<uint32_t>(p.code.size()), 2), b.insert(b.end(), p.code.begin(), p.code.end());
    Bytes notes;
    uint32_t last = 0;
    for (const N& n : p.notes) time(notes, n.at - last), notes.push_back(n.key), notes.push_back(n.velocity), time(notes, n.length), last = n.at;
    number(b, static_cast<uint32_t>(notes.size()), 4), b.insert(b.end(), notes.begin(), notes.end());
  }
  return b;
}
static Bytes bench(const char* name) {
  for (const auto& i : cells_bench::ALL)
    if (std::strcmp(i.id, name) == 0) return Bytes(i.bytecode, i.bytecode + i.size);
  TEST_FAIL_MESSAGE(name);
  return {};
}
// Two parts over a bar of four: a line, and drums
static std::vector<Made> two() {
  return {{1, 204, "Bass", {{"cutoff", 128}}, bench("synthbass"), {{0, 192, 36, 100}, {192, 96, 48, 80}, {288, 300, 36, 127}, {720, 48, 43, 60}}},
          {10, 255, "Drums", {}, bench("ensemble_kit"), {{0, 24, 36, 110}, {0, 24, 42, 70}, {384, 24, 38, 100}, {576, 24, 42, 64}}}};
}

static void test_a_play_is_read() {
  Play p;
  TEST_ASSERT_TRUE_MESSAGE(p.read(bytesOf(192, 9650, 768, true, two())), p.why().c_str());
  TEST_ASSERT_EQUAL_UINT32(192, p.ticks);
  TEST_ASSERT_EQUAL_FLOAT(96.5f, p.bpm);
  TEST_ASSERT_TRUE(p.loops);
  TEST_ASSERT_EQUAL(2, p.parts.size());
  TEST_ASSERT_EQUAL_STRING("Drums", p.parts[1].name.c_str());
  TEST_ASSERT_EQUAL_UINT8(10, p.parts[1].channel);
  TEST_ASSERT_EQUAL_UINT32(4, p.parts[0].count);
  TEST_ASSERT_EQUAL_STRING("cutoff", p.parts[0].knobs[0].name.c_str());
  for (const Part& part : p.parts) {
    mc::cells::Instrument in;
    TEST_ASSERT_TRUE_MESSAGE(in.check(p.code(part), part.codeSize), in.why().c_str());
  }
}

static void test_what_is_no_play_is_refused() {
  const Bytes good = bytesOf(192, 9650, 768, false, two());
  Play p;
  // (cut anywhere, or with something after it)
  for (size_t n = 0; n < good.size(); ++n) TEST_ASSERT_FALSE(p.read(Bytes(good.begin(), good.begin() + static_cast<long>(n))));
  Bytes more = good;
  more.push_back(0);
  TEST_ASSERT_FALSE(p.read(more));
  TEST_ASSERT_TRUE(p.parts.empty());
  // (any byte anything: read or refused, never past its end; the sanitizer's to see)
  uint32_t seed = 1;
  for (int k = 0; k < 4000; ++k) {
    Bytes b = good;
    for (int j = 0; j < 3; ++j) seed = seed * 1664525 + 1013904223, b[(seed >> 8) % b.size()] = static_cast<uint8_t>(seed >> 24);
    p.read(b);
  }
  std::vector<Made> same = two();
  same[1].channel = 1;
  TEST_ASSERT_FALSE(p.read(bytesOf(192, 9650, 768, false, same)));
  TEST_ASSERT_FALSE(p.read(bytesOf(100, 9650, 768, false, two())));  // (no whole number to a tick of the clock)
  TEST_ASSERT_FALSE(p.read(bytesOf(192, 9650, 720, false, two())));  // (a note at the end is past it)
}

// ---- played: 120 beats a minute at 48 kHz, 1000 frames a tick of the clock, 125 a tick of 192

struct Heard {
  struct One {
    int part;
    double frame;
    bool on;
    uint8_t key;
  };
  std::vector<One> all;
  std::map<std::pair<int, int>, int> down;
  void operator()(int part, const mc::MidiMsg& m, double frame) {
    all.push_back({part, frame, m.isNoteOn(), m.data1});
    int& d = down[{part, m.data1}];
    d += m.isNoteOn() ? 1 : -1;
    TEST_ASSERT_TRUE(d == 0 || d == 1);
  }
  int sounding() const {
    int n = 0;
    for (const auto& [k, d] : down) n += d;
    return n;
  }
};
// The clock from tick `from` to `to`, each told 5 ms ahead, the player asked every millisecond
static void run(Player& p, Heard& h, uint32_t from, uint32_t to, uint32_t startedAt = 0) {
  uint32_t next = from;
  for (double now = (from - startedAt) * 1000.0 - 240; next < to; now += 48) {
    while (next < to && (next - startedAt) * 1000.0 < now + 240) p.tick(next, (next - startedAt) * 1000.0, 1000), ++next;
    p.play(now + 240, h);
  }
}

static void test_every_note_at_its_frame() {
  Play play;
  TEST_ASSERT_TRUE(play.read(bytesOf(192, 12000, 768, false, two())));
  Player p;
  Heard h;
  p.use(&play, h);
  run(p, h, 0, 96);
  p.tick(96, 96000, 1000);
  p.play(96001, h);
  const std::vector<Made> made = two();
  size_t ons = 0;
  for (int part = 0; part < 2; ++part)
    for (const N& n : made[static_cast<size_t>(part)].notes) {
      const auto at = [&](double frame, bool on) {
        return std::any_of(h.all.begin(), h.all.end(), [&](const Heard::One& x) { return x.part == part && x.on == on && x.key == n.key && std::fabs(x.frame - frame) < 1e-6; });
      };
      TEST_ASSERT_TRUE(at(n.at * 125.0, true));
      TEST_ASSERT_TRUE(at((n.at + n.length) * 125.0, false));
      ++ons;
    }
  TEST_ASSERT_EQUAL(2 * ons, h.all.size());
  for (size_t k = 1; k < h.all.size(); ++k) TEST_ASSERT_TRUE(h.all[k].frame >= h.all[k - 1].frame);  // (a port's queue is read in order)
  TEST_ASSERT_TRUE(p.over());
}

static void test_it_comes_round() {
  Play play;
  TEST_ASSERT_TRUE(play.read(bytesOf(192, 12000, 768, true, two())));
  Player p;
  Heard h;
  p.use(&play, h);
  run(p, h, 0, 96 * 3);
  TEST_ASSERT_EQUAL(3 * 8, std::count_if(h.all.begin(), h.all.end(), [](const Heard::One& x) { return x.on; }));
  TEST_ASSERT_TRUE(std::any_of(h.all.begin(), h.all.end(), [](const Heard::One& x) { return x.on && x.part == 1 && x.key == 38 && std::fabs(x.frame - (2 * 768 + 384) * 125.0) < 1e-6; }));
  TEST_ASSERT_FALSE(p.over());
}

static void test_nothing_hangs() {
  Play play, other;
  TEST_ASSERT_TRUE(play.read(bytesOf(192, 12000, 768, true, two())));
  TEST_ASSERT_TRUE(other.read(bytesOf(192, 12000, 768, false, {two()[0]})));
  // (stopped anywhere, begun again from the top or from elsewhere, another play put in its place)
  for (uint32_t at = 1; at < 200; at += 3) {
    Player p;
    Heard h;
    p.use(&play, h);
    run(p, h, 0, at);
    p.stop(h);
    TEST_ASSERT_EQUAL_INT(0, h.sounding());
    run(p, h, at * 7, at * 7 + 40);
    p.tick(3, 1e6, 1000);  // (the clock jumps back: what sounds ends there)
    p.play(1e6 + 1, h);
    TEST_ASSERT_TRUE(h.sounding() <= 1);
    p.use(&other, h);
    TEST_ASSERT_EQUAL_INT(0, h.sounding());
    run(p, h, 0, 100);
    p.play(1e9, h);
    p.use(nullptr, h);
    TEST_ASSERT_EQUAL_INT(0, h.sounding());
    p.tick(1, 0, 1000), p.play(1000, h), p.stop(h);
  }
}

static void test_from_anywhere() {
  Play play;
  TEST_ASSERT_TRUE(play.read(bytesOf(192, 12000, 768, true, two())));
  Player p;
  Heard h;
  p.use(&play, h);
  run(p, h, 96 + 40, 96 + 96, 96 + 40);  // (tick 40 is 320 of 768: the snare at 384 is the first)
  TEST_ASSERT_EQUAL_UINT8(38, h.all[0].key);
  TEST_ASSERT_EQUAL_FLOAT(64 * 125.0f, static_cast<float>(h.all[0].frame));
}

static void test_more_at_once_than_it_counts() {
  Made m = two()[0];
  m.notes.clear();
  for (uint32_t k = 0; k < 100; ++k) m.notes.push_back({k, 2000 - k, static_cast<uint8_t>(k), 100});
  Play play;
  TEST_ASSERT_TRUE(play.read(bytesOf(192, 12000, 4000, false, {m})));
  Player p;
  Heard h;
  p.use(&play, h);
  run(p, h, 0, 600);
  TEST_ASSERT_EQUAL_INT(0, h.sounding());
  TEST_ASSERT_EQUAL(200, h.all.size());
}

static void test_the_one_universe_is_held_to() {
  const Bytes b = bytesOf(192, 9650, 768, true, two());
  std::string now;
  for (size_t k = 0; k < b.size(); ++k) {
    char x[4];
    std::snprintf(x, sizeof(x), "%02x", b[k]);
    now += x;
    if (k % 48 == 47 || k + 1 == b.size()) now += '\n';
  }
  const std::string path = std::string(__FILE__).substr(0, std::string(__FILE__).rfind('/') + 1) + "play.txt";
  if (const char* w = std::getenv("MC_PLAY"); w && std::strcmp(w, "write") == 0)
    if (FILE* f = std::fopen(path.c_str(), "w")) std::fputs(now.c_str(), f), std::fclose(f);
  std::string kept;
  if (FILE* f = std::fopen(path.c_str(), "r")) {
    for (int c; (c = std::fgetc(f)) != EOF;) kept += static_cast<char>(c);
    std::fclose(f);
  }
  TEST_ASSERT_EQUAL_STRING(kept.c_str(), now.c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_play_is_read);
  RUN_TEST(test_what_is_no_play_is_refused);
  RUN_TEST(test_every_note_at_its_frame);
  RUN_TEST(test_it_comes_round);
  RUN_TEST(test_nothing_hangs);
  RUN_TEST(test_from_anywhere);
  RUN_TEST(test_more_at_once_than_it_counts);
  RUN_TEST(test_the_one_universe_is_held_to);
  return UNITY_END();
}
