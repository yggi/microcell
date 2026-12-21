#include <unity.h>

#include <cmath>
#include <vector>

#include <microcell/engine/port.h>
#include <microcell/engine/queue.h>
#include <microcell/engine/sine.h>
#include <microcell/engine/stage.h>

using namespace mc::engine;

namespace {

// Writes the frame it is at as its sample, and keeps where each message landed.
struct Ramp : Engine {
  uint32_t at = 0;
  std::vector<uint32_t> landed;
  std::vector<mc::MidiMsg> got;
  const char* id() const override { return "ramp"; }
  void begin(uint32_t) override { at = 0; }
  void midi(const mc::MidiMsg& m) override { landed.push_back(at), got.push_back(m); }
  void render(float* l, float* r, size_t n) override {
    for (size_t k = 0; k < n; ++k) l[k] = r[k] = 0.001f * static_cast<float>(at++ % 100);
  }
};

struct Constant : Engine {
  float v = 0.5f;
  const char* id() const override { return "constant"; }
  void begin(uint32_t) override {}
  void midi(const mc::MidiMsg&) override {}
  void render(float* l, float* r, size_t n) override {
    for (size_t k = 0; k < n; ++k) l[k] = r[k] = v;
  }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_queue_holds_its_size_and_keeps_order() {
  Queue<int, 4> q;
  for (int i = 0; i < 4; ++i) TEST_ASSERT_TRUE(q.push(i));
  TEST_ASSERT_FALSE(q.push(9));
  int v = -1;
  TEST_ASSERT_TRUE(q.peek(&v));
  TEST_ASSERT_EQUAL(0, v);
  for (int i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(q.pop(&v));
    TEST_ASSERT_EQUAL(i, v);
  }
  TEST_ASSERT_FALSE(q.pop(&v));
}

void test_port_stamps_a_message_one_lead_ahead() {
  Events q;
  FrameClock c;
  c.rendered = 1000;
  c.lead = 128;
  Port p(q, c);
  p.noteOn(2, 60, 100);
  Event e;
  TEST_ASSERT_TRUE(q.pop(&e));
  TEST_ASSERT_EQUAL_UINT32(1128, e.frame);
  TEST_ASSERT_EQUAL_HEX8(0x91, e.msg.status);
  TEST_ASSERT_EQUAL(60, e.msg.data1);
  TEST_ASSERT_EQUAL(100, e.msg.data2);
}

void test_port_skips_sysex_and_realtime_and_reads_two_byte_messages() {
  Events q;
  FrameClock c;
  Port p(q, c);
  const uint8_t bytes[] = {0xF0, 0x7D, 0x01, 0x02, 0xF7, 0xF8, 0xC3, 0x05, 0xB0, 0x07, 0xF8, 0x64};
  p.writeRaw(bytes, sizeof(bytes));
  Event e;
  TEST_ASSERT_TRUE(q.pop(&e));
  TEST_ASSERT_EQUAL_HEX8(0xC3, e.msg.status);
  TEST_ASSERT_EQUAL(5, e.msg.data1);
  TEST_ASSERT_TRUE(q.pop(&e));
  TEST_ASSERT_EQUAL_HEX8(0xB0, e.msg.status);
  TEST_ASSERT_EQUAL(7, e.msg.data1);
  TEST_ASSERT_EQUAL(100, e.msg.data2);
  TEST_ASSERT_FALSE(q.pop(&e));
}

void test_port_counts_what_a_full_queue_drops() {
  Events q;
  FrameClock c;
  Port p(q, c);
  for (size_t i = 0; i < Events::capacity() + 3; ++i) p.noteOn(1, 60, 1);
  TEST_ASSERT_EQUAL_UINT32(3, p.dropped());
}

void test_stage_applies_a_message_at_its_frame_inside_the_block() {
  Stage<2, 256> s;
  Ramp r;
  s.add(0, r, 48000);
  s.clock().lead = 200;  // due at frame 200: inside the second block of 128
  Port p(s.events(0), s.clock());
  p.noteOn(1, 64, 90);
  int16_t out[2 * 128];
  s.render(out, 128);
  TEST_ASSERT_EQUAL(0, r.landed.size());
  s.render(out, 128);
  TEST_ASSERT_EQUAL(1, r.landed.size());
  TEST_ASSERT_EQUAL_UINT32(200, r.landed[0]);
  TEST_ASSERT_EQUAL_UINT32(256, r.at);  // rendered whole, split at the message
  TEST_ASSERT_EQUAL_UINT32(0, s.stats().late);
  TEST_ASSERT_EQUAL_UINT32(256, s.clock().rendered.load());
}

void test_stage_counts_a_message_due_before_its_block_late() {
  Stage<1, 256> s;
  Ramp r;
  s.add(0, r, 48000);
  int16_t out[2 * 64];
  s.render(out, 64);
  s.render(out, 64);
  s.events(0).push(Event{10, mc::MidiMsg::noteOn(1, 60, 1)});
  s.render(out, 64);
  TEST_ASSERT_EQUAL(1, r.landed.size());
  TEST_ASSERT_EQUAL_UINT32(128, r.landed[0]);  // at the block's start
  TEST_ASSERT_EQUAL_UINT32(1, s.stats().late);
}

void test_stage_keeps_frames_across_the_wrap() {
  Stage<1, 256> s;
  Ramp r;
  s.add(0, r, 48000);
  s.clock().rendered = 0xFFFFFFC0u;  // 64 frames before the wrap
  s.events(0).push(Event{0x10u, mc::MidiMsg::noteOn(1, 60, 1)});
  int16_t out[2 * 128];
  s.render(out, 128);
  TEST_ASSERT_EQUAL(1, r.landed.size());
  TEST_ASSERT_EQUAL_UINT32(64 + 16, r.landed[0]);
  TEST_ASSERT_EQUAL_UINT32(0, s.stats().late);
}

void test_stage_pans_with_equal_power_and_sums_slots() {
  Stage<2, 256> s;
  Constant a, b;
  s.add(0, a, 48000);
  s.add(1, b, 48000);
  s.setPan(0, 0);  // all left
  s.setPan(1, 1);  // all right
  s.setLevel(1, 0.5f);
  int16_t out[2 * 4];
  s.render(out, 4);
  TEST_ASSERT_INT_WITHIN(1, 16384, out[0]);  // .5 at level 1
  TEST_ASSERT_INT_WITHIN(1, 8192, out[1]);   // .5 at level .5
  s.setPan(0, 0.5f);
  s.setLevel(1, 0);
  s.render(out, 4);
  TEST_ASSERT_INT_WITHIN(2, 11585, out[0]);  // .5 x .707 each side
  TEST_ASSERT_INT_WITHIN(2, 11585, out[1]);
}

void test_stage_clips_and_counts() {
  Stage<1, 256> s;
  Constant a;
  a.v = 3;
  s.add(0, a, 48000);
  s.setPan(0, 0);
  int16_t out[2 * 8];
  s.render(out, 8);
  TEST_ASSERT_EQUAL(32767, out[0]);
  TEST_ASSERT_EQUAL_UINT32(8, s.stats().clipped);
}

// The mix alone: past full scale kept, the master left to the device's own output stage, the clock moved on
void test_stage_mixes_alone_without_clipping() {
  Constant a, b;
  a.v = b.v = 1.5f;
  Stage<2, 64> s;
  s.add(0, a, 48000), s.add(1, b, 48000);
  s.setMaster(0.1f);
  s.mix(64);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3 * 0.70710678f, s.left()[63]);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 3 * 0.70710678f, s.right()[0]);
  TEST_ASSERT_EQUAL_UINT32(0, s.stats().clipped);
  TEST_ASSERT_EQUAL_UINT32(64, s.clock().rendered.load());
}

