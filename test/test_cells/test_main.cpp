#include <unity.h>
#include <vector>
#include <microcell/clock.h>
#include <microcell/event_loop.h>
#include <microcell/scales.h>
#include <microcell/cells/loop_json.h>

namespace {

struct RecordedEvent {
  uint8_t bus;
  mc::MidiMsg msg;
};

class MockLoopSink : public mc::LoopMidiSink {
public:
  std::vector<RecordedEvent> log;
  void clear() { log.clear(); }
  void sendLoopMidi(uint8_t bus, const mc::MidiMsg& msg) override {
    log.push_back({bus, msg});
  }
};

} // namespace

void test_basic_loop_wrap_and_ordering() {
  MockLoopSink sink;
  mc::MasterClock clock;
  mc::EventLoopPlayer player(sink);
  TEST_ASSERT_TRUE(player.begin(64));
  clock.addListener(&player);

  auto* st = player.acquireStaging();
  TEST_ASSERT_NOT_NULL(st);
  st->setName("Basic");
  st->bpm = 120;
  st->barTicks = 24;
  st->loopTicks = 24;
  // Init program change on Bus A ch 1
  TEST_ASSERT_TRUE(st->addInit(0, 0xC0, 33, 0));
  // Intentionally push unsorted events + NoteOn before NoteOff at tick 12 to test sorting
  TEST_ASSERT_TRUE(st->addEvent(12, 0, 0x90, 60, 100, player.eventCapacity()));
  TEST_ASSERT_TRUE(st->addEvent(12, 0, 0x80, 60, 0, player.eventCapacity()));
  TEST_ASSERT_TRUE(st->addEvent(0,  0, 0x90, 60, 110, player.eventCapacity()));
  TEST_ASSERT_TRUE(st->addEvent(23, 0, 0x80, 60, 0, player.eventCapacity()));
  TEST_ASSERT_TRUE(player.commitStaging(mc::LoopSwapMode::Immediate, false));

  // Commit emits init once immediately
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0xC0, sink.log[0].msg.status);
  sink.clear();

  clock.start(); // Emits init on start
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0xC0, sink.log[0].msg.status);
  sink.clear();

  // Run 2 full loops (48 ticks)
  for (int t = 0; t < 48; ++t) {
    clock.dispatchTick();
  }
  // Each loop: tick 0 NoteOn, tick 12 NoteOff then NoteOn, tick 23 NoteOff = 4 msgs * 2 loops = 8
  TEST_ASSERT_EQUAL_UINT32(8, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x90, sink.log[0].msg.status); // tick 0 On
  TEST_ASSERT_EQUAL_HEX8(0x80, sink.log[1].msg.status); // tick 12 Off BEFORE On
  TEST_ASSERT_EQUAL_HEX8(0x90, sink.log[2].msg.status); // tick 12 On
  TEST_ASSERT_EQUAL_HEX8(0x80, sink.log[3].msg.status); // tick 23 Off
  TEST_ASSERT_EQUAL_HEX8(0x90, sink.log[4].msg.status); // loop 2 tick 0 On
}

void test_transpose_mid_note_no_stuck_notes_and_skip_ch10() {
  MockLoopSink sink;
  mc::MasterClock clock;
  mc::TransposeEngine tr;
  tr.rootNote = 48; // C3
  tr.scale = mc::ScaleType::Chromatic;
  tr.scaleLocked = false;
  tr.quantize = mc::QuantizeMode::Immediate;

  mc::EventLoopPlayer player(sink, &tr);
  TEST_ASSERT_TRUE(player.begin(64));
  clock.addListener(&tr);
  clock.addListener(&player);

  auto* st = player.acquireStaging();
  st->setName("TranspTest");
  st->barTicks = 96;
  st->loopTicks = 96;
  // Melodic note on Ch 1 (bus 0): C4 (60) at tick 0 -> off at tick 20
  st->addEvent(0,  0, 0x90, 60, 100, player.eventCapacity());
  st->addEvent(20, 0, 0x80, 60, 0,   player.eventCapacity());
  // Drum hit on Ch 10 (status 0x99 / 0x89): Kick (36) at tick 0 -> off at tick 6
  st->addEvent(0,  0, 0x99, 36, 120, player.eventCapacity());
  st->addEvent(6,  0, 0x89, 36, 0,   player.eventCapacity());
  TEST_ASSERT_TRUE(player.commitStaging(mc::LoopSwapMode::Immediate, false));
  sink.clear();

  // Transpose +4 semitones before tick 0
  tr.requestFromKey(52, false); // E3 -> +4
  clock.start();

  // Tick 0: Ch 1 plays 64 (60+4), Ch 10 stays 36 (drums never transposed!)
  clock.dispatchTick();
  TEST_ASSERT_EQUAL_UINT32(2, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x90, sink.log[0].msg.status);
  TEST_ASSERT_EQUAL_UINT8(64,  sink.log[0].msg.data1);
  TEST_ASSERT_EQUAL_HEX8(0x99, sink.log[1].msg.status);
  TEST_ASSERT_EQUAL_UINT8(36,  sink.log[1].msg.data1);

  // Change transpose mid-note to +7 at tick 10!
  for (int t = 1; t < 10; ++t) clock.dispatchTick();
  tr.requestFromKey(55, true); // G3 -> +7 (Immediate)

  sink.clear();
  for (int t = 10; t <= 20; ++t) clock.dispatchTick();

  // At tick 20, NoteOff MUST release 64 (the note actually triggered!), NOT 67!
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x80, sink.log[0].msg.status);
  TEST_ASSERT_EQUAL_UINT8(64,  sink.log[0].msg.data1);
}

