// Processors in a device's parts (cells/places.h): begun on a host's tasks, played to the part's port, and chained, each
// one's notes the next one's keys.
#include <microcell/cells/places.h>
#include <unity.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "../test_cells_processor/pieces.h"

using namespace mc;
using cells::Processor;
namespace places = mc::cells::places;

void setUp() {}
void tearDown() {}

namespace {

// A device that does everything at once: its loader's task is the caller's
struct Host {
  static inline uint32_t ms = 0;
  static inline std::map<int, uint16_t> kept;
  static uint64_t nowUs() { return uint64_t(ms) * 1000; }
  static uint32_t millis() { return ms; }
  static void log(const char*, ...) {}
  static void toPsram(bool) {}
  static bool roomLeft() { return true; }
  static bool lend(void (*work)()) { return work(), true; }
  static bool busy() { return false; }
  static void keep(int link, uint16_t slot) { kept[link] = slot; }
};

constexpr int PARTS = 2, CHAIN = 3;
using One = places::Places<PARTS, Host>;
using Chained = places::Places<PARTS, Host, CHAIN>;

// The pieces by slot
constexpr uint16_t SEQ = 1, ARP = 2;
std::string find(uint16_t slot, std::vector<uint8_t>& code) {
  code = slot == SEQ ? SEQUENCER : slot == ARP ? ARPEGGIATOR : std::vector<uint8_t>{};
  return slot == SEQ ? "sequencer" : slot == ARP ? "arpeggiator" : "";
}

struct Played {
  uint32_t at;
  int key;
  bool on;
};

template <class P>
struct Rig {
  engine::Events queues[PARTS];
  engine::FrameClock clock;
  std::vector<engine::Port> ports;
  std::vector<Processor> processors = std::vector<Processor>(P::LINKS);
  uint16_t wanted[P::LINKS] = {};
  double now = 0, next = -1;
  uint32_t tick = 0;
  std::vector<Played> heard[PARTS];

  Rig() {
    for (int p = 0; p < PARTS; ++p) ports.emplace_back(queues[p], clock);
    for (int k = 0; k < P::LINKS; ++k) {
      P::places[k].~Place();
      new (&P::places[k]) places::Place();
      P::places[k].p = &processors[k];
    }
    for (uint32_t& c : P::chained) c = 0;
    P::running = true;
  }
  ~Rig() {
    for (int k = 0; k < P::LINKS; ++k) P::places[k].p = nullptr;
    P::running = false;
  }
  void serve() {
    for (int i = 0; i < 8; ++i) P::service([&](int link) { return wanted[link]; }, find);
  }
  // Until each link wanted plays it, or a second has gone
  void settle() {
    for (int i = 0; i < 1000; ++i) {
      serve(), P::step(), run(48);
      bool all = true;
      for (int k = 0; k < P::LINKS; ++k) all = all && (wanted[k] ? P::on(k) && P::places[k].state.load() == places::State::Ready : !P::on(k));
      if (all) return;
    }
    TEST_FAIL_MESSAGE("never played what was wanted");
  }
  void start() { next = now + 192, tick = 0; }
  void run(double frames) {
    for (const double to = now + frames; now < to; now += 48) {
      const double until = now + 256, every = 48000 * 60.0 / 120 / 24;
      for (; next >= 0 && next < until; next += every) P::tick(tick++, next, every);
      P::play(ports.data(), next >= 0, until);
      for (int i = 0; i < 4; ++i) P::step();
      Host::ms = static_cast<uint32_t>(now / 48);
      for (int p = 0; p < PARTS; ++p)
        for (engine::Event e; queues[p].pop(&e);)
          if (e.msg.isNoteOn() || e.msg.isNoteOff()) heard[p].push_back({e.frame, e.msg.data1, e.msg.isNoteOn()});
    }
  }
  int ons(int part) const {
    int n = 0;
    for (const Played& x : heard[part]) n += x.on;
    return n;
  }
  bool hanging(int part) const {
    std::map<int, int> down;
    for (const Played& x : heard[part]) down[x.key] += x.on ? 1 : -1;
    for (auto& [k, n] : down)
      if (n > 0) return true;
    return false;
  }
};

}  // namespace

void test_a_part_plays_its_processor_to_its_port() {
  Rig<One> r;
  r.wanted[0] = SEQ;
  r.settle();
  TEST_ASSERT_EQUAL_UINT16(SEQ, Host::kept[0]);
  r.start();
  TEST_ASSERT_TRUE(One::note(0, MidiMsg::noteOn(1, 60, 100)));
  TEST_ASSERT_FALSE(One::note(1, MidiMsg::noteOn(1, 60, 100)));  // (nothing plays there: the instrument's)
  r.run(48000 * 2);
  TEST_ASSERT_GREATER_THAN(4, r.ons(0));
  TEST_ASSERT_EQUAL(0, r.ons(1));
}

