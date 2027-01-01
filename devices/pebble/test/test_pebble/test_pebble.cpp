// Pebble as declared, played on the computer: its pads through its keys, what they pass and its instrument, as the
// library's runtime puts them together (microcell/device/run.h) without the board.
#include <microcell/cells/instrument.h>
#include <microcell/cells/processor.h>
#include <microcell/cells/value.h>
#include <microcell/device/keys.h>
#include <microcell/route/router.h>
#include <unity.h>

#include <cmath>
#include <set>
#include <vector>

#include "../../src/piece.h"

using namespace mc;
using cells::Processor;
using device::Sets;
using pebble::SPEC;

void setUp() {}
void tearDown() {}

namespace {
constexpr double RATE = 48000;

const mc::ControlTable TABLE(SPEC.decl);
int controlAt(const char* id) {
  for (uint16_t i = 0; i < TABLE.size(); ++i)
    if (std::strcmp(TABLE.at(i).id, id) == 0) return i;
  TEST_FAIL_MESSAGE(id);
  return -1;
}
std::vector<uint8_t> code(const device::Code& c) { return {c.data, c.data + c.size}; }

// A half second of key C3 with the knob of a control at `v`: its samples
std::vector<float> played(const std::vector<uint8_t>& instrument, const char* control, float v) {
  cells::Instrument in;
  TEST_ASSERT_TRUE_MESSAGE(in.begin(instrument.data(), instrument.size(), RATE, SPEC.voice), in.why().c_str());
  if (control) {
    bool found = false;
    for (int k = 0; k < in.knobs(); ++k)
      if (std::strcmp(in.knobName(k), SPEC.settings[controlAt(control)].cell) == 0) in.turn(k, v), found = true;
    TEST_ASSERT_TRUE_MESSAGE(found, control);
  }
  cells::Instrument::Key key;
  TEST_ASSERT_TRUE(in.press(48, .8f, &key));
  std::vector<float> out(24000);
  for (size_t at = 0; at < out.size(); at += 64) in.render(&out[at], 64);
  return out;
}
// How much of a sound is in its upper part: its steps from sample to sample over its level
double brightness(const std::vector<float>& x) {
  double step = 0, level = 0;
  for (size_t k = 1; k < x.size(); ++k) step += (x[k] - x[k - 1]) * (x[k] - x[k - 1]), level += x[k] * x[k];
  TEST_ASSERT_TRUE_MESSAGE(level > 1e-3, "silent");
  return step / level;
}

struct Note {
  double at;
  int key;
};
// What its pads make of `seconds` with pad `pad` touched for the first `held` of them
std::vector<Note> touched(const std::vector<uint8_t>& processor, uint8_t pad, double held, double seconds, double bpm) {
  Processor p;
  TEST_ASSERT_TRUE_MESSAGE(p.begin(processor.data(), processor.size()), p.error().c_str());
  device::Keys keys(SPEC.pads);
  std::vector<Note> notes;
  std::set<int> down;
  const auto put = [&](const MidiMsg& m, double f) {
    if (m.isNoteOn()) notes.push_back({f, m.data1}), down.insert(m.data1);
    else if (m.isNoteOff()) down.erase(m.data1);
  };
  const auto hand = [&](const MidiMsg& m) { m.isNoteOn() ? p.noteOn(m.data1, m.data2) : (void)p.noteOff(m.data1); };
  p.follow(Processor::Run::Triggered, Processor::Transpose::Chord);
  keys.press(pad, .8f, hand);
  double next = -1;
  uint32_t tick = 0;
  bool running = false, off = false;
  const double every = RATE * 60 / bpm / 24;
  for (double now = 0; now < seconds * RATE; now += 48) {
    if (!off && now >= held * RATE) off = true, keys.release(pad, hand);
    const double until = now + 256;
    for (; running && next < until; next += every) p.tick(tick++, next, every);
    p.play(until, put);
    if (const bool want = p.holding() && (running || p.set()); want != running) {
      running = want;
      if (running) next = now + 192, tick = 0;
      else p.stop(put);
    }
    if (p.asked()) p.take();
    else if (p.ahead() < 3 * cells::live::WINDOW) p.lay();
  }
  TEST_ASSERT_TRUE_MESSAGE(down.empty(), "a note hangs");
  return notes;
}
}  // namespace

