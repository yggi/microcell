#include <unity.h>

#include <cstring>
#include <memory_resource>
#include <string>
#include <vector>

#include <microcell/rt/arena.h>
#include <microcell/rt/console.h>
#include <microcell/rt/governor.h>
#include <microcell/rt/memory.h>
#include <microcell/rt/meter.h>
#include <microcell/rt/parts.h>
#include <microcell/rt/probe.h>
#include <microcell/rt/report.h>
#include <microcell/usb_watch.h>

using namespace mc::rt;

namespace {

uint64_t fakeNow = 0;
uint64_t fakeClock() { return fakeNow; }
std::vector<std::string> printed;
void capture(const char* l) { printed.emplace_back(l); }
bool saw(const char* part) {
  for (const auto& l : printed)
    if (l.find(part) != std::string::npos) return true;
  return false;
}

// A block of `us`, its sections as given
template <class M> bool block(M& m, uint32_t us, uint32_t underruns = 0, int s = -1, uint32_t sUs = 0) {
  m.blockStart();
  if (s >= 0) m.record(s, sUs);
  fakeNow += us;
  return m.blockEnd(underruns);
}

Window win(uint32_t meanUs, uint32_t underruns = 0) {
  Window w;
  w.blocks = 100, w.meanUs = meanUs, w.worstUs = meanUs, w.budgetUs = 1000, w.underruns = underruns;
  return w;
}

}  // namespace

void setUp() {
  fakeNow = 1000;
  printed.clear();
}
void tearDown() {}

void test_meter_sums_sections_and_blocks() {
  Meter<4> m("sound", 1000, fakeClock);
  const int pads = m.add("pads"), verb = m.add("reverb");
  block(m, 500, 0, pads, 200);
  m.doing = "drawing";
  block(m, 1500, 0, verb, 700);
  m.doing = "idle";
  block(m, 700);
  const Report r = m.takeNow();
  TEST_ASSERT_EQUAL_UINT32(3, r.blocks);
  TEST_ASSERT_EQUAL_UINT32(900, r.meanUs());
  TEST_ASSERT_EQUAL_UINT32(1500, r.block.worstUs);
  TEST_ASSERT_EQUAL_STRING("drawing", r.worstWhile);
  TEST_ASSERT_EQUAL_UINT32(1, r.over);
  TEST_ASSERT_EQUAL_INT(pads, r.find("pads"));
  TEST_ASSERT_EQUAL_UINT32(200 / 3, r.meanUs(pads));
  TEST_ASSERT_EQUAL_UINT32(700, r.section[verb].worstUs);
  TEST_ASSERT_EQUAL_UINT32(0, m.takeNow().blocks);  // taken: begun again
}

void test_meter_counts_underruns_from_a_running_total() {
  Meter<2> m("sound", 1000, fakeClock);
  block(m, 100, 5);  // 5 before its first block: not the blocks'
  block(m, 100, 5);
  block(m, 100, 8);
  TEST_ASSERT_EQUAL_UINT32(3, m.takeNow().underruns);
}

void test_meter_closes_windows() {
  Meter<2> m("sound", 1000, fakeClock);
  m.setWindow(4);
  TEST_ASSERT_FALSE(block(m, 400));
  TEST_ASSERT_FALSE(block(m, 600));
  TEST_ASSERT_FALSE(block(m, 1200, 1));
  TEST_ASSERT_TRUE(block(m, 800, 1));
  TEST_ASSERT_EQUAL_UINT32(750, m.window().meanUs);
  TEST_ASSERT_EQUAL_UINT32(1200, m.window().worstUs);
  TEST_ASSERT_EQUAL_UINT32(1, m.window().over);
  TEST_ASSERT_EQUAL_UINT32(1, m.window().underruns);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.75f, m.window().load());
}

Meter<2>* across = nullptr;
void writerRunsABlock() { block(*across, 300); }

void test_meter_hands_its_sums_to_a_reader_at_the_next_block() {
  Meter<2> m("sound", 1000, fakeClock);
  across = &m;
  block(m, 500);
  Report r;
  TEST_ASSERT_TRUE(m.take(r, writerRunsABlock, 3));  // the writer's next block hands them over
  TEST_ASSERT_EQUAL_UINT32(2, r.blocks);
  TEST_ASSERT_TRUE(r.answered);
  TEST_ASSERT_FALSE(m.take(r, nullptr, 3));  // no block ran: no answer
  TEST_ASSERT_FALSE(r.answered);
  TEST_ASSERT_EQUAL_STRING("sound", r.name);
}

uint32_t fakeCount = 0;
uint32_t fakeCounter() { return fakeCount; }