// The same keys into one processor, or into it as a chain's first with nothing after it, play the same
void test_a_chain_of_one_plays_as_one() {
  std::vector<Played> alone, first;
  {
    Rig<One> r;
    r.wanted[0] = SEQ;
    r.settle(), r.start();
    One::follow(0, uint8_t(Processor::Run::Gated), uint8_t(Processor::Transpose::Chord));
    One::note(0, MidiMsg::noteOn(1, 62, 100));
    r.run(48000 * 3);
    alone = r.heard[0];
  }
  {
    Rig<Chained> r;
    r.wanted[1] = SEQ;  // (its second place: the first plays nothing, and is passed over)
    r.settle(), r.start();
    Chained::follow(1, uint8_t(Processor::Run::Gated), uint8_t(Processor::Transpose::Chord));
    Chained::note(0, MidiMsg::noteOn(1, 62, 100));
    r.run(48000 * 3);
    first = r.heard[0];
  }
  TEST_ASSERT_GREATER_THAN(4, alone.size());
  TEST_ASSERT_EQUAL(alone.size(), first.size());
  for (size_t i = 0; i < alone.size(); ++i) TEST_ASSERT_TRUE(alone[i].at == first[i].at && alone[i].key == first[i].key && alone[i].on == first[i].on);
}

// A sequencer into an arpeggiator: what the part hears is the arpeggiator's, played over the sequencer's notes as keys
void test_one_processors_notes_are_the_next_ones_keys() {
  Rig<Chained> r;
  r.wanted[0] = SEQ, r.wanted[1] = ARP;
  r.settle(), r.start();
  Chained::follow(0, uint8_t(Processor::Run::Gated), uint8_t(Processor::Transpose::Chord));
  Chained::follow(1, uint8_t(Processor::Run::Gated), uint8_t(Processor::Transpose::Chord));
  TEST_ASSERT_TRUE(Chained::note(0, MidiMsg::noteOn(1, 60, 100)));
  r.run(48000 * 4);
  TEST_ASSERT_GREATER_THAN(4, r.ons(0));
  // (the arpeggiator alone, over the one key: what the chain plays is not that)
  Rig<One> alone;
  alone.wanted[0] = ARP;
  alone.settle(), alone.start();
  One::follow(0, uint8_t(Processor::Run::Gated), uint8_t(Processor::Transpose::Chord));
  One::note(0, MidiMsg::noteOn(1, 60, 100));
  alone.run(48000 * 4);
  bool differs = alone.heard[0].size() != r.heard[0].size();
  for (size_t i = 0; !differs && i < alone.heard[0].size(); ++i) differs = alone.heard[0][i].key != r.heard[0][i].key;
  TEST_ASSERT_TRUE_MESSAGE(differs, "the arpeggiator was handed the key, not the sequencer's notes");
  // (the second part has nothing of it)
  TEST_ASSERT_EQUAL(0, r.ons(1));
}

// Handed one key at a time, the arpeggiator plays each as the sequencer does, within a millisecond of it: a key comes
// with its frame, and the take it asks for starts there
void test_a_chain_is_on_time() {
  std::vector<Played> seq, chain;
  for (const bool arp : {false, true}) {
    Rig<Chained> r;
    r.wanted[0] = SEQ, r.wanted[1] = arp ? ARP : 0;
    r.settle(), r.start();
    for (int k = 0; k < 2; ++k) Chained::follow(k, uint8_t(Processor::Run::Gated), uint8_t(Processor::Transpose::Chord));
    Chained::note(0, MidiMsg::noteOn(1, 60, 100));
    r.run(48000 * 4);
    for (const Played& x : r.heard[0])
      if (x.on) (arp ? chain : seq).push_back(x);
  }
  TEST_ASSERT_GREATER_THAN(8, seq.size());
  // (the last may fall past the end, a hair later)
  TEST_ASSERT_UINT32_WITHIN(1, seq.size(), chain.size());
  for (size_t i = 0; i < std::min(seq.size(), chain.size()); ++i) {
    TEST_ASSERT_EQUAL(seq[i].key, chain[i].key);
    TEST_ASSERT_UINT32_WITHIN(48, seq[i].at + 24, chain[i].at);
  }
}

// A link that ends while the chain plays: the ones after it let go of what it handed them, and nothing hangs
void test_a_link_ended_leaves_nothing_hanging() {
  Rig<Chained> r;
  r.wanted[0] = SEQ, r.wanted[1] = ARP;
  r.settle(), r.start();
  Chained::note(0, MidiMsg::noteOn(1, 60, 100));
  r.run(48000 * 2);
  r.wanted[0] = 0;
  r.settle();
  TEST_ASSERT_EQUAL_UINT16(0, Host::kept[0]);
  r.run(48000);
  Chained::note(0, MidiMsg::noteOff(1, 60));  // (the arpeggiator is first now: the key is its, struck before it was)
  r.wanted[1] = 0;
  r.settle();
  r.next = -1;
  r.run(48000);
  TEST_ASSERT_FALSE(r.hanging(0));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_part_plays_its_processor_to_its_port);
  RUN_TEST(test_a_chain_of_one_plays_as_one);
  RUN_TEST(test_one_processors_notes_are_the_next_ones_keys);
  RUN_TEST(test_a_chain_is_on_time);
  RUN_TEST(test_a_link_ended_leaves_nothing_hanging);
  return UNITY_END();
}
