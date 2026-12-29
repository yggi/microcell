// The event processor before an instrument (cells/processor.h): cells' own Sequencer and Arpeggiator over keys held,
// played by a clock, against the same piece laid whole (live.h Score, which cells' vectors hold).
#include <microcell/cells/processor.h>
#include <microcell/cells/step_writer.h>
#include <microcell/cells/steps.h>
#include <microcell/ui/json.h>
#include <unity.h>

#include <map>
#include <string>
#include <vector>

#include "sequencer_vectors.h"
#include "steps_vectors.h"

using namespace mc;
using cells::Processor;
namespace live = mc::cells::live;
namespace json = mc::ui::json;

void setUp() {}
void tearDown() {}

// yggi/cells v0.40.1 fixtures/native/processor-sequencer.json, processor-arpeggiator.json and processor-transpose.json, encoded again at v0.42.0
static const std::vector<uint8_t> SEQUENCER = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0x87, 0xd2, 0xa1, 0x96, 0x0e, 0x03, 0x00, 0x0f, 0x04, 0x6b, 0x65, 0x79, 0x73, 0x02, 0x69,
    0x6e, 0x07, 0x69, 0x6e, 0x4c, 0x65, 0x76, 0x65, 0x6c, 0x03, 0x62, 0x61, 0x72, 0x01, 0x61, 0x01, 0x62, 0x01, 0x63, 0x01,
    0x64, 0x01, 0x65, 0x01, 0x66, 0x01, 0x67, 0x01, 0x69, 0x01, 0x68, 0x01, 0x6a, 0x01, 0x6b, 0x01, 0x02, 0x36, 0x6e, 0x00,
    0x01, 0x04, 0x2a, 0x2d, 0x2b, 0x2d, 0x00, 0x03, 0x01, 0x03, 0x02, 0x01, 0x03, 0x00, 0x08, 0x0f, 0x62, 0x61, 0x72, 0x2f,
    0x70, 0x61, 0x72, 0x61, 0x6d, 0x3a, 0x73, 0x77, 0x69, 0x6e, 0x67, 0x00, 0x01, 0x01, 0x0a, 0x01, 0x0a, 0x00, 0x02, 0x00,
    0x0a, 0x62, 0x2f, 0x70, 0x61, 0x72, 0x61, 0x6d, 0x3a, 0x62, 0x79, 0x00, 0x00, 0x00, 0x08, 0x00, 0x02, 0x00, 0x10, 0x00,
    0x07, 0x64, 0x2f, 0x62, 0x72, 0x61, 0x69, 0x64, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x05, 0x2e, 0x35,
    0x21, 0x31, 0x36, 0x07, 0x65, 0x2f, 0x62, 0x72, 0x61, 0x69, 0x64, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00,
    0x04, 0x30, 0x21, 0x31, 0x36, 0x0d, 0x68, 0x2f, 0x70, 0x61, 0x72, 0x61, 0x6d, 0x3a, 0x76, 0x61, 0x6c, 0x75, 0x65, 0x00,
    0x01, 0x00, 0x2f, 0x00, 0x5f, 0x00, 0x30, 0x00, 0x07, 0x69, 0x2f, 0x62, 0x72, 0x61, 0x69, 0x64, 0x03, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x20, 0x00, 0x53, 0x30, 0x2a, 0x26, 0x6b, 0x3f, 0x21, 0x32, 0x20, 0x31, 0x32, 0x2a, 0x26, 0x6b, 0x3f,
    0x20, 0x30, 0x2a, 0x26, 0x6b, 0x3f, 0x20, 0x33, 0x2a, 0x26, 0x6b, 0x3f, 0x20, 0x7e, 0x20, 0x37, 0x2a, 0x26, 0x6b, 0x3f,
    0x20, 0x30, 0x2a, 0x26, 0x6b, 0x3f, 0x21, 0x32, 0x20, 0x31, 0x32, 0x2a, 0x26, 0x6b, 0x3f, 0x20, 0x7e, 0x20, 0x31, 0x30,
    0x2a, 0x26, 0x6b, 0x3f, 0x20, 0x30, 0x2a, 0x26, 0x6b, 0x3f, 0x20, 0x37, 0x2a, 0x26, 0x6b, 0x3f, 0x20, 0x31, 0x32, 0x2a,
    0x26, 0x6b, 0x3f, 0x20, 0x33, 0x2a, 0x26, 0x6b, 0x3f, 0x07, 0x6a, 0x2f, 0x62, 0x72, 0x61, 0x69, 0x64, 0x03, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x1b, 0x31, 0x20, 0x2e, 0x35, 0x21, 0x33, 0x20, 0x31, 0x20, 0x2e, 0x35, 0x21, 0x33,
    0x20, 0x31, 0x20, 0x2e, 0x35, 0x21, 0x33, 0x20, 0x31, 0x20, 0x2e, 0x35, 0x21, 0x33, 0x07, 0x6b, 0x2f, 0x62, 0x72, 0x61,
    0x69, 0x64, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x04, 0x31, 0x21, 0x31, 0x36, 0xbd, 0xdb, 0x08, 0x3e,
    0x8a, 0x3f, 0x8a, 0x40, 0x09, 0x01, 0xc0, 0x69, 0x08, 0x26, 0x00, 0x89, 0x55, 0xc1, 0x22, 0x3d, 0x2e, 0x23, 0x00, 0x17,
    0x6d, 0x08, 0x28, 0x05, 0x8a, 0x28, 0x05, 0x03, 0x2e, 0x09, 0x01, 0xc1, 0x55, 0x2f, 0x01, 0xbe, 0x55, 0x5d, 0x0e, 0xb1,
    0x06, 0x2d, 0x0a, 0x31, 0x0a, 0x34, 0x87, 0x06, 0x0d, 0x30, 0x0a, 0x2d, 0x0a, 0x31, 0x87, 0x06, 0x0d, 0x34, 0x0a, 0x0d,
    0x30, 0x0a, 0x2d, 0x0a, 0x32, 0x87, 0x06, 0x0d, 0x32, 0x0a, 0x0d, 0x2e, 0x0a, 0x2f, 0x07, 0x01, 0xbf, 0x56, 0xf7, 0x55,
    0x5d, 0x0e, 0xb1, 0xae, 0xa8, 0x06, 0xa8, 0x08, 0x28, 0x06, 0x01, 0xc2, 0x55, 0x5d, 0x0b, 0x6d, 0x08, 0x31, 0x8a, 0x2e,
    0x03, 0x35, 0x89, 0x2d, 0x01, 0xc3, 0x5c, 0xbe, 0xa1, 0x91, 0x02, 0xa1, 0x90, 0x02, 0x55, 0xbe, 0x2d, 0x01, 0xc4, 0x55,
    0xc2, 0x6d, 0x08, 0x28, 0x05, 0x10, 0x24, 0x10, 0x09, 0x01, 0xc5, 0x55, 0xc2, 0x6d, 0x08, 0x2d, 0x10, 0x24, 0x10, 0x09,
    0x01, 0xc6, 0x5a, 0xa7, 0x56, 0xb9, 0xc2, 0x50, 0x02, 0x5a, 0x70, 0x40, 0x22, 0xb0, 0x01, 0xc4, 0x22, 0xad, 0x01, 0xc5,
    0x22, 0xc1, 0x01, 0x45, 0x01, 0xc7, 0x06, 0x08, 0xc3, 0x8c, 0xc8, 0x8c, 0x49, 0x89, 0x8b, 0xca, 0x8b, 0x46, 0x07, 0x01,
    0xc9, 0x6d, 0x08, 0x0d, 0x24, 0x18, 0x8a, 0x0d, 0x24, 0x30, 0x03, 0x24, 0x18, 0x09, 0x01, 0xc8, 0x55, 0xc2, 0x22, 0x27,
    0xc4, 0x22, 0x10, 0xc5, 0x6d, 0x08, 0x2d, 0x0b, 0x4b, 0x13, 0x10, 0xaf, 0x39, 0x0b, 0x4b, 0x93, 0x2d, 0x0b, 0x4b, 0x93,
    0x30, 0x0b, 0x4b, 0x93, 0x99, 0x34, 0x0b, 0x4b, 0x93, 0x2d, 0x0b, 0x4b, 0x13, 0x10, 0xaf, 0x39, 0x0b, 0x4b, 0x93, 0x99,
    0x37, 0x0b, 0x4b, 0x93, 0x2d, 0x0b, 0x4b, 0x93, 0x34, 0x0b, 0x4b, 0x93, 0x39, 0x0b, 0x4b, 0x93, 0x30, 0x0b, 0x4b, 0x13,
    0x09, 0x01, 0xca, 0x56, 0xf7, 0x55, 0xc2, 0x6d, 0x08, 0xae, 0x28, 0x05, 0x10, 0xb0, 0xae, 0x28, 0x05, 0x10, 0xb0, 0xae,
    0x28, 0x05, 0x10, 0xb0, 0xae, 0x28, 0x05, 0x10, 0x30, 0x09, 0x01, 0xcb, 0x55, 0xc2, 0x6d, 0x08, 0x2e, 0x10, 0x24, 0x10,
    0x09, 0x01, 0xbd, 0x56, 0xa1, 0xf7, 0x01, 0x06, 0xc7, 0x8b, 0x3f, 0x07};