void test_bar_quantized_hot_swap_flushes_notes_and_bend() {
  MockLoopSink sink;
  mc::MasterClock clock;
  mc::EventLoopPlayer player(sink);
  TEST_ASSERT_TRUE(player.begin(64));
  clock.addListener(&player);

  // Loop A: barTicks=24, loopTicks=48, sustains note 60 + pitch bend on Ch 1 from tick 0..47
  auto* stA = player.acquireStaging();
  stA->setName("LoopA");
  stA->barTicks = 24;
  stA->loopTicks = 48;
  stA->addEvent(0, 0, 0xE0, 0x00, 0x60, player.eventCapacity()); // non-center bend
  stA->addEvent(0, 0, 0x90, 60, 100, player.eventCapacity());
  stA->addEvent(47, 0, 0x80, 60, 0, player.eventCapacity());
  TEST_ASSERT_TRUE(player.commitStaging(mc::LoopSwapMode::Immediate, false));
  sink.clear();

  clock.start();
  for (int t = 0; t < 10; ++t) clock.dispatchTick();
  TEST_ASSERT_EQUAL_UINT32(2, sink.log.size()); // bend + noteOn(60)
  sink.clear();

  // Stage Loop B while playing, quantized to next bar boundary (tick 24)
  auto* stB = player.acquireStaging();
  stB->setName("LoopB");
  stB->barTicks = 24;
  stB->loopTicks = 48;
  stB->addEvent(24, 2, 0x91, 72, 95, player.eventCapacity()); // Bus C ch 2 note 72 at tick 24
  TEST_ASSERT_TRUE(player.commitStaging(mc::LoopSwapMode::Bar, true));
  TEST_ASSERT_TRUE(player.isSwapPending());

  // Ticks 10..23: swap must NOT fire yet
  for (int t = 10; t < 24; ++t) clock.dispatchTick();
  TEST_ASSERT_TRUE(player.isSwapPending());
  TEST_ASSERT_EQUAL_UINT32(0, sink.log.size());

  // Tick 24 (bar boundary): swaps -> flushes note 60 Off + recenters Ch 1 bend + plays Loop B tick 24 note 72!
  clock.dispatchTick();
  TEST_ASSERT_FALSE(player.isSwapPending());
  TEST_ASSERT_EQUAL_STRING("LoopB", player.pieceName());
  TEST_ASSERT_EQUAL_UINT32(3, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x80, sink.log[0].msg.status); // flush note 60 off
  TEST_ASSERT_EQUAL_UINT8(60,  sink.log[0].msg.data1);
  TEST_ASSERT_EQUAL_HEX8(0xE0, sink.log[1].msg.status); // recenter bend (0x00, 0x40)
  TEST_ASSERT_EQUAL_UINT8(0x00, sink.log[1].msg.data1);
  TEST_ASSERT_EQUAL_UINT8(0x40, sink.log[1].msg.data2);
  TEST_ASSERT_EQUAL_UINT8(2,    sink.log[2].bus);       // Bus C
  TEST_ASSERT_EQUAL_HEX8(0x91, sink.log[2].msg.status); // Loop B note 72
  TEST_ASSERT_EQUAL_UINT8(72,  sink.log[2].msg.data1);

  // Stop flushes Loop B's active note 72 cleanly
  sink.clear();
  clock.stop();
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x81, sink.log[0].msg.status);
  TEST_ASSERT_EQUAL_UINT8(72,  sink.log[0].msg.data1);
}