void test_meter_keeps_its_worst_block_and_stalls_section_by_section() {
  Meter<4> m("sound", 1000, fakeClock);
  const int voice = m.add("voice"), layer = m.add("v.body", voice), verb = m.add("reverb");
  m.setStall(3000);
  m.setCounter("allocations", fakeCounter);
  block(m, 800, 0, verb, 100);
  // a stall: the voice 2000 (its layer 1500 within it), 6000 in no section, 4 allocations
  m.blockStart();
  m.record(voice, 2000);
  m.record(layer, 1500);
  fakeCount += 4;
  m.doing = "saving";
  fakeNow += 8000;
  m.blockEnd();
  m.doing = "idle";
  block(m, 900);
  const Report r = m.takeNow();
  TEST_ASSERT_EQUAL_UINT32(8000, r.worst.us);
  TEST_ASSERT_EQUAL_STRING("saving", r.worst.doing);
  TEST_ASSERT_EQUAL_UINT32(2000, r.worst.section[voice]);
  TEST_ASSERT_EQUAL_UINT32(4, r.worst.counted);
  TEST_ASSERT_EQUAL_UINT32(6000, r.unaccounted(r.worst));  // the layer is the voice's: not counted twice
  TEST_ASSERT_EQUAL_UINT32(1, r.stalls);
  Block b[Meter<4>::STALLS];
  TEST_ASSERT_EQUAL_INT(1, m.stalls(b, Meter<4>::STALLS));
  TEST_ASSERT_EQUAL_UINT32(8000, b[0].us);
  TEST_ASSERT_EQUAL_UINT32(0, b[0].section[verb]);  // each block's own sections, not the last one's
  Console c("dev", capture);
  printStalls(c, m);
  TEST_ASSERT_TRUE(saw("dev sound: 1 stalls (blocks of 3000 us or more)"));
  TEST_ASSERT_TRUE(saw("dev sound stall 8000 us while saving"));
  TEST_ASSERT_TRUE(saw("voice 2000; 6000 in none; 4 allocations"));
}

void test_meter_keeps_its_last_stalls_oldest_first() {
  Meter<2> m("sound", 1000, fakeClock);
  m.setStall(2000);
  for (uint32_t i = 0; i < 10; ++i) block(m, 2000 + i);
  Block b[Meter<2>::STALLS];
  TEST_ASSERT_EQUAL_INT(8, m.stalls(b, 8));
  TEST_ASSERT_EQUAL_UINT32(2002, b[0].us);
  TEST_ASSERT_EQUAL_UINT32(2009, b[7].us);
  TEST_ASSERT_EQUAL_UINT32(10, m.stallCount());
}

void test_memory_lines() {
  Console c("dev", capture);
  Memory was, now;
  was.internal.freeB = 45000;
  now.internal = {36000, 100000, 18000, 30000, 400};
  now.counted = was.counted = true;
  was.core[1] = {100, 90, 0, 8000, 6000};
  now.core[1] = {160, 140, 0, 12000, 9000};
  now.atUs = 10000000, was.atUs = 0;
  now.tasks = 1;
  now.task[0] = {"sound", 9000};
  printMemory(c, now, &was);
  TEST_ASSERT_TRUE(saw("dev memory internal: 36000 B free (-9000 B since), at least 30000 B since the start, largest block 18000 B (50% fragmented)"));
  TEST_ASSERT_TRUE(saw("dev memory core 1: 60 allocations, 50 let go, +1000 B kept"));
  TEST_ASSERT_TRUE(saw("dev memory core 1: 6.0 allocations a second"));
  TEST_ASSERT_TRUE(saw("dev memory task sound: 9000 B of stack"));
}

void test_arena_serves_classes_and_reuses_what_is_freed() {
  alignas(8) static uint8_t mem[1024];
  Arena a(mem, sizeof(mem));
  void* p = a.allocate(20);  // the 24-byte class
  TEST_ASSERT_NOT_NULL(p);
  TEST_ASSERT_TRUE(a.owns(p));
  TEST_ASSERT_EQUAL_UINT32(24, a.sizeOf(p));
  TEST_ASSERT_EQUAL_UINT32(0, reinterpret_cast<uintptr_t>(p) % 8);
  std::memset(p, 0x5A, 20);
  void* q = a.allocate(100);  // 128
  TEST_ASSERT_EQUAL_UINT32(128, a.sizeOf(q));
  TEST_ASSERT_EQUAL_UINT32(24 + 128, a.stats().live);
  TEST_ASSERT_TRUE(a.deallocate(p));
  TEST_ASSERT_EQUAL_PTR(p, a.allocate(17));  // its class's freed block, again
  TEST_ASSERT_EQUAL_UINT32(2, a.stats().inClass[Arena::classOf(24)] + a.stats().inClass[Arena::classOf(128)]);
  TEST_ASSERT_NULL(a.allocate(4096));  // past the largest: the heap's
  TEST_ASSERT_EQUAL_UINT32(1, a.stats().refused);
  int x = 0;
  TEST_ASSERT_FALSE(a.owns(&x));
  TEST_ASSERT_FALSE(a.deallocate(&x));
}