static const std::vector<uint8_t> ARPEGGIATOR = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0x87, 0xd2, 0xa1, 0x96, 0x0e, 0x02, 0x00, 0x06, 0x04, 0x6b, 0x65, 0x79, 0x73, 0x02, 0x69,
    0x6e, 0x07, 0x69, 0x6e, 0x4c, 0x65, 0x76, 0x65, 0x6c, 0x03, 0x62, 0x61, 0x72, 0x01, 0x61, 0x01, 0x62, 0x00, 0x00, 0x03,
    0x04, 0x2a, 0x2d, 0x2b, 0x2d, 0x0a, 0x6c, 0x61, 0x74, 0x63, 0x68, 0x20, 0x67, 0x61, 0x70, 0x73, 0x1a, 0x75, 0x70, 0x20,
    0x64, 0x6f, 0x77, 0x6e, 0x20, 0x75, 0x70, 0x64, 0x6f, 0x77, 0x6e, 0x20, 0x70, 0x6c, 0x61, 0x79, 0x65, 0x64, 0x20, 0x70,
    0x69, 0x63, 0x6b, 0x00, 0x03, 0x01, 0x03, 0x02, 0x01, 0x03, 0x00, 0x05, 0x08, 0x61, 0x2f, 0x63, 0x68, 0x6f, 0x69, 0x63,
    0x65, 0x01, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x05, 0x6c, 0x61, 0x74, 0x63, 0x68, 0x04, 0x67, 0x61,
    0x70, 0x73, 0x0a, 0x61, 0x2f, 0x70, 0x61, 0x72, 0x61, 0x6d, 0x3a, 0x62, 0x79, 0x00, 0x00, 0x00, 0x08, 0x00, 0x02, 0x00,
    0x10, 0x00, 0x0e, 0x61, 0x2f, 0x70, 0x61, 0x72, 0x61, 0x6d, 0x3a, 0x6c, 0x65, 0x67, 0x61, 0x74, 0x6f, 0x00, 0x01, 0x01,
    0x0a, 0x01, 0x02, 0x00, 0x02, 0x00, 0x0a, 0x61, 0x2f, 0x63, 0x68, 0x6f, 0x69, 0x63, 0x65, 0x23, 0x31, 0x01, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x05, 0x02, 0x75, 0x70, 0x04, 0x64, 0x6f, 0x77, 0x6e, 0x06, 0x75, 0x70, 0x64, 0x6f,
    0x77, 0x6e, 0x06, 0x70, 0x6c, 0x61, 0x79, 0x65, 0x64, 0x04, 0x70, 0x69, 0x63, 0x6b, 0x0c, 0x61, 0x2f, 0x70, 0x61, 0x72,
    0x61, 0x6d, 0x3a, 0x6c, 0x61, 0x70, 0x73, 0x00, 0x02, 0x00, 0x04, 0x00, 0x02, 0x00, 0x08, 0x00, 0xbd, 0xdb, 0x08, 0x3e,
    0x8a, 0x3f, 0x8a, 0x40, 0x09, 0x01, 0xc0, 0x69, 0x08, 0x26, 0x00, 0x89, 0x55, 0x2f, 0x01, 0xbe, 0x55, 0x5d, 0x0e, 0xb1,
    0x06, 0x2d, 0x0a, 0x31, 0x0a, 0x34, 0x87, 0x06, 0x0d, 0x30, 0x0a, 0x2d, 0x0a, 0x31, 0x87, 0x06, 0x0d, 0x34, 0x0a, 0x0d,
    0x30, 0x0a, 0x2d, 0x0a, 0x32, 0x87, 0x06, 0x0d, 0x32, 0x0a, 0x0d, 0x2e, 0x0a, 0x2f, 0x07, 0x01, 0xbf, 0x56, 0xf7, 0x55,
    0x5d, 0x0e, 0xb1, 0xae, 0xa8, 0x06, 0xa8, 0x08, 0x28, 0x06, 0x01, 0xc1, 0x5c, 0xbe, 0x22, 0x91, 0x02, 0x6d, 0x08, 0x2e,
    0x8a, 0x2d, 0x03, 0x2e, 0x8a, 0x26, 0x01, 0x89, 0x55, 0x5d, 0x0b, 0x6d, 0x08, 0x31, 0x8a, 0x2e, 0x03, 0x35, 0x89, 0x22,
    0x27, 0x6d, 0x08, 0x28, 0x05, 0x8a, 0x28, 0x01, 0x03, 0x2e, 0x89, 0x21, 0xe6, 0x01, 0x08, 0x6d, 0x08, 0x2d, 0x8a, 0x2d,
    0x03, 0x31, 0x8a, 0x26, 0x02, 0x09, 0x8a, 0x6d, 0x08, 0x2f, 0x8a, 0x2e, 0x03, 0x31, 0x09, 0x09, 0x01, 0xc2, 0x5a, 0x27,
    0x56, 0xb9, 0xc2, 0x50, 0x02, 0x5a, 0x70, 0x40, 0x01, 0xbd, 0x56, 0xa1, 0xf7, 0x01, 0x06, 0xc1, 0x8b, 0xbf, 0x8b, 0x42,
    0x07};
static const std::vector<uint8_t> TRANSPOSE = {
    0x43, 0x45, 0x4c, 0x42, 0x02, 0x87, 0xd2, 0xa1, 0x96, 0x0e, 0x02, 0x00, 0x06, 0x04, 0x6b, 0x65, 0x79, 0x73, 0x02, 0x69,
    0x6e, 0x07, 0x69, 0x6e, 0x4c, 0x65, 0x76, 0x65, 0x6c, 0x03, 0x62, 0x61, 0x72, 0x01, 0x61, 0x01, 0x62, 0x00, 0x00, 0x01,
    0x04, 0x2a, 0x2d, 0x2b, 0x2d, 0x00, 0x03, 0x01, 0x03, 0x02, 0x01, 0x03, 0x00, 0x01, 0x0d, 0x61, 0x2f, 0x70, 0x61, 0x72,
    0x61, 0x6d, 0x3a, 0x76, 0x61, 0x6c, 0x75, 0x65, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5f, 0x00, 0x60, 0x00, 0xbd, 0xdb, 0x08,
    0x3e, 0x8a, 0x3f, 0x8a, 0x40, 0x09, 0x01, 0xc0, 0x69, 0x08, 0x26, 0x00, 0x89, 0x55, 0x2f, 0x01, 0xbe, 0x06, 0x2d, 0x0a,
    0x31, 0x0a, 0x34, 0x07, 0x01, 0xbf, 0x56, 0xf7, 0x2e, 0x01, 0xc1, 0x55, 0xbe, 0x6d, 0x08, 0x2d, 0x8a, 0x0d, 0x24, 0x30,
    0x03, 0x24, 0x30, 0x09, 0x01, 0xc2, 0x5a, 0x27, 0x56, 0xb9, 0xc2, 0x50, 0x02, 0x5a, 0x70, 0x40, 0x01, 0xbd, 0x56, 0xa1,
    0xf7, 0x01, 0x06, 0x08, 0xbe, 0x8c, 0x41, 0x89, 0x8b, 0xbf, 0x8b, 0x42, 0x07};