void test_mute_flushes_and_preserves_phase() {
  MockLoopSink sink;
  mc::MasterClock clock;
  mc::EventLoopPlayer player(sink);
  TEST_ASSERT_TRUE(player.begin(64));
  clock.addListener(&player);

  auto* st = player.acquireStaging();
  st->setName("MutePhase");
  st->barTicks = 24;
  st->loopTicks = 24;
  st->addEvent(0,  0, 0x90, 60, 100, player.eventCapacity());
  st->addEvent(10, 0, 0x80, 60, 0,   player.eventCapacity());
  st->addEvent(12, 0, 0x90, 67, 100, player.eventCapacity());
  st->addEvent(20, 0, 0x80, 67, 0,   player.eventCapacity());
  TEST_ASSERT_TRUE(player.commitStaging(mc::LoopSwapMode::Immediate, false));
  sink.clear();

  clock.start();
  clock.dispatchTick(); // tick 0 -> note 60 on
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  sink.clear();

  // Mute at tick 5 -> must immediately flush note 60 off
  for (int t = 1; t < 5; ++t) clock.dispatchTick();
  player.setMuted(true);
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x80, sink.log[0].msg.status);
  TEST_ASSERT_EQUAL_UINT8(60,  sink.log[0].msg.data1);
  sink.clear();

  // Advance while muted past tick 10 (must emit nothing)
  for (int t = 5; t < 12; ++t) clock.dispatchTick();
  TEST_ASSERT_EQUAL_UINT32(0, sink.log.size());

  // Unmute right before tick 12 -> tick 12 note 67 fires in exact phase!
  player.setMuted(false);
  clock.dispatchTick(); // tick 12
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_HEX8(0x90, sink.log[0].msg.status);
  TEST_ASSERT_EQUAL_UINT8(67,  sink.log[0].msg.data1);
}

void test_json_parser_compact_payload() {
  MockLoopSink sink;
  mc::EventLoopPlayer player(sink);
  TEST_ASSERT_TRUE(player.begin(64));
  auto* st = player.acquireStaging();

  const char* json =
    "{\"v\":1,\"name\":\"Electroswing\",\"bpm\":124,\"ppqn\":24,\"barTicks\":96,\"loopTicks\":384,"
    "\"swap\":\"loop\",\"applyBpm\":true,\"save\":true,"
    "\"init\":[[0,192,33,0],[0,193,4,0]],"
    "\"events\":[[0,0,144,60,100],[12,0,128,60,0],[24,2,145,48,110]],"
    "\"frees\":[{\"id\":\"sam.rev_lvl\",\"val\":55},"
    "{\"label\":\"Lead Cut\",\"bus\":0,\"ch\":1,\"cc\":74,\"val\":88,\"min\":0,\"max\":127,\"midiCc\":21}]}";

  mc::cells::ParseResult res;
  TEST_ASSERT_TRUE(mc::cells::LoopJsonParser::parse(json, std::strlen(json), *st, player.eventCapacity(), res));
  TEST_ASSERT_TRUE(res.ok);
  TEST_ASSERT_EQUAL_STRING("Electroswing", st->name);
  TEST_ASSERT_EQUAL_UINT16(124, st->bpm);
  TEST_ASSERT_EQUAL_UINT32(96, st->barTicks);
  TEST_ASSERT_EQUAL_UINT32(384, st->loopTicks);
  TEST_ASSERT_EQUAL(mc::LoopSwapMode::Loop, res.swapMode);
  TEST_ASSERT_TRUE(res.saveToFlash);
  TEST_ASSERT_EQUAL_UINT16(2, st->initCount);
  TEST_ASSERT_EQUAL_UINT32(3, st->eventCount);
  TEST_ASSERT_EQUAL_UINT32(2, res.freeCount);
  TEST_ASSERT_EQUAL_STRING("sam.rev_lvl", res.frees[0].targetId);
  TEST_ASSERT_EQUAL_INT32(55, res.frees[0].value);
  TEST_ASSERT_EQUAL_STRING("Lead Cut", res.frees[1].label);
  TEST_ASSERT_EQUAL_UINT8(74, res.frees[1].cc);
  TEST_ASSERT_EQUAL_UINT8(21, res.frees[1].midiCc);

  TEST_ASSERT_TRUE(player.commitStaging(res.swapMode, false));
  TEST_ASSERT_EQUAL_STRING("Electroswing", player.pieceName());
}