void test_arena_when_used_up_splits_a_larger_free_block() {
  alignas(8) static uint8_t mem[200];
  Arena a(mem, sizeof(mem));
  void* big = a.allocate(128);  // 136 of 200 carved
  TEST_ASSERT_NOT_NULL(big);
  TEST_ASSERT_NOT_NULL(a.allocate(40));  // 48 + 8: 192 carved
  TEST_ASSERT_NULL(a.allocate(16));      // no room, nothing free
  a.deallocate(big);
  // the 128's block split: 16 (and its header) taken, the 112 left a free 96 (and its header), 8 bytes lost
  void* small = a.allocate(16);
  TEST_ASSERT_EQUAL_PTR(big, small);
  TEST_ASSERT_EQUAL_UINT32(16, a.sizeOf(small));
  TEST_ASSERT_EQUAL_UINT32(1, a.stats().splits);
  TEST_ASSERT_EQUAL_UINT32(8, a.stats().lost);
  void* mid = a.allocate(90);  // the 96 left over, not carved (there's no room)
  TEST_ASSERT_EQUAL_PTR(static_cast<uint8_t*>(big) + 24, mid);
  TEST_ASSERT_EQUAL_UINT32(96, a.sizeOf(mid));
  TEST_ASSERT_TRUE(a.deallocate(small));
  TEST_ASSERT_FALSE(a.deallocate(small));  // twice: a stray, counted
  TEST_ASSERT_EQUAL_UINT32(1, a.stats().strays);
  TEST_ASSERT_EQUAL_UINT32(128 + 48, a.stats().liveHigh);  // (before the split: the 128 and the 48)
}

void test_arena_as_a_pmr_resource() {
  alignas(8) static uint8_t mem[4096];
  Arena a(mem, sizeof(mem));
  ArenaResource r(a);
  {
    std::pmr::vector<int> v(&r);
    for (int i = 0; i < 100; ++i) v.push_back(i);
    TEST_ASSERT_TRUE(a.owns(v.data()));
    std::pmr::vector<char> huge(5000, 'x', &r);  // past the largest: upstream's
    TEST_ASSERT_FALSE(a.owns(huge.data()));
  }
  TEST_ASSERT_EQUAL_UINT32(0, a.stats().live);
}

void test_governor_sheds_in_order_and_gives_back_in_reverse() {
  Governor g;
  g.policy.settle = 1, g.policy.restoreAfter = 2;
  int voices = 4, drums = 1;
  std::vector<std::string> log;
  g.add("voice", [&](bool shed) {
    if (shed && voices <= 2) return false;
    if (!shed && voices >= 4) return false;
    voices += shed ? -1 : 1;
    log.push_back(shed ? "voice-" : "voice+");
    return true;
  });
  g.add("drums", [&](bool shed) {
    if (shed == !drums) return false;
    drums = !shed;
    log.push_back(shed ? "drums-" : "drums+");
    return true;
  });
  TEST_ASSERT_TRUE(g.window(win(1050)));  // over: voice 3
  TEST_ASSERT_FALSE(g.window(win(1000)));  // settling
  TEST_ASSERT_TRUE(g.window(win(980)));   // voice 2
  g.window(win(950));
  TEST_ASSERT_TRUE(g.window(win(950)));   // voice can't: drums
  TEST_ASSERT_EQUAL_INT(2, voices);
  TEST_ASSERT_EQUAL_INT(0, drums);
  TEST_ASSERT_EQUAL_INT(3, g.depth());
  TEST_ASSERT_EQUAL_INT(2, g.shedOf(0));
  TEST_ASSERT(g.health() == Health::Strained);
  g.window(win(300));
  g.window(win(300));
  TEST_ASSERT_EQUAL_INT(1, drums);  // given back first
  TEST_ASSERT_EQUAL_INT(2, g.depth());
  for (int i = 0; i < 6; ++i) g.window(win(300));
  TEST_ASSERT_EQUAL_INT(4, voices);
  TEST_ASSERT_EQUAL_INT(0, g.depth());
  TEST_ASSERT(g.health() == Health::Ok);
}