namespace {

struct Played {
  double at, end;  // frames
  int key, velocity;
};

// A device: a clock of its own told 256 frames ahead, the player every 48 frames, the planner when it gets its turn
struct Rig {
  Processor p;
  std::vector<Played> notes;
  std::map<int, size_t> down;
  double now = 0, next = -1, bpm = 120, lastPut = 0;
  uint32_t tick = 0;
  bool planner = true, ordered = true, strays = false;

  explicit Rig(const std::vector<uint8_t>& code) {
    TEST_ASSERT_TRUE_MESSAGE(p.begin(code.data(), code.size()), p.error().c_str());
    p.follow(Processor::Run::Gated, Processor::Transpose::Chord);
  }
  void put(const MidiMsg& m, double frame) {
    if (frame < 0) frame = std::max(now, lastPut);  // (at once: after what is queued already)
    if (frame < lastPut - 1e-6) ordered = false;
    lastPut = frame;
    if (m.isNoteOn()) {
      if (down.count(m.data1)) strays = true;
      down[m.data1] = notes.size(), notes.push_back({frame, -1, m.data1, m.data2});
    } else {
      if (!down.count(m.data1)) strays = true;
      else notes[down[m.data1]].end = frame, down.erase(m.data1);
    }
  }
  void start() { next = now + 192, tick = 0; }
  void stop() {
    next = -1;
    p.stop([&](const MidiMsg& m, double f) { put(m, f); });
  }
  void plan() {
    if (p.asked()) p.take();
    else if (p.ahead() < 3 * live::WINDOW) p.lay();
  }
  void run(double frames) {
    for (const double to = now + frames; now < to; now += 48) {
      const double until = now + 256, every = 48000 * 60.0 / bpm / 24;
      for (; next >= 0 && next < until; next += every) p.tick(tick++, next, every);
      p.play(until, [&](const MidiMsg& m, double f) { put(m, f); });
      if (planner) plan();
    }
  }
};

// What the piece plays over keys held from the start, laid whole: at, end in seconds
std::vector<Played> whole(const std::vector<uint8_t>& code, const std::vector<int>& keys, double seconds) {
  cells::bytecode::Bytecode b;
  cells::Parser parser;
  TEST_ASSERT_TRUE(b.read(code.data(), code.size()) && parser.parse(b));
  live::Score s;
  TEST_ASSERT_TRUE(s.begin(parser.cells, keys, std::vector<int>(keys.size(), 100)));
  struct {
    std::vector<Played> got;
    bool push(const live::Cue& c) {
      if (c.sends && !c.isBend && !c.isPoint && !c.isLevel && !c.isRelease) got.push_back({c.at, c.at + c.dur, c.send[0].note, c.send[0].velocity});
      return true;
    }
  } q;
  s.fill(q, static_cast<long>(seconds * 48000));
  return q.got;
}

void same(const std::vector<Played>& want, const std::vector<Played>& got, double from, double bpm, double seconds) {
  size_t k = 0;
  for (const Played& w : want) {
    if (w.at * 120 / bpm >= seconds) break;
    TEST_ASSERT_TRUE_MESSAGE(k < got.size(), "a note is missing");
    TEST_ASSERT_EQUAL(w.key, got[k].key);
    TEST_ASSERT_EQUAL(w.velocity, got[k].velocity);
    TEST_ASSERT_FLOAT_WITHIN(1, from + w.at * 48000 * 120 / bpm, got[k].at);
    if (got[k].end >= 0) TEST_ASSERT_FLOAT_WITHIN(1, from + w.end * 48000 * 120 / bpm, got[k].end);
    k++;
  }
  TEST_ASSERT_EQUAL(k, got.size());
  TEST_ASSERT_TRUE(k > 8);
}

}  // namespace

void test_it_plays_what_cells_does_at_any_tempo() {
  for (const auto* code : {&SEQUENCER, &ARPEGGIATOR})
    for (double bpm : {120.0, 93.0, 240.0, 40.0}) {
      Rig r(*code);
      r.bpm = bpm;
      r.p.follow(Processor::Run::Triggered, Processor::Transpose::Chord);
      for (int k : {60, 64, 67}) r.p.noteOn(static_cast<uint8_t>(k), 100);
      TEST_ASSERT_FALSE(r.p.set());
      r.run(480);
      TEST_ASSERT_TRUE(r.p.set());
      TEST_ASSERT_EQUAL(0, r.notes.size());
      r.start();
      const double from = r.next;
      r.run(48000 * 8);
      // (told up to 256 frames ahead)
      same(whole(*code, {60, 64, 67}, 17), r.notes, from, bpm, (r.now + 208 - from) / 48000);
      TEST_ASSERT_TRUE(r.ordered);
      TEST_ASSERT_FALSE(r.strays);
    }
}

// Pressed while the clock runs, or changed: heard at the next step, on the beat's grid
void test_new_keys_are_heard_at_the_next_step() {
  Rig r(ARPEGGIATOR);
  r.start();
  const double from = r.next;
  r.run(48000 * 1.01);
  TEST_ASSERT_EQUAL(0, r.notes.size());
  r.p.noteOn(60, 100);
  const double pressed = r.now;
  r.run(24000);
  TEST_ASSERT_TRUE(r.notes.size() > 1);
  const double step = r.notes[1].at - r.notes[0].at;
  TEST_ASSERT_TRUE(r.notes[0].at - pressed < step + 1);
  TEST_ASSERT_FLOAT_WITHIN(.02, 0, std::remainder((r.notes[0].at - from) / step, 1.0));
  const size_t before = r.notes.size();
  r.p.noteOff(60), r.p.noteOn(72, 100);
  const double changed = r.now;
  r.run(24000);
  for (size_t k = before; k < r.notes.size(); k++)
    if (r.notes[k].at > changed + 400) TEST_ASSERT_TRUE(r.notes[k].key >= 72);
  TEST_ASSERT_TRUE(r.notes[before].at - changed < step + 1);
  TEST_ASSERT_TRUE(r.ordered);
  TEST_ASSERT_FALSE(r.strays);
}

void test_no_key_no_note() {
  Rig r(SEQUENCER);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  r.run(48000);
  r.p.noteOff(60);
  r.planner = false;  // (at once, whatever the planner is doing)
  const size_t n = r.notes.size();
  const double let = r.now;
  r.run(48000);
  TEST_ASSERT_EQUAL(n, r.notes.size());
  TEST_ASSERT_TRUE(r.down.empty());
  for (const Played& x : r.notes) TEST_ASSERT_TRUE(x.end < let + 48000 * .5);
}

// Stopped, what sounds ends and the next start is from the top, its first note on time
void test_stopped_it_starts_again_from_the_top() {
  Rig r(SEQUENCER);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  r.run(48000 * 1.3);
  r.stop();
  TEST_ASSERT_TRUE(r.down.empty());
  r.run(2400);
  r.notes.clear();
  r.start();
  const double from = r.next;
  r.run(48000 * 4);
  same(whole(SEQUENCER, {60}, 5), r.notes, from, 120, (r.now + 208 - from) / 48000);
  TEST_ASSERT_FALSE(r.strays);
}