void test_sine_plays_a4_at_440_hz_and_releases() {
  Sine e;
  e.begin(48000);
  e.midi(mc::MidiMsg::noteOn(1, 69, 127));
  std::vector<float> l(48000), r(48000);
  e.render(l.data(), r.data(), 48000);
  int crossings = 0;
  float peak = 0;
  for (size_t k = 1; k < l.size(); ++k) {
    crossings += (l[k - 1] < 0) != (l[k] < 0);
    peak = std::fmax(peak, std::fabs(l[k]));
  }
  TEST_ASSERT_INT_WITHIN(4, 880, crossings);  // two a cycle, over one second
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.25f, peak);
  e.midi(mc::MidiMsg::noteOff(1, 69));
  e.render(l.data(), r.data(), 48000 / 5);  // 200 ms, past the 150 ms release
  TEST_ASSERT_EQUAL(0, e.sounding());
  TEST_ASSERT_EQUAL_FLOAT(0, l[48000 / 5 - 1]);
}

void test_sine_steals_the_oldest_of_eight() {
  Sine e;
  e.begin(48000);
  for (uint8_t n = 60; n < 69; ++n) e.midi(mc::MidiMsg::noteOn(1, n, 100));
  TEST_ASSERT_EQUAL(8, e.sounding());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_queue_holds_its_size_and_keeps_order);
  RUN_TEST(test_port_stamps_a_message_one_lead_ahead);
  RUN_TEST(test_port_skips_sysex_and_realtime_and_reads_two_byte_messages);
  RUN_TEST(test_port_counts_what_a_full_queue_drops);
  RUN_TEST(test_stage_applies_a_message_at_its_frame_inside_the_block);
  RUN_TEST(test_stage_counts_a_message_due_before_its_block_late);
  RUN_TEST(test_stage_keeps_frames_across_the_wrap);
  RUN_TEST(test_stage_pans_with_equal_power_and_sums_slots);
  RUN_TEST(test_stage_clips_and_counts);
  RUN_TEST(test_stage_mixes_alone_without_clipping);
  RUN_TEST(test_sine_plays_a4_at_440_hz_and_releases);
  RUN_TEST(test_sine_steals_the_oldest_of_eight);
  return UNITY_END();
}