void test_governor_sheds_on_an_underrun_and_shows_late() {
  Governor g;
  g.policy.lateHold = 2;
  int shed = 0;
  g.add("x", [&](bool s) { return s ? (++shed, true) : (--shed, true); });
  TEST_ASSERT_TRUE(g.window(win(500, 3)));
  TEST_ASSERT(g.health() == Health::Late);
  TEST_ASSERT_EQUAL_UINT32(3, g.underruns());
  g.window(win(500));
  g.window(win(500));
  TEST_ASSERT(g.health() == Health::Strained);  // not late any more; a step still shed
}

void test_governor_sheds_every_window_while_it_is_late() {
  Governor g;
  g.policy.settle = 3;
  int n = 0;
  g.add("x", [&](bool s) { return s ? (++n, true) : (--n, true); });
  g.window(win(950));  // over: shed, then settle
  g.window(win(950));  // settling: over isn't enough
  TEST_ASSERT_EQUAL_INT(1, n);
  g.window(win(950, 2));  // late: no waiting
  g.window(win(950, 1));
  TEST_ASSERT_EQUAL_INT(3, n);
}

void test_governor_waits_for_room_for_what_a_step_costs() {
  Governor g;
  g.policy.settle = 1, g.policy.restoreAfter = 1, g.policy.restoreBelow = 0.7f;
  int on = 1;
  g.add("big", [&](bool s) { return s == static_cast<bool>(on) ? (on = !s, true) : false; });
  g.window(win(1000));  // shed at 100%
  g.window(win(600));   // what it bought, learnt: 40%
  TEST_ASSERT_EQUAL_INT(0, on);
  for (int i = 0; i < 5; ++i) g.window(win(600));  // 60% + 40% isn't under 70%
  TEST_ASSERT_EQUAL_INT(0, on);
  g.window(win(200));
  TEST_ASSERT_EQUAL_INT(1, on);
}

void test_governor_held_and_asked() {
  Governor g;
  int n = 0;
  g.add("x", [&](bool s) { return s ? (++n, true) : (n > 0 ? (--n, true) : false); });
  g.automatic = false;
  TEST_ASSERT_FALSE(g.window(win(2000, 4)));  // held: nothing moves
  TEST_ASSERT_EQUAL_INT(0, n);
  g.ask(1);
  TEST_ASSERT_TRUE(g.window(win(500)));
  TEST_ASSERT_EQUAL_INT(1, n);
  g.ask(-2);
  g.window(win(500));
  TEST_ASSERT_EQUAL_INT(0, n);
}

void test_console_runs_commands_with_words_and_says_what_it_doesnt_know() {
  Console c("dev", capture);
  long got = -1;
  std::string name;
  c.add("vol", "N", "the volume", [&](const Console::Args& a) { a.num(1, got); });
  c.add("say", "WORD", "says it", [&](const Console::Args& a) { name = a[1]; });
  for (const char ch : std::string("vol 42 ; say  hi\n")) c.feed(ch);
  TEST_ASSERT_EQUAL(42, got);
  TEST_ASSERT_EQUAL_STRING("hi", name.c_str());
  TEST_ASSERT_FALSE(c.run("nope"));
  TEST_ASSERT_TRUE(saw("dev doesn't know \"nope\""));
  c.run("help");
  TEST_ASSERT_TRUE(saw("  vol N: the volume"));
}

void test_parts_switch_by_name_and_baseline() {
  Console c("dev", capture);
  Parts p;
  bool radio = true;
  const int screen = p.add("screen", "drawing");
  p.add("wifi", "the radio", [&](bool on) { radio = on; });
  p.attach(c);
  c.run("baseline");
  TEST_ASSERT_FALSE(p.on(screen));
  TEST_ASSERT_FALSE(radio);
  TEST_ASSERT_TRUE(saw("parts: -screen -wifi"));
  c.run("on screen");
  TEST_ASSERT_TRUE(p.on(screen));
  c.run("only wifi");
  TEST_ASSERT_FALSE(p.on(screen));
  TEST_ASSERT_TRUE(radio);
  c.run("off bogus");
  TEST_ASSERT_TRUE(saw("has no part \"bogus\""));
}