// A planner kept away for a while, longer than what is laid: notes are missed, none is late or hangs, and it is back
// in its place
void test_a_late_planner_misses_notes_and_catches_up() {
  Rig r(SEQUENCER);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  const double from = r.next;
  r.run(48000);
  r.planner = false;
  r.run(48000);
  TEST_ASSERT_TRUE(r.p.ahead() < 0);
  r.planner = true;
  r.run(48000 * 3);
  TEST_ASSERT_TRUE(r.p.ahead() > 0);
  TEST_ASSERT_TRUE(r.ordered);
  TEST_ASSERT_FALSE(r.strays);
  const auto want = whole(SEQUENCER, {60}, 6);
  size_t found = 0;
  for (const Played& x : r.notes) {
    bool there = false;
    for (const Played& w : want) there = there || (w.key == x.key && std::fabs(from + w.at * 48000 - x.at) < 1);
    TEST_ASSERT_TRUE(there);
    found += x.at > from + 2.2 * 48000;
  }
  TEST_ASSERT_TRUE(found > 8);
}

// Many changes at any time: never a note hanging, never out of order
void test_keys_at_random_leave_nothing_hanging() {
  uint32_t seed = 7;
  auto draw = [&](uint32_t n) { return seed = seed * 1664525 + 1013904223, (seed >> 8) % n; };
  for (const auto* code : {&SEQUENCER, &ARPEGGIATOR}) {
    Rig r(*code);
    r.start();
    for (int k = 0; k < 1500; k++) {
      const uint8_t key = static_cast<uint8_t>(48 + draw(24));
      if (draw(2)) r.p.noteOn(key, static_cast<uint8_t>(1 + draw(127)));
      else r.p.noteOff(key);
      if (draw(40) == 0) r.stop(), r.start();
      if (draw(40) == 0) r.p.letGo();
      if (draw(40) == 0) r.p.follow(static_cast<Processor::Run>(draw(3)), static_cast<Processor::Transpose>(draw(5)));
      r.planner = draw(10) > 0;
      r.bpm = 40 + draw(200);
      r.run(48 * (1 + draw(100)));
    }
    r.planner = true;
    TEST_ASSERT_TRUE(r.ordered);
    TEST_ASSERT_FALSE(r.strays);
    TEST_ASSERT_TRUE(r.notes.size() > 100);
    r.p.follow(Processor::Run::Gated, Processor::Transpose::Chord);
    r.p.letGo();
    r.run(48000 * 3);
    TEST_ASSERT_TRUE(r.down.empty());
  }
}

// ---- how it is run, and what it is played over (follow)

namespace {
// What was played from `at` on, as whole() says a piece over `key` is: from its top there
void runs(const std::vector<Played>& got, int key, double top, double from, double to) {
  std::vector<Played> want;
  for (const Played& w : whole(SEQUENCER, {key}, (to - top) / 48000 + 1))
    if (top + w.at * 48000 >= from - 1 && top + w.at * 48000 < to) want.push_back(w);
  size_t k = 0;
  for (const Played& x : got) {
    if (x.at < from - 1 || x.at >= to) continue;
    TEST_ASSERT_TRUE_MESSAGE(k < want.size(), "a note too many");
    TEST_ASSERT_EQUAL(want[k].key, x.key);
    TEST_ASSERT_FLOAT_WITHIN(1, top + want[k].at * 48000, x.at);
    k++;
  }
  TEST_ASSERT_EQUAL(want.size(), k);
  TEST_ASSERT_TRUE(k > 2);
}
constexpr double BEAT = 24000, SIXTEENTH = BEAT / 4;
}  // namespace

// Triggered: the first key starts it from its first step, on the next sixteenth of a clock that runs; another starts it
// again, over itself; one let go hands it back to the one before at the next beat; the last let go stops it
void test_triggered() {
  Rig r(SEQUENCER);
  r.p.follow(Processor::Run::Triggered, Processor::Transpose::Beat);
  r.start();
  const double from = r.next;
  r.run(BEAT * 2.6);
  r.p.noteOn(60, 100);
  const double pressed = r.now;
  r.run(BEAT * 2.9);
  TEST_ASSERT_TRUE(r.notes.size() > 4);
  const double top = r.notes[0].at;
  TEST_ASSERT_TRUE(top > pressed && top - pressed < SIXTEENTH * 1.5);
  TEST_ASSERT_FLOAT_WITHIN(1, 0, std::remainder(top - from, SIXTEENTH));
  // (where it is counts from its own start, not the clock's)
  TEST_ASSERT_INT_WITHIN(1, static_cast<int>((r.now + 208 - top) / 1000), r.p.heard());
  const double second = r.now;
  size_t n = r.notes.size();
  r.p.noteOn(67, 100);  // (the first still held)
  r.run(BEAT * 2.3);
  const double again = r.notes[n].at;
  runs(r.notes, 60, top, top, second);
  TEST_ASSERT_TRUE(again > second && again - second < SIXTEENTH * 1.5);
  TEST_ASSERT_FLOAT_WITHIN(1, 0, std::remainder(again - from, SIXTEENTH));
  runs(r.notes, 67, again, again, r.now);
  const double beat = again + std::ceil((r.now - again) / BEAT) * BEAT;
  r.p.noteOff(67);
  r.run(BEAT * 2);
  runs(r.notes, 67, again, again, beat - 1);
  runs(r.notes, 60, again, beat, r.now);
  r.p.noteOff(60);
  n = r.notes.size();
  r.run(BEAT * 1.3);
  TEST_ASSERT_EQUAL(-1, r.p.heard());
  TEST_ASSERT_EQUAL(n, r.notes.size());
  r.p.noteOn(62, 100);
  r.run(BEAT * 3);
  runs(r.notes, 62, r.notes[n].at, r.notes[n].at, r.now);
  TEST_ASSERT_TRUE(r.ordered);
  TEST_ASSERT_FALSE(r.strays);
}

// Three keys struck as one chord, a few milliseconds apart: one start, over the last of them
void test_a_chord_starts_it_once() {
  Rig r(SEQUENCER);
  r.p.follow(Processor::Run::Triggered, Processor::Transpose::Beat);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  const double top = r.next;
  r.run(960);
  r.p.noteOn(64, 100);
  r.run(480);
  r.p.noteOn(67, 100);
  r.run(BEAT * 3);
  runs(r.notes, 67, top, top + BEAT, r.now);
  TEST_ASSERT_FALSE(r.strays);
}

// Gated: it steps with the clock whether heard or not, and is heard while a key is held, over it or over C4
void test_gated() {
  for (const auto over : {Processor::Transpose::Off, Processor::Transpose::Bar}) {
    Rig r(SEQUENCER);
    r.p.follow(Processor::Run::Gated, over);
    r.p.noteOn(67, 100);
    TEST_ASSERT_FALSE(r.p.holding());  // (it starts no clock)
    r.p.noteOff(67);
    r.start();
    const double top = r.next;
    r.run(BEAT * 1.6);
    TEST_ASSERT_EQUAL(0, r.notes.size());
    const double on = r.now;
    r.p.noteOn(67, 100);
    r.run(BEAT * 3);
    const double off = r.now;
    r.p.noteOff(67);
    runs(r.notes, over == Processor::Transpose::Off ? 60 : 67, top, on + SIXTEENTH, off);
    const size_t n = r.notes.size();
    r.run(BEAT * 2);
    TEST_ASSERT_EQUAL(n, r.notes.size());
    TEST_ASSERT_TRUE(r.down.empty());
    TEST_ASSERT_TRUE(r.ordered);
  }
}

