#include <unity.h>

#include "../../src/cells/parts.h"

using namespace fifth::cells;

void setUp() {}
void tearDown() {}

namespace {
mc::engine::FrameClock clock;
mc::engine::Events queues[PARTS];
mc::engine::Events* const QUEUES[PARTS] = {&queues[0], &queues[1], &queues[2], &queues[3], &queues[4], &queues[5], &queues[6], &queues[7]};
float levels[PARTS], pans[PARTS];

Mix mixer() {
  Mix m;
  m.level = [](void*, int p, float v) { levels[p] = v; };
  m.pan = [](void*, int p, float v) { pans[p] = v; };
  return m;
}
void drain() {
  mc::engine::Event e;
  for (auto& q : queues)
    while (q.pop(&e)) {
    }
}
int queued(int p) {
  mc::engine::Event e;
  int n = 0;
  while (queues[p].pop(&e)) ++n;
  return n;
}
}  // namespace

// A program change gives a channel a part and asks for that instrument; its notes go to that part alone.
void test_a_program_gives_a_channel_its_part() {
  drain();
  Router r(QUEUES, clock);
  r.send(mc::MidiMsg::programChange(3, 12));
  TEST_ASSERT_EQUAL_INT(0, r.partOf(3));
  TEST_ASSERT_EQUAL_INT(12, r.wanted(0));
  r.send(mc::MidiMsg::programChange(5, 40));
  TEST_ASSERT_EQUAL_INT(1, r.partOf(5));
  TEST_ASSERT_EQUAL_INT(40, r.wanted(1));
  r.noteOn(5, 60, 100);
  r.noteOff(5, 60);
  TEST_ASSERT_EQUAL_INT(0, queued(0));
  TEST_ASSERT_EQUAL_INT(2, queued(1));
  r.send(mc::MidiMsg::programChange(3, 13));  // (again: the same part, the next instrument)
  TEST_ASSERT_EQUAL_INT(0, r.partOf(3));
  TEST_ASSERT_EQUAL_INT(13, r.wanted(0));
}

// A note on a channel without a program plays program 0; a note's end on one without a part goes nowhere.
void test_a_first_note_asks_for_program_0() {
  drain();
  Router r(QUEUES, clock);
  r.noteOff(9, 60);
  TEST_ASSERT_EQUAL_INT(NONE, r.partOf(9));
  r.noteOn(9, 60, 90);
  TEST_ASSERT_EQUAL_INT(0, r.partOf(9));
  TEST_ASSERT_EQUAL_INT(0, r.wanted(0));
  TEST_ASSERT_EQUAL_INT(1, queued(0));
}

// Volume and pan set the part's place in the mix and reach no engine; the bank is the route's own.
void test_volume_and_pan_mix_the_part() {
  drain();
  Router r(QUEUES, clock, mixer());
  r.send(mc::MidiMsg::programChange(2, 1));
  r.cc(2, 7, 127);
  r.cc(2, 10, 0);
  r.cc(2, 0, 1);
  r.cc(2, 32, 0);
  TEST_ASSERT_EQUAL_FLOAT(1.0f, levels[0]);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pans[0]);
  TEST_ASSERT_EQUAL_INT(0, queued(0));
  r.cc(2, 1, 64);  // (the modulation wheel: the engine's)
  TEST_ASSERT_EQUAL_INT(1, queued(0));
}

// CC 70 to 77 turn the part's knobs, kept until its next program asks again.
void test_the_knobs_are_kept_until_the_next_program() {
  drain();
  Router r(QUEUES, clock, mixer());
  r.send(mc::MidiMsg::programChange(3, 4));
  TEST_ASSERT_EQUAL_INT(NONE, r.knobAsked(0, 2));
  r.cc(3, 72, 100);
  TEST_ASSERT_EQUAL_INT(100, r.knobAsked(0, 2));
  TEST_ASSERT_EQUAL_INT(0, queued(0));  // (turned, not queued)
  r.send(mc::MidiMsg::programChange(3, 5));
  TEST_ASSERT_EQUAL_INT(NONE, r.knobAsked(0, 2));
}

// Past the last part a channel is refused and counted; no other channel loses its part to it.
void test_a_channel_past_the_parts_is_refused() {
  drain();
  Router r(QUEUES, clock);
  for (int ch = 1; ch <= PARTS; ++ch) r.send(mc::MidiMsg::programChange(static_cast<uint8_t>(ch), static_cast<uint8_t>(ch)));
  r.send(mc::MidiMsg::programChange(16, 7));
  TEST_ASSERT_EQUAL_INT(NONE, r.partOf(16));
  TEST_ASSERT_EQUAL_UINT32(1, r.refused());
  for (int ch = 1; ch <= PARTS; ++ch) TEST_ASSERT_EQUAL_INT(ch, r.wanted(r.partOf(ch)));
}

// Messages come stamped with the frame they are due at; running status and realtime bytes between are read as MIDI is.
void test_stamped_and_parsed() {
  drain();
  Router r(QUEUES, clock);
  clock.rendered = 1000;
  const uint8_t bytes[] = {0x90, 60, 100, 0xF8, 0x80, 60, 0};
  r.writeRaw(bytes, sizeof(bytes));
  mc::engine::Event e;
  TEST_ASSERT_TRUE(queues[0].peek(&e));
  TEST_ASSERT_EQUAL_UINT32(1000 + clock.lead, e.frame);
  TEST_ASSERT_EQUAL_INT(2, queued(0));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_program_gives_a_channel_its_part);
  RUN_TEST(test_a_first_note_asks_for_program_0);
  RUN_TEST(test_volume_and_pan_mix_the_part);
  RUN_TEST(test_the_knobs_are_kept_until_the_next_program);
  RUN_TEST(test_a_channel_past_the_parts_is_refused);
  RUN_TEST(test_stamped_and_parsed);
  return UNITY_END();
}