void test_its_declaration_is_sound() {
  TEST_ASSERT_EQUAL(-1, TABLE.firstProblem());
  TEST_ASSERT_EQUAL(8, SPEC.decl.identityModel);
  TEST_ASSERT_EQUAL(sizeof(pebble::PADS), SPEC.pads.count);
}

void test_the_knob_moves_the_filter() {
  const std::vector<uint8_t> in = code(SPEC.instrument);
  const double low = brightness(played(in, "knob", .05f)), high = brightness(played(in, "knob", .95f));
  TEST_ASSERT_TRUE(high > 2 * low);
  // (the knob is an input of its own, and its route leads to that control)
  TEST_ASSERT_EQUAL(1, SPEC.decl.routeCount);
  TEST_ASSERT_EQUAL(SPEC.pots[0].input, SPEC.decl.routes[0].source);
  TEST_ASSERT_EQUAL(TABLE.at(static_cast<uint16_t>(controlAt("knob"))).nrpn, SPEC.decl.routes[0].number);
}

void test_a_pad_plays_its_chord_as_an_arpeggio() {
  const std::vector<Note> n = touched(code(SPEC.processor), 0, 2, 3, SPEC.bpm);
  // four a beat at 100 beats a minute for two seconds, up through its chord over two octaves: C3 Eb3 G3 C4 Eb4 G4
  const int up[] = {48, 51, 55, 60, 63, 67};
  TEST_ASSERT_INT_WITHIN(1, 13, static_cast<int>(n.size()));
  for (size_t k = 0; k < n.size(); ++k) {
    TEST_ASSERT_EQUAL(up[k % 6], n[k].key);
    if (k) TEST_ASSERT_FLOAT_WITHIN(2, 7200, n[k].at - n[k - 1].at);
  }
}

void test_every_slider_is_written_into_its_half_and_plays() {
  for (uint16_t i = 0; i < TABLE.size(); ++i) {
    const device::Setting& s = SPEC.settings[i];
    if (s.what != Sets::Instrument && s.what != Sets::Processor) continue;
    const std::vector<uint8_t> half = code(s.what == Sets::Instrument ? SPEC.instrument : SPEC.processor);
    TEST_ASSERT_TRUE_MESSAGE(cells::value::set(half.data(), half.size(), s.at, TABLE.at(i).def) == half, TABLE.at(i).id);
    for (float v : {TABLE.at(i).lo, TABLE.at(i).hi}) {
      const std::vector<uint8_t> now = cells::value::set(half.data(), half.size(), s.at, v);
      TEST_ASSERT_FALSE_MESSAGE(now.empty(), TABLE.at(i).id);
      if (s.what == Sets::Instrument) brightness(played(now, nullptr, 0));
      else TEST_ASSERT_TRUE_MESSAGE(touched(now, 0, 2, 3, SPEC.bpm).size() > 2, TABLE.at(i).id);
    }
  }
  // the order, downwards: its first note is its highest
  const std::vector<uint8_t> p = code(SPEC.processor);
  const std::vector<Note> down = touched(cells::value::set(p.data(), p.size(), SPEC.settings[controlAt("order")].at, 1), 0, 1, 2, SPEC.bpm);
  TEST_ASSERT_EQUAL(67, down.at(0).key);
}

void test_a_note_two_pads_share_ends_with_the_last() {
  device::Keys keys(SPEC.pads);
  std::vector<int> said;
  const auto put = [&](const MidiMsg& m) { said.push_back(m.isNoteOn() ? m.data1 : -m.data1); };
  keys.press(0, 1, put);  // 0 3 7
  keys.press(2, 1, put);  // -4 0 3
  TEST_ASSERT_TRUE((said == std::vector<int>{48, 51, 55, 44}));
  said.clear();
  keys.release(0, put);
  TEST_ASSERT_TRUE((said == std::vector<int>{-55}));
  keys.release(0, put), keys.release(2, put);
  TEST_ASSERT_TRUE((said == std::vector<int>{-55, -44, -48, -51}));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_its_declaration_is_sound);
  RUN_TEST(test_the_knob_moves_the_filter);
  RUN_TEST(test_a_pad_plays_its_chord_as_an_arpeggio);
  RUN_TEST(test_every_slider_is_written_into_its_half_and_plays);
  RUN_TEST(test_a_note_two_pads_share_ends_with_the_last);
  return UNITY_END();
}