// A new key waits for the bar, or for the sequence to come round, counted from where it was started; nothing is missed
// or doubled at the change
// Several notes on a step and a note held over steps, as cell-universe's step view writes them: a chord in the braid,
// a gate over 1. Each ends in its time, one held over the loop's end too.
void test_chords_and_notes_held_over_steps() {
  constexpr double EVERY = 1000;
  Processor p;
  TEST_ASSERT_TRUE_MESSAGE(p.begin(CHORDS.data(), CHORDS.size()), p.error().c_str());
  p.follow(Processor::Run::Transport, Processor::Transpose::Off);
  std::map<int, double> on;
  std::vector<std::vector<double>> got;  // key, from, for how long, in ticks
  const auto put = [&](const MidiMsg& m, double frame) {
    if (m.isNoteOn()) on[m.data1] = frame / EVERY;
    else if (on.count(m.data1)) got.push_back({double(m.data1), on[m.data1], frame / EVERY - on[m.data1]}), on.erase(m.data1);
  };
  const auto turn = [&](double until) {
    p.play(until, put);
    while (p.asked()) p.take();
    for (int k = 0; k < 4 && p.ahead() < 3 * live::WINDOW; ++k) p.lay();
    p.play(until, put);
  };
  turn(0);
  for (int n = 0; n < 96 + 24; ++n) {
    p.tick(static_cast<uint32_t>(n), n * EVERY, EVERY);
    for (const double part : {.5, .6, .8, .99}) turn((n + part) * EVERY);
  }
  std::sort(got.begin(), got.end(), [](const auto& a, const auto& b) { return std::lround(a[1]) != std::lround(b[1]) ? a[1] < b[1] : a[0] < b[0]; });
  // key, tick, ticks: a step is six
  const std::vector<std::vector<int>> want = {{60, 0, 18}, {64, 0, 18}, {67, 0, 18}, {62, 24, 15}, {65, 30, 3}, {60, 48, 3}, {63, 48, 3}, {67, 48, 3},
                                              {70, 48, 3}, {74, 48, 3}, {77, 48, 3}, {72, 90, 24}, {76, 90, 24}, {60, 96, 18}, {64, 96, 18}, {67, 96, 18}};
  std::string said;
  for (const auto& g : got) said += std::to_string(int(g[0])) + "@" + std::to_string(g[1]) + "+" + std::to_string(g[2]) + " ";
  TEST_ASSERT_EQUAL_INT_MESSAGE(want.size(), got.size(), said.c_str());
  for (size_t i = 0; i < want.size(); ++i)
    for (int k = 0; k < 3; ++k) TEST_ASSERT_INT_WITHIN_MESSAGE(k ? 1 : 0, want[i][k], std::lround(got[i][k]), said.c_str());
}

void test_a_change_waits_for_the_bar_or_the_loop() {
  for (const auto when : {Processor::Transpose::Bar, Processor::Transpose::Loop})
    for (const double at : {.4, 3.2, 3.98}) {
      Rig r(SEQUENCER);
      r.p.follow(Processor::Run::Transport, when);
      r.run(480);
      r.start();
      const double top = r.next;
      r.run(BEAT * .2);
      r.run(top + BEAT * at - r.now);
      r.p.noteOn(72, 100);
      r.run(BEAT * 6);
      runs(r.notes, 60, top, top, top + BEAT * 4 - 1);
      // (pressed just before it, its first note is a few milliseconds late rather than missed)
      size_t k = 0;
      while (k < r.notes.size() && r.notes[k].at < top + BEAT * 4 - 1) k++;
      TEST_ASSERT_TRUE(r.notes[k].at < top + BEAT * 4 + 480);
      const size_t first = k;
      for (const Played& w : whole(SEQUENCER, {72}, 5)) {
        if (w.at < 2 || top + w.at * 48000 > r.now) continue;
        TEST_ASSERT_EQUAL(w.key, r.notes[k].key);
        if (k > first) TEST_ASSERT_FLOAT_WITHIN(1, top + w.at * 48000, r.notes[k].at);
        k++;
      }
      TEST_ASSERT_TRUE(k > first + 5);
      TEST_ASSERT_EQUAL(r.notes.size(), k);
      TEST_ASSERT_TRUE(r.ordered);
      TEST_ASSERT_FALSE(r.strays);
    }
}

// A clock that stands is started by the first key, the sequence with it
void test_by_key_from_a_clock_that_stands() {
  Rig r(SEQUENCER);
  r.p.follow(Processor::Run::Triggered, Processor::Transpose::Loop);
  r.p.noteOn(65, 100);
  r.run(480);
  TEST_ASSERT_TRUE(r.p.set());
  r.start();
  const double from = r.next;
  r.run(48000 * 4);
  same(whole(SEQUENCER, {65}, 5), r.notes, from, 120, (r.now + 208 - from) / 48000);
}

// Another piece in the same place, as when it is changed for one: nothing of the first is left
void test_one_piece_after_another() {
  Rig r(SEQUENCER);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  r.run(48000);
  r.p.letGo(), r.stop();
  r.p.end();
  TEST_ASSERT_FALSE(r.p.ready());
  TEST_ASSERT_TRUE(r.p.begin(ARPEGGIATOR.data(), ARPEGGIATOR.size()));
  r.notes.clear();
  r.p.follow(Processor::Run::Triggered, Processor::Transpose::Chord);
  for (int k : {60, 64, 67}) r.p.noteOn(static_cast<uint8_t>(k), 100);
  TEST_ASSERT_FALSE(r.p.set());
  r.run(480);
  TEST_ASSERT_TRUE(r.p.set());
  r.start();
  const double from = r.next;
  r.run(48000 * 4);
  same(whole(ARPEGGIATOR, {60, 64, 67}, 5), r.notes, from, 120, (r.now + 208 - from) / 48000);
  TEST_ASSERT_FALSE(r.strays);
}

// Another piece taken while keys are held and the clock runs: what was laid plays on meanwhile, and the new one is in
// its place on the beat, no key pressed again
void test_a_piece_changed_as_it_plays() {
  Rig r(ARPEGGIATOR);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  const double from = r.next;
  r.run(48000);
  const size_t before = r.notes.size();
  while (r.p.ahead() < 5 * live::WINDOW) r.p.lay();
  r.p.end();
  r.planner = false;
  r.run(48000 * .15);  // (what building it takes)
  TEST_ASSERT_TRUE(r.notes.size() > before);
  TEST_ASSERT_TRUE(r.p.begin(SEQUENCER.data(), SEQUENCER.size()));
  r.planner = true;
  r.run(480);
  const double changed = r.now;
  const size_t at = r.notes.size();
  r.run(48000 * 2);
  TEST_ASSERT_TRUE(r.ordered);
  TEST_ASSERT_FALSE(r.strays);
  const auto want = whole(SEQUENCER, {60}, 4);
  size_t found = 0;
  for (size_t k = at; k < r.notes.size(); k++) {
    if (r.notes[k].at < changed + 400) continue;
    bool there = false;
    for (const Played& w : want) there = there || (w.key == r.notes[k].key && std::fabs(from + w.at * 48000 - r.notes[k].at) < 1);
    TEST_ASSERT_TRUE(there);
    found++;
  }
  TEST_ASSERT_TRUE(found > 8);
}

void test_what_is_no_processor_is_said() {
  std::string why;
  TEST_ASSERT_TRUE(Processor::check(SEQUENCER.data(), SEQUENCER.size(), why));
  TEST_ASSERT_FALSE(Processor::check(SEQUENCER.data(), SEQUENCER.size() / 2, why));
  TEST_ASSERT_FALSE(why.empty());
}

// By transport: it plays while the clock runs, no key held, as it is written; a key held transposes it, let go hands it
// back, and with the switch off does nothing; the clock stopped ends it. A key starts no clock.
void test_by_transport() {
  Rig r(SEQUENCER);
  r.p.follow(Processor::Run::Transport, Processor::Transpose::Beat);
  r.run(4800);
  TEST_ASSERT_FALSE(r.p.holding());
  r.start();
  const double top = r.next;
  r.run(BEAT * 3.5);
  r.p.noteOn(67, 100);
  TEST_ASSERT_FALSE(r.p.holding());
  r.run(BEAT * 4);
  TEST_ASSERT_TRUE(r.p.noteOff(67));
  r.run(BEAT * 4);
  runs(r.notes, 60, top, top, top + BEAT * 4 - 1);
  runs(r.notes, 67, top, top + BEAT * 4, top + BEAT * 8 - 1);
  runs(r.notes, 60, top, top + BEAT * 8, r.now);
  r.stop();
  const size_t played = r.notes.size();
  TEST_ASSERT_TRUE(r.down.empty());
  r.run(BEAT * 4);
  TEST_ASSERT_EQUAL(played, r.notes.size());
  TEST_ASSERT_EQUAL(-1, r.p.heard());
  r.p.follow(Processor::Run::Transport, Processor::Transpose::Off);
  r.start();
  const double again = r.next;
  r.run(BEAT);
  r.p.noteOn(72, 100);
  r.run(BEAT * 2);
  runs(r.notes, 60, again, again, r.now);
}