void test_probe_runs_a_plan_and_prints_a_table() {
  Console c("dev", capture);
  Parts p;
  const int screen = p.add("screen", "drawing");
  p.attach(c);
  Probe probe(c);
  probe.columns[0] = "us";
  probe.columnCount = 1;
  int starts = 0;
  probe.start = [&] { ++starts; };
  probe.finish = [&](const char*, float* v) { v[0] = p.on(screen) ? 900.0f : 600.0f; };
  static const Probe::Step steps[] = {{"baseline", "baseline"}, {"+screen", "on screen"}};
  probe.plan({"parts", "each part", "", "on all", steps, 2});
  probe.attach();
  c.run("probe 10 20");
  TEST_ASSERT_TRUE(probe.running());
  for (uint32_t t = 0; t <= 100; t += 5) probe.tick(t);
  TEST_ASSERT_FALSE(probe.running());
  TEST_ASSERT_EQUAL_INT(2, starts);
  TEST_ASSERT_TRUE(saw("dev probe parts baseline: us 600.0"));
  TEST_ASSERT_TRUE(saw("dev probe parts +screen: us 900.0 (+300.0)"));
  TEST_ASSERT_TRUE(saw("dev table step"));
  TEST_ASSERT_TRUE(p.on(screen));  // its teardown
  TEST_ASSERT_EQUAL_UINT32(3000, probe.settleMs);  // a run's own times are its own: the next plan runs at the defaults
  TEST_ASSERT_EQUAL_UINT32(5000, probe.measureMs);
}

void test_report_prints_its_lines() {
  Console c("dev", capture);
  Meter<2> m("sound", 1000, fakeClock);
  const int pads = m.add("pads");
  block(m, 800, 0, pads, 400);
  printReport(c, m.takeNow());
  TEST_ASSERT_TRUE(saw("dev sound: 1 blocks of 1000 us"));
  TEST_ASSERT_TRUE(saw("mean 800 us 80.0%"));
  TEST_ASSERT_TRUE(saw("pads"));
  Governor g;
  printGovernor(c, g);
  TEST_ASSERT_TRUE(saw("dev governor: ok"));
}

void test_usb_watch_counts_losses_and_whose_hands_were_on() {
  mc::UsbWatch w;
  const auto step = [&](bool up, uint32_t ms) { return static_cast<int>(w.step(up, ms)); };
  TEST_ASSERT_EQUAL(mc::UsbWatch::NOTHING, step(false, 0));  // (no computer yet: nothing lost)
  TEST_ASSERT_EQUAL(mc::UsbWatch::NOTHING, step(true, 300));
  w.touched(900);
  TEST_ASSERT_EQUAL(mc::UsbWatch::LOST, step(false, 1000));
  TEST_ASSERT_TRUE(w.byTouch);
  TEST_ASSERT_EQUAL(mc::UsbWatch::NOTHING, step(false, 2000));  // said once
  TEST_ASSERT_EQUAL(mc::UsbWatch::BACK, step(true, 4000));
  TEST_ASSERT_EQUAL_UINT32(3000, w.awayMs.load());
  // hands long off: a loss of its own
  TEST_ASSERT_EQUAL(mc::UsbWatch::LOST, step(false, 9000));
  TEST_ASSERT_FALSE(w.byTouch);
  TEST_ASSERT_EQUAL_UINT32(2, w.losses.load());
  TEST_ASSERT_EQUAL_UINT32(1, w.touchLosses.load());
  TEST_ASSERT_EQUAL_UINT32(1, w.returns.load());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_meter_sums_sections_and_blocks);
  RUN_TEST(test_meter_counts_underruns_from_a_running_total);
  RUN_TEST(test_meter_closes_windows);
  RUN_TEST(test_meter_hands_its_sums_to_a_reader_at_the_next_block);
  RUN_TEST(test_meter_keeps_its_worst_block_and_stalls_section_by_section);
  RUN_TEST(test_meter_keeps_its_last_stalls_oldest_first);
  RUN_TEST(test_memory_lines);
  RUN_TEST(test_arena_serves_classes_and_reuses_what_is_freed);
  RUN_TEST(test_arena_when_used_up_splits_a_larger_free_block);
  RUN_TEST(test_arena_as_a_pmr_resource);
  RUN_TEST(test_governor_sheds_in_order_and_gives_back_in_reverse);
  RUN_TEST(test_governor_sheds_on_an_underrun_and_shows_late);
  RUN_TEST(test_governor_sheds_every_window_while_it_is_late);
  RUN_TEST(test_governor_waits_for_room_for_what_a_step_costs);
  RUN_TEST(test_governor_held_and_asked);
  RUN_TEST(test_console_runs_commands_with_words_and_says_what_it_doesnt_know);
  RUN_TEST(test_parts_switch_by_name_and_baseline);
  RUN_TEST(test_probe_runs_a_plan_and_prints_a_table);
  RUN_TEST(test_report_prints_its_lines);
  RUN_TEST(test_usb_watch_counts_losses_and_whose_hands_were_on);
  return UNITY_END();
}