// 4 bars of 24 ticks, one marker note per bar (note = 60 + bar) so the played bar is observable.
static void loadFourBarMarkers(mc::EventLoopPlayer& player) {
  auto* st = player.acquireStaging();
  st->setName("Cue");
  st->barTicks = 24;
  st->loopTicks = 96;
  for (uint8_t bar = 0; bar < 4; ++bar) {
    st->addEvent(bar * 24U,      0, 0x90, static_cast<uint8_t>(60 + bar), 100, player.eventCapacity());
    st->addEvent(bar * 24U + 20, 0, 0x80, static_cast<uint8_t>(60 + bar), 0,   player.eventCapacity());
  }
  TEST_ASSERT_TRUE(player.commitStaging(mc::LoopSwapMode::Immediate, false));
}

static int lastNoteOn(const MockLoopSink& sink) {
  for (auto it = sink.log.rbegin(); it != sink.log.rend(); ++it) {
    if (it->msg.type() == 0x90 && it->msg.data2 > 0) return it->msg.data1;
  }
  return -1;
}

void test_cue_to_bar_keeps_phase_and_flushes() {
  MockLoopSink sink;
  mc::MasterClock clock;
  mc::EventLoopPlayer player(sink);
  TEST_ASSERT_TRUE(player.begin(64));
  clock.addListener(&player);
  loadFourBarMarkers(player);
  clock.start();
  for (int t = 0; t < 30; ++t) clock.dispatchTick(); // inside bar 1 (note 61 sounding)
  TEST_ASSERT_EQUAL_INT(61, lastNoteOn(sink));

  sink.clear();
  player.cueToBar(3);
  // The sounding note of bar 1 is released immediately
  TEST_ASSERT_EQUAL_UINT32(1, sink.log.size());
  TEST_ASSERT_EQUAL_UINT8(61, sink.log[0].msg.data1);

  // Phase within the bar is preserved: next bar line lands on bar 0 (wrap after bar 3)
  sink.clear();
  for (int t = 30; t < 49; ++t) clock.dispatchTick();
  TEST_ASSERT_EQUAL_INT(60, lastNoteOn(sink));
}

void test_loop_window_repeats_bar_and_slips_back() {
  MockLoopSink sink;
  mc::MasterClock clock;
  mc::EventLoopPlayer player(sink);
  TEST_ASSERT_TRUE(player.begin(64));
  clock.addListener(&player);
  loadFourBarMarkers(player);
  clock.start();
  for (int t = 0; t < 12; ++t) clock.dispatchTick(); // bar 0

  player.setLoopWindow(2, 1); // hold "bar 3" pad
  TEST_ASSERT_TRUE(player.isLoopWindowActive());
  sink.clear();
  for (int t = 12; t < 84; ++t) clock.dispatchTick(); // 3 bars of wall time
  int ons = 0;
  for (const auto& e : sink.log) {
    if (e.msg.type() == 0x90 && e.msg.data2 > 0) {
      TEST_ASSERT_EQUAL_UINT8(62, e.msg.data1); // only bar 2 plays
      ++ons;
    }
  }
  TEST_ASSERT_EQUAL_INT(3, ons);

  player.setLoopWindow(0, 0); // release: slip back to where the piece would be (bar 3)
  sink.clear();
  for (int t = 84; t < 96; ++t) clock.dispatchTick();
  for (int t = 96; t < 97; ++t) clock.dispatchTick(); // next bar line -> bar 0
  TEST_ASSERT_EQUAL_INT(60, lastNoteOn(sink));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_cue_to_bar_keeps_phase_and_flushes);
  RUN_TEST(test_loop_window_repeats_bar_and_slips_back);
  RUN_TEST(test_basic_loop_wrap_and_ordering);
  RUN_TEST(test_transpose_mid_note_no_stuck_notes_and_skip_ch10);
  RUN_TEST(test_bar_quantized_hot_swap_flushes_notes_and_bend);
  RUN_TEST(test_mute_flushes_and_preserves_phase);
  RUN_TEST(test_json_parser_compact_payload);
  return UNITY_END();
}