// A transposer's notes last as long as its keys: it says so instead of playing them short or for ever
// The family's sequencer contract, version 1: which step is started at which tick, over which key, every vector's.
void test_the_sequencer_contract_v1() {
  json::Reader r;
  json::Value file;
  TEST_ASSERT_TRUE(r.parse(std::string(SEQUENCER_VECTORS), file));
  TEST_ASSERT_EQUAL_STRING("sequencer", file["contract"].str().c_str());
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(file["version"].num()));
  const auto run = [](const std::string& s) { return s == "transport" ? Processor::Run::Transport : s == "gate" ? Processor::Run::Gated : Processor::Run::Triggered; };
  const auto over = [](const std::string& s) {
    return s == "off" ? Processor::Transpose::Off : s == "beat" ? Processor::Transpose::Beat : s == "bar" ? Processor::Transpose::Bar : Processor::Transpose::Loop;
  };
  constexpr double EVERY = 1000;  // frames a tick
  int missed = 0;
  for (const auto& v : file["vectors"].items) {
    const std::vector<uint8_t>& code = v["loop"].num() == 144 ? BAR_AND_A_HALF : BAR;
    Processor p;
    TEST_ASSERT_TRUE_MESSAGE(p.begin(code.data(), code.size()), p.error().c_str());
    std::string runs = v["run"].str(), overs = v["transpose"].str();
    p.follow(run(runs), over(overs));
    std::vector<std::vector<int>> got;
    const auto put = [&](const MidiMsg& m, double frame) {
      if (m.isNoteOn()) got.push_back({static_cast<int>(std::lround(frame / EVERY)), m.data1, m.data2});
    };
    const auto turn = [&](double until) {
      p.play(until, put);
      while (p.asked()) p.take();
      for (int k = 0; k < 4 && p.ahead() < 3 * live::WINDOW; ++k) p.lay();
      p.play(until, put);
    };
    const auto after = [&](int tick) {
      for (const auto& e : v["events"].items) {
        if (static_cast<int>(e["after"].num()) != tick) continue;
        if (e["run"].isString()) runs = e["run"].str(), p.follow(run(runs), over(overs));
        if (e["transpose"].isString()) overs = e["transpose"].str(), p.follow(run(runs), over(overs));
        if (e["on"].isNumber()) p.noteOn(static_cast<uint8_t>(e["on"].num()), static_cast<uint8_t>(e["velocity"].num()));
        if (e["off"].isNumber()) p.noteOff(static_cast<uint8_t>(e["off"].num()));
      }
    };
    after(-1);
    turn(0);
    for (int n = 0; n < static_cast<int>(v["ticks"].num()); ++n) {
      p.tick(static_cast<uint32_t>(n), n * EVERY, EVERY);
      turn((n + .5) * EVERY);
      after(n);
      for (const double part : {.6, .8, .99}) turn((n + part) * EVERY);
    }
    // (each step is as many semitones up as it is steps from the top: a note says both)
    std::vector<std::vector<int>> want;
    for (const auto& h : v["heard"].items) {
      const auto n = [&](size_t i) { return static_cast<int>(h.items[i].num()); };
      want.push_back({n(0), n(1) + n(2), n(3)});
    }
    if (got == want) continue;
    ++missed;
    size_t k = 0;
    while (k < got.size() && k < want.size() && got[k] == want[k]) ++k;
    const auto say = [&](const std::vector<std::vector<int>>& x) {
      return k < x.size() ? std::to_string(x[k][1]) + " at tick " + std::to_string(x[k][0]) + ", velocity " + std::to_string(x[k][2]) : std::string("nothing");
    };
    std::printf("%s, %s, %s: played %s, wanted %s\n", v["name"].str().c_str(), v["run"].str().c_str(), v["transpose"].str().c_str(), say(got).c_str(), say(want).c_str());
  }
  TEST_ASSERT_EQUAL_INT(0, missed);
}

void test_a_piece_of_lasting_notes_is_refused() {
  Rig r(TRANSPOSE);
  r.p.noteOn(60, 100);
  r.run(480);
  r.start();
  r.run(48000);
  TEST_ASSERT_EQUAL(0, r.notes.size());
  TEST_ASSERT_FALSE(r.p.error().empty());
}

// steps.h: steps written into a piece's bytecode are what cells' own encoder makes of them, and read back as they were
static cells::steps::Sequence stepsOf(int n) {
  cells::steps::Sequence s;
  s.size = n;
  for (int i = 0; i < n; ++i) {
    cells::steps::Step& x = s.steps[i];
    if (i % 3 == 0) x.add(i);
    if (i % 3 != 1) x.add(i - 7);
    if (i % 2) x.velocity = .8f;
    if (i == 3) x.gate = 2.5f;
    if (i == 6) x.chance = .25f;
    if (i == 9) x.repeats = 3;
  }
  return s;
}
void test_steps_written_as_cells_encodes_them() {
  cells::steps::Editor e;
  std::vector<uint8_t> before = STEPS_EMPTY;
  const std::pair<int, const std::vector<uint8_t>*> pieces[] = {{16, &STEPS_16}, {5, &STEPS_5}, {32, &STEPS_32}};
  for (const auto& [n, want] : pieces) {
    const cells::steps::Sequence s = stepsOf(n);
    // (each over the one before: steps of any spelling are written over)
    const std::vector<uint8_t> got = e.write(before, s);
    TEST_ASSERT_EQUAL_STRING("", e.error().c_str());
    TEST_ASSERT_EQUAL(want->size(), got.size());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(want->data(), got.data(), got.size());
    cells::steps::Sequence back;
    TEST_ASSERT_TRUE(e.read(got, back));
    TEST_ASSERT_EQUAL(n, back.size);
    TEST_ASSERT_EQUAL_FLOAT(4, back.rate);
    for (int i = 0; i < n; ++i) {
      TEST_ASSERT_EQUAL(s.steps[i].count, back.steps[i].count);
      TEST_ASSERT_EQUAL_INT8_ARRAY(s.steps[i].notes, back.steps[i].notes, cells::steps::NOTES_MOST);
      TEST_ASSERT_EQUAL_FLOAT(s.steps[i].velocity, back.steps[i].velocity);
      TEST_ASSERT_EQUAL_FLOAT(s.steps[i].gate, back.steps[i].gate);
      TEST_ASSERT_EQUAL_FLOAT(s.steps[i].chance, back.steps[i].chance);
      TEST_ASSERT_EQUAL(s.steps[i].repeats, back.steps[i].repeats);
    }
    before = got;
  }
  // (a pattern written by hand, `0!2` and all, read and written: the same steps)
  cells::steps::Sequence seed, again;
  TEST_ASSERT_TRUE(e.read(SEQUENCER, seed));
  TEST_ASSERT_EQUAL(16, seed.size);
  TEST_ASSERT_TRUE(e.read(e.write(SEQUENCER, seed), again));
  for (int i = 0; i < 16; ++i) TEST_ASSERT_EQUAL_INT8_ARRAY(seed.steps[i].notes, again.steps[i].notes, cells::steps::NOTES_MOST);
  cells::steps::Sequence none;
  TEST_ASSERT_FALSE(e.read(ARPEGGIATOR, none));
  TEST_ASSERT_FALSE(e.error().empty());
}
void test_a_step_takes_notes_on_and_off() {
  cells::steps::Step s;
  for (int n : {7, 0, 12, 4}) TEST_ASSERT_TRUE(s.add(n));
  TEST_ASSERT_FALSE(s.add(7));
  const int8_t want[] = {0, 4, 7, 12};
  TEST_ASSERT_EQUAL_INT8_ARRAY(want, s.notes, 4);
  TEST_ASSERT_TRUE(s.take(4));
  TEST_ASSERT_FALSE(s.take(4));
  TEST_ASSERT_TRUE(s.add(-12) && s.add(24) && s.add(5));
  TEST_ASSERT_FALSE(s.add(9));  // (six are all it holds)
  TEST_ASSERT_FALSE(s.add(60));
}

// step_writer.h, by the cases of yggi/cell-universe src/core/perform/step-writer.test.ts
static cells::steps::Sequence rests(int n, double transpose = 0) {
  cells::steps::Sequence s;
  s.size = n, s.transpose = transpose;
  return s;
}
static std::string notesOf(const cells::steps::Sequence& s) {
  std::string t;
  for (int i = 0; i < s.size; ++i) {
    t += i ? " |" : "|";
    for (int k = 0; k < s.steps[i].count; ++k) t += " " + std::to_string(s.steps[i].notes[k]);
  }
  return t;
}
static constexpr int32_t STANDS = cells::steps::Writer::STANDS;
void test_keys_written_as_it_plays() {
  cells::steps::Writer w;
  cells::steps::Sequence s = rests(4);
  TEST_ASSERT_TRUE(w.strike(63, 50, 8, s));
  TEST_ASSERT_EQUAL_STRING("| | 3 | |", notesOf(s).c_str());
  TEST_ASSERT_EQUAL_FLOAT(.5f, s.steps[1].velocity);
  // (just before the step after, and just before the pattern comes round)
  TEST_ASSERT_TRUE(w.strike(67, 127, 10, s));
  TEST_ASSERT_TRUE(w.strike(60, 100, 4 * 6 * 3 - 1, s));
  TEST_ASSERT_EQUAL_STRING("| 0 | 3 | 7 |", notesOf(s).c_str());
  TEST_ASSERT_EQUAL_FLOAT(1, s.steps[2].velocity);
  // Added to a step, the hardest counting; a note there already changes nothing as it plays, toggled or not
  w.toggles = true, w.rest(), s = rests(2);
  TEST_ASSERT_TRUE(w.strike(60, 80, 0, s) && w.strike(64, 40, 1, s));
  TEST_ASSERT_EQUAL_STRING("| 0 4 |", notesOf(s).c_str());
  TEST_ASSERT_EQUAL_FLOAT(.8f, s.steps[0].velocity);
  TEST_ASSERT_FALSE(w.strike(60, 100, 12, s));
  // Held over the steps its key is held through, a short one as its step has it
  w.rest(), s = rests(8);
  TEST_ASSERT_TRUE(w.strike(60, 100, 12, s));
  TEST_ASSERT_FALSE(w.letGo(60, 18, s));
  TEST_ASSERT_TRUE(w.strike(62, 100, 24, s) && w.letGo(62, 24 + 17, s));
  TEST_ASSERT_EQUAL_FLOAT(3, s.steps[4].gate);
  TEST_ASSERT_TRUE(w.strike(62, 100, 42, s) && w.letGo(62, 42 + 60, s));
  TEST_ASSERT_EQUAL_FLOAT(1, s.steps[7].gate);  // (no further than the last)
  // How long a note written ahead is still to be struck by the pattern
  TEST_ASSERT_EQUAL_FLOAT(5, w.stillToCome(10, 6));
  TEST_ASSERT_EQUAL_FLOAT(1, w.stillToCome(14, 6));
  TEST_ASSERT_EQUAL_FLOAT(0, w.stillToCome(STANDS, 6));
}
void test_keys_written_while_it_stands() {
  cells::steps::Writer w;
  cells::steps::Sequence s = rests(2);
  w.chosen = 1;
  TEST_ASSERT_TRUE(w.strike(60, 100, STANDS, s) && w.strike(64, 100, STANDS, s));
  w.letGo(60, STANDS, s);
  TEST_ASSERT_EQUAL(1, w.chosen);
  w.letGo(64, STANDS, s);
  TEST_ASSERT_EQUAL(0, w.chosen);
  TEST_ASSERT_EQUAL_STRING("| | 0 4", notesOf(s).c_str());
  // Taken off by its key where keys toggle, and the step stays
  w.chosen = 1, w.toggles = true;
  TEST_ASSERT_TRUE(w.strike(60, 100, STANDS, s));
  w.letGo(60, STANDS, s);
  TEST_ASSERT_EQUAL(1, w.chosen);
  TEST_ASSERT_EQUAL_STRING("| | 4", notesOf(s).c_str());
  // Counted from C4 less the pattern's own transposition; too far, left out
  s = rests(1, 5);
  TEST_ASSERT_TRUE(w.strike(65, 100, STANDS, s));
  TEST_ASSERT_EQUAL_STRING("| 0", notesOf(s).c_str());
  s = rests(1);
  TEST_ASSERT_FALSE(w.strike(127, 100, STANDS, s));
}

// A key struck by hand and written: the pattern doesn't strike it again on the step it was written on, and lets it sound
void test_a_key_struck_by_hand_is_left_to_it() {
  for (const bool by : {false, true}) {
    Rig r(SEQUENCER);
    r.p.follow(Processor::Run::Transport, Processor::Transpose::Off);
    r.run(4800);
    r.start();
    const double top = r.next, step = BEAT / 4;
    r.run(step * 1.6);
    if (by) r.p.leave(48, 5);
    r.run(step * 9);
    std::vector<long> at;  // (its own transposition is -24: a 12 is heard as 48)
    for (const Played& n : r.notes)
      if (n.key == 48) at.push_back(std::lround((n.at - top) / step));
    TEST_ASSERT_EQUAL(by ? 1 : 2, at.size());
    TEST_ASSERT_EQUAL(9, at.back());
    // (one the pattern had sounding is let go by the hand, not by the pattern)
    r.run(step * .2);
    const int key = r.down.empty() ? -1 : r.down.begin()->first;
    if (key < 0) continue;
    r.p.leave(static_cast<uint8_t>(key), 1);
    r.down.erase(key);
    r.strays = false;
    r.run(step * .7);
    TEST_ASSERT_FALSE(r.strays);
  }
}

// Another piece in its place: as the pattern comes round, from its own first step, the one before played to its end
void waitsForTheLoop(bool beside) {
  cells::steps::Editor e;
  cells::steps::Sequence s = rests(12);
  for (int i = 0; i < 12; ++i) s.steps[i].add(i);
  const std::vector<uint8_t> twelve = e.write(STEPS_EMPTY, s);
  s = rests(16);
  for (int i = 0; i < 16; ++i) s.steps[i].add(20 + i);
  const std::vector<uint8_t> sixteen = e.write(STEPS_EMPTY, s);
  for (const double bpm : {70.0, 120.0, 200.0})
    for (const double asked : {.3, 4.2, 9.7, 11.6}) {
      Rig r(twelve);
      r.bpm = bpm;
      const double step = BEAT / 4 * 120 / bpm;
      r.p.follow(Processor::Run::Transport, Processor::Transpose::Off);
      r.run(9600);
      r.start();
      const double top = r.next;
      r.run(step * (12 + asked));
      TEST_ASSERT_TRUE(r.p.heard() >= 0);
      std::string why;
      if (beside) TEST_ASSERT_TRUE(r.p.prepare(sixteen.data(), sixteen.size(), why));
      r.p.turnNext(true);
      TEST_ASSERT_FALSE(r.p.turnsNow());
      while (!r.p.turnsNow()) r.run(48);
      r.p.turns(true);
      while (r.p.ahead() < r.p.covers() && r.p.lay()) {}
      if (beside) r.p.adopt();
      else {
        r.p.end();
        r.planner = false;
        r.run(9600);  // (0.2 s to build it)
        TEST_ASSERT_TRUE(r.p.begin(sixteen.data(), sixteen.size()));
        r.planner = true;
      }
      r.run(step * 40);
      // (at the end of the lap, or of the next where there was no time left)
      const int round = r.notes.at(24).key < 80 ? 36 : 24;
      if (asked < 4.5) TEST_ASSERT_EQUAL(24, round);
      TEST_ASSERT_TRUE(r.notes.size() >= 48);
      for (int k = 0; k < 48; ++k) {
        TEST_ASSERT_EQUAL(k < round ? 60 + k % 12 : 80 + (k - round) % 16, r.notes[k].key);
        TEST_ASSERT_FLOAT_WITHIN(2, 0, static_cast<float>(r.notes[k].at - top - k * step));
      }
      TEST_ASSERT_TRUE(r.ordered && !r.strays);
      // (counted from its own top now)
      const int32_t due = static_cast<int32_t>(std::floor((r.now - top) / step * 6)) - round * 6;
      TEST_ASSERT_INT_WITHIN(2, due, r.p.heard());
    }
  // Nothing runs: nothing to wait for
  Rig r(twelve);
  r.run(4800);
  r.p.turnNext(true);
  r.run(96);
  TEST_ASSERT_TRUE(r.p.turnsNow());
}
void test_a_piece_that_waits_for_the_loop() { waitsForTheLoop(false); }
void test_one_built_beside_it_waits_for_the_loop() { waitsForTheLoop(true); }

// A piece warmed plays what a cold one does, over keys and over none, and the keys changed later on
void test_a_warmed_piece_plays_the_same() {
  cells::steps::Editor e;
  cells::steps::Sequence s = rests(16);
  for (int i = 0; i < 16; ++i) {
    for (int n : {0, 4, 7}) s.steps[i].add(n + i);
    s.steps[i].velocity = .3f + .04f * i, s.steps[i].gate = i % 3 ? .5f : 1.5f, s.steps[i].chance = .03f * i, s.steps[i].repeats = static_cast<uint8_t>(1 + i % 3);
  }
  const std::vector<uint8_t> code = e.write(STEPS_EMPTY, s);
  cells::bytecode::Bytecode b;
  cells::Parser p;
  TEST_ASSERT_TRUE(b.read(code.data(), code.size()) && p.parse(b));
  struct Kept {
    std::vector<double> notes;
    bool push(const live::Cue& c) {
      if (c.sends) notes.insert(notes.end(), {c.at, c.dur, static_cast<double>(c.send[0].note), static_cast<double>(c.send[0].velocity)});
      return true;
    }
  };
  for (const std::vector<int>& first : {std::vector<int>{}, std::vector<int>{57, 64}}) {
    Kept got[2];
    for (int warm = 0; warm < 2; ++warm) {
      live::Score score;
      TEST_ASSERT_TRUE(score.begin(p.cells, first, std::vector<int>(first.size(), 90), "in", 48000));
      if (warm) score.warm();
      for (long w = 0; w < 120; ++w) {
        if (w == 40) TEST_ASSERT_TRUE(score.hold({62}, {70}, static_cast<double>(w * live::WINDOW) / 48000));
        score.fill(got[warm], w * live::WINDOW);
      }
    }
    TEST_ASSERT_TRUE(got[0].notes.size() > 100);
    TEST_ASSERT_TRUE(got[0].notes == got[1].notes);
  }
}

// Steps changed again and again as it plays, each piece built beside the one there: not a note missing, late or twice, and
// the planner never sent back to lay what is long past
void test_steps_changed_as_it_plays() {
  cells::steps::Editor e;
  cells::steps::Sequence s = rests(16);
  for (int i = 0; i < 16; ++i) s.steps[i].add(i);
  std::vector<uint8_t> code = e.write(STEPS_EMPTY, s);
  Rig r(code);
  r.p.follow(Processor::Run::Transport, Processor::Transpose::Off);
  r.run(9600);
  r.start();
  const double top = r.next, step = BEAT / 4;
  r.run(step * 100);
  uint32_t random = 7;
  for (int k = 0; k < 40; ++k) {
    random = random * 1664525u + 1013904223u;
    s.steps[(random >> 8) % 16].add(20 + k % 16);
    code = e.write(code, s);
    TEST_ASSERT_FALSE_MESSAGE(code.empty(), e.error().c_str());
    std::string why;
    TEST_ASSERT_TRUE_MESSAGE(r.p.prepare(code.data(), code.size(), why), why.c_str());
    r.run(48.0 * ((random >> 16) % 200));
    while (r.p.ahead() < 2 * live::WINDOW && r.p.lay()) {}
    r.p.adopt();
    TEST_ASSERT_TRUE(r.p.ahead() >= live::WINDOW && r.p.ahead() <= 3 * live::WINDOW);
    // (the one before is still there, for whoever has the time to give it back: at once, later, or as the next is built)
    TEST_ASSERT_TRUE(r.p.spent());
    if (k % 3 == 0) r.p.clear();
    r.run(480);
    if (k % 3 == 1) r.p.clear();
    TEST_ASSERT_EQUAL(k % 3 == 2, r.p.spent());
  }
  r.run(step * 20);
  // (each step's own note, there from the start, once and in its place)
  std::vector<int> times(static_cast<size_t>((r.now - top) / step), 0);
  for (const Played& n : r.notes) {
    const double at = (n.at - top) / step;
    const long i = std::lround(at);
    TEST_ASSERT_TRUE(std::fabs(at - static_cast<double>(i)) * step < 2);
    if (n.key == 60 + i % 16 && static_cast<size_t>(i) < times.size()) times[static_cast<size_t>(i)]++;
  }
  for (const int n : times) TEST_ASSERT_EQUAL(1, n);
  TEST_ASSERT_TRUE(r.ordered && !r.strays);
}

// The numbers a draw is keyed on, written as JavaScript writes them, short or not
void test_numbers_as_javascript_writes_them() {
  using cells::drawkey::jsNumber;
  using cells::drawkey::nine;
  const std::pair<double, const char*> as[] = {{0, "0"}, {7, "7"}, {-12, "-12"}, {.5, "0.5"}, {-.05, "-0.05"}, {1.015, "1.015"}, {120, "120"}, {99999.5, "99999.5"},
                                               {100000, "100000"}, {.0001, "0.0001"}, {.1 + .2, "0.30000000000000004"}, {1e-7, "1e-7"}, {1e21, "1e+21"}, {1. / 3, "0.3333333333333333"}};
  for (const auto& [x, text] : as) TEST_ASSERT_EQUAL_STRING(text, jsNumber(x).c_str());
  TEST_ASSERT_EQUAL_STRING("0.333333333", jsNumber(nine(1. / 3)).c_str());
  TEST_ASSERT_EQUAL_STRING("0.3", jsNumber(nine(.1 + .2)).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_it_plays_what_cells_does_at_any_tempo);
  RUN_TEST(test_new_keys_are_heard_at_the_next_step);
  RUN_TEST(test_no_key_no_note);
  RUN_TEST(test_stopped_it_starts_again_from_the_top);
  RUN_TEST(test_a_late_planner_misses_notes_and_catches_up);
  RUN_TEST(test_keys_at_random_leave_nothing_hanging);
  RUN_TEST(test_triggered);
  RUN_TEST(test_a_chord_starts_it_once);
  RUN_TEST(test_gated);
  RUN_TEST(test_by_transport);
  RUN_TEST(test_the_sequencer_contract_v1);
  RUN_TEST(test_chords_and_notes_held_over_steps);
  RUN_TEST(test_a_change_waits_for_the_bar_or_the_loop);
  RUN_TEST(test_by_key_from_a_clock_that_stands);
  RUN_TEST(test_one_piece_after_another);
  RUN_TEST(test_a_piece_changed_as_it_plays);
  RUN_TEST(test_what_is_no_processor_is_said);
  RUN_TEST(test_a_piece_of_lasting_notes_is_refused);
  RUN_TEST(test_steps_written_as_cells_encodes_them);
  RUN_TEST(test_a_step_takes_notes_on_and_off);
  RUN_TEST(test_keys_written_as_it_plays);
  RUN_TEST(test_keys_written_while_it_stands);
  RUN_TEST(test_a_key_struck_by_hand_is_left_to_it);
  RUN_TEST(test_a_piece_that_waits_for_the_loop);
  RUN_TEST(test_one_built_beside_it_waits_for_the_loop);
  RUN_TEST(test_a_warmed_piece_plays_the_same);
  RUN_TEST(test_steps_changed_as_it_plays);
  RUN_TEST(test_numbers_as_javascript_writes_them);
  return UNITY_END();
}
