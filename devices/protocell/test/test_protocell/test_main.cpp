#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <microcell/cells/instrument.h>
#include <microcell/cells/processor.h>
#include <microcell/controls.h>

#include "../../src/board.h"
#include "../../src/channels.h"
#include "../../src/checks.h"
#include "../../src/controls.h"
#include "../../src/held.h"
#include "../../src/instruments.h"
#include "../../src/output.h"
#include "../../src/hands.h"
#include "../../src/pins.h"
#include "../../src/recording.h"

using namespace protocell;

void setUp() {}
void tearDown() {}

static const mc::ControlTable table(PROTOCELL);

// ---- the controls

void test_table_is_sound() {
  TEST_ASSERT_EQUAL_INT(-1, table.firstProblem());
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"protocell\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), table.manifestLength());
}

// What a host reads before it sends an instrument: the format, and the slots after the built-in ones
void test_the_manifest_says_what_it_takes() {
  std::string m;
  table.appendManifest(m);
  char want[420];
  std::snprintf(want, sizeof(want), "\"cells\":{\"plays\":[\"instrument\"],\"bytecode\":%d,\"dictionary\":\"%08x\",\"profile\":4,\"voices\":16,\"bank\":1,\"first\":13,\"last\":127,\"processors\":{\"own\":%d,\"channel\":%d,\"pattern\":%d,\"patterns\":%d},"
                "\"wholes\":{\"slot\":%d,\"count\":%d,\"parts\":%d,\"control\":\"play.whole\"}}",
                mc::cells::bytecode::VERSION, static_cast<unsigned>(mc::cells::bytecode::DICTIONARY_HASH), PROCESSOR_OWN, PROCESSOR_OF, PATTERN_OF, PATTERNS, WHOLE_OF, WHOLES, PARTS);
  TEST_ASSERT_TRUE(table.indexOf("play.whole") >= 0);
  TEST_ASSERT_TRUE(table.indexOf("play.song") >= 0);
  TEST_ASSERT_TRUE(m.find("\"files\":{\"folders\":[\"/songs\"],\"largest\":16384}") != std::string::npos);
  TEST_ASSERT_TRUE_MESSAGE(m.find(want) != std::string::npos, want);
  TEST_ASSERT_EQUAL_INT(SLOT_FIRST, instruments::COUNT);
}

// Its stage: a part a channel, each by its program and its level, on pinned numbers in a row
void test_the_stage_is_a_part_a_channel() {
  TEST_ASSERT_NULL_MESSAGE(table.stageProblem(), table.stageProblem());
  const mc::StageDecl& s = *PROTOCELL.stage;
  TEST_ASSERT_EQUAL_UINT8(16, s.partCount);
  TEST_ASSERT_EQUAL_UINT8(PARTS, s.atOnce);
  for (int ch = 1; ch <= 16; ++ch) {
    const mc::StagePartDecl& p = s.parts[ch - 1];
    TEST_ASSERT_EQUAL_UINT8(ch, p.channel);
    TEST_ASSERT_EQUAL_INT(ch == 1 ? N_INSTRUMENT : N_PROGRAM + ch - 1, table.at(static_cast<uint16_t>(table.indexOf(p.program))).nrpn);
    TEST_ASSERT_EQUAL_INT(N_LEVEL + ch - 1, table.at(static_cast<uint16_t>(table.indexOf(p.level))).nrpn);
    const mc::Control& before = table.at(static_cast<uint16_t>(table.indexOf(p.processor)));
    TEST_ASSERT_EQUAL_INT(N_PROCESSOR + ch - 1, before.nrpn);
    TEST_ASSERT_EQUAL_UINT8(PROCESSES, before.optionCount);
    TEST_ASSERT_EQUAL_FLOAT(PROCESS_OFF, before.def);
    TEST_ASSERT_EQUAL_UINT8(3, p.processingCount);
    TEST_ASSERT_EQUAL_INT(N_PATTERN + ch - 1, table.at(static_cast<uint16_t>(table.indexOf(p.processing[0]))).nrpn);
    const mc::Control &run = table.at(static_cast<uint16_t>(table.indexOf(p.processing[1]))), &transpose = table.at(static_cast<uint16_t>(table.indexOf(p.processing[2])));
    TEST_ASSERT_EQUAL_INT(N_RUN + ch - 1, run.nrpn);
    TEST_ASSERT_EQUAL_INT(N_TRANSPOSE + ch - 1, transpose.nrpn);
    TEST_ASSERT_EQUAL_FLOAT(RUN_TRIGGER, run.def);
    TEST_ASSERT_EQUAL_FLOAT(TRANSPOSE_BEAT, transpose.def);
    TEST_ASSERT_EQUAL_INT(ch == 1 ? -1 : AS_CHANNEL_1, p.none);
  }
}

// A channel's level is its own: heard on whichever engine it has, kept while it has none
void test_the_clock_check_wants_every_tick_a_block_ahead() {
  checks::Clock c;
  TEST_ASSERT_TRUE(checks::clock(c, 48000, 64).verdict == checks::Verdict::Fail);
  c.bpm = 137, c.seconds = 10, c.ticks = 548, c.least = 190;
  TEST_ASSERT_TRUE(checks::clock(c, 48000, 64).verdict == checks::Verdict::Pass);
  c.least = 63;
  TEST_ASSERT_TRUE(checks::clock(c, 48000, 64).verdict == checks::Verdict::Fail);
  c.least = 190, c.ticks = 540;
  TEST_ASSERT_TRUE(checks::clock(c, 48000, 64).verdict == checks::Verdict::Fail);
  c.ticks = 548, c.late = 1;
  TEST_ASSERT_TRUE(checks::clock(c, 48000, 64).verdict == checks::Verdict::Fail);
}

void test_the_plan_check_wants_room_for_every_part() {
  checks::Plan p;
  TEST_ASSERT_TRUE(checks::plan(p, 4).verdict == checks::Verdict::Fail);
  p.windowUs = 42000, p.notes = 47;
  p.writeUs = 20000, p.anewUs = 180000, p.swapUs = 30000;
  p.window(6000, false), p.window(3000, false), p.window(24000, true);
  TEST_ASSERT_EQUAL(0, p.worstAt);
  // (three parts' windows, and one whose keys change: 3 * 6 + 24)
  const checks::Result r = checks::plan(p, 4);
  TEST_ASSERT_TRUE(r.verdict == checks::Verdict::Pass);
  TEST_ASSERT_NOT_NULL(strstr(r.detail, "a window in 11.0 ms, 6.0 at worst (window 0), new keys 24.0: 4 parts in 42.0 of 42.0 ms"));
  TEST_ASSERT_NOT_NULL(strstr(r.detail, "a step of 32 full ones changed in 200 ms (written in 20), put in its place in 30.0"));
  p.anewUs = 990000;
  TEST_ASSERT_TRUE(checks::plan(p, 4).verdict == checks::Verdict::Fail);
  p.anewUs = 180000, p.swapUs = 43000;
  TEST_ASSERT_TRUE(checks::plan(p, 4).verdict == checks::Verdict::Fail);
  p.swapUs = 30000;
  p.window(6001, false);
  TEST_ASSERT_EQUAL(3, p.worstAt);
  TEST_ASSERT_TRUE(checks::plan(p, 4).verdict == checks::Verdict::Fail);
  snprintf(p.error, sizeof(p.error), "no room");
  TEST_ASSERT_EQUAL_STRING("no room", checks::plan(p, 4).detail);
}

void test_a_level_goes_with_its_channel() {
  Channels c;
  TEST_ASSERT_EQUAL_FLOAT(1, c.gainOf(0));
  c.setLevel(3, 0.5f);
  for (int part = 0; part < PARTS; ++part) TEST_ASSERT_EQUAL_FLOAT(1, c.gainOf(part));  // (channel 3 plays channel 1's)
  TEST_ASSERT_TRUE(c.set(3, 2));
  TEST_ASSERT_EQUAL_FLOAT(0.25f, c.gainOf(c.partOf(3)));
  TEST_ASSERT_TRUE(c.set(3, AS_CHANNEL_1));
  TEST_ASSERT_TRUE(c.set(5, 1));  // (its engine is another's now, at that one's level)
  TEST_ASSERT_EQUAL_FLOAT(1, c.gainOf(c.partOf(5)));
  TEST_ASSERT_TRUE(c.set(3, 4));
  TEST_ASSERT_EQUAL_FLOAT(0.25f, c.gainOf(c.partOf(3)));
  c.setLevel(1, 0);
  TEST_ASSERT_EQUAL_FLOAT(0, c.gainOf(0));
}

// What a channel's sequencer starts from can be played, and has nothing on its steps
void test_the_empty_sequencer() {
  auto p = std::make_unique<mc::cells::Processor>();
  TEST_ASSERT_TRUE_MESSAGE(p->begin(protocell::instruments::EMPTY_SEQUENCER, sizeof(protocell::instruments::EMPTY_SEQUENCER)), p->error().c_str());
  p->follow(mc::cells::Processor::Run::Transport, mc::cells::Processor::Transpose::Off);
  int notes = 0;
  const auto put = [&](const mc::MidiMsg&, double) { ++notes; };
  for (uint32_t n = 0; n < 192; ++n) {
    p->tick(n, n * 1000.0, 1000);
    p->play((n + 1) * 1000.0, put);
    while (p->asked()) p->take();
    while (p->ahead() < 3 * mc::cells::live::WINDOW) p->lay();
  }
  TEST_ASSERT_EQUAL_INT(0, notes);
  TEST_ASSERT_TRUE(p->error().empty());
}

// And so does what its notes pass first
void test_a_processor_goes_with_its_channel() {
  Channels c;
  c.setProcessor(3, PROCESS_SEQUENCER);
  for (int part = 0; part < PARTS; ++part) TEST_ASSERT_EQUAL_UINT16(0, c.processorOf(part));  // (channel 3 plays channel 1's, as that plays)
  TEST_ASSERT_TRUE(c.set(3, 2));
  TEST_ASSERT_EQUAL_UINT16(PROCESSOR_OF + 3, c.processorOf(c.partOf(3)));  // (its own piece, whichever engine it has)
  c.setPattern(3, 16);
  TEST_ASSERT_EQUAL_UINT16(PATTERN_OF + 16, c.processorOf(c.partOf(3)));  // (one of the bank's in its place)
  TEST_ASSERT_TRUE(c.set(3, AS_CHANNEL_1));
  TEST_ASSERT_TRUE(c.set(5, 1));
  TEST_ASSERT_EQUAL_UINT16(0, c.processorOf(c.partOf(5)));
  TEST_ASSERT_EQUAL_UINT8(PROCESS_SEQUENCER, c.processor(3));
  c.setRun(3, RUN_GATE), c.setTranspose(3, TRANSPOSE_LOOP);
  TEST_ASSERT_EQUAL_UINT8(RUN_GATE, c.run(3));
  TEST_ASSERT_EQUAL_UINT8(TRANSPOSE_LOOP, c.transpose(3));
  TEST_ASSERT_EQUAL_UINT8(RUN_TRIGGER, c.run(1));
}

// A whole play has the engines for as long as it is chosen, and the channels their own again after it
void test_a_whole_play_has_the_engines() {
  Channels c;
  TEST_ASSERT_TRUE(c.set(3, 2));
  c.setProcessor(3, PROCESS_SEQUENCER);
  c.setLevel(5, 0.5f);
  c.plays({5, 10, 0, 0}, {0.8f, 1, 0, 0}, 5000);
  TEST_ASSERT_TRUE(c.playing());
  TEST_ASSERT_EQUAL_INT(0, c.partOf(5));
  TEST_ASSERT_EQUAL_INT(1, c.partOf(10));
  TEST_ASSERT_EQUAL_INT(0, c.partOf(3));  // (a channel the play has nothing on plays its first part)
  TEST_ASSERT_EQUAL_INT(5000, c.programOf(0));
  TEST_ASSERT_EQUAL_INT(5001, c.programOf(1));
  TEST_ASSERT_EQUAL_INT(-1, c.programOf(2));
  TEST_ASSERT_EQUAL_FLOAT(0.2f, c.gainOf(0));  // (its level in the play, and its channel's)
  for (int p = 0; p < PARTS; ++p) TEST_ASSERT_EQUAL_UINT16(0, c.processorOf(p));
  TEST_ASSERT_TRUE(c.set(4, 1));  // (chosen meanwhile, heard once it ends)
  c.ends();
  TEST_ASSERT_EQUAL_INT(2, c.programOf(c.partOf(3)));
  TEST_ASSERT_EQUAL_INT(1, c.programOf(c.partOf(4)));
  TEST_ASSERT_EQUAL_UINT16(PROCESSOR_OF + 3, c.processorOf(c.partOf(3)));
  TEST_ASSERT_EQUAL_FLOAT(1, c.gainOf(0));
}

// Every instrument it carries is played by the cells library as it is, is a program of the cells engine's bank, and has
// no more knobs than the controls reach
void test_the_instruments_are_the_engines_programs() {
  const mc::EngineDecl* cells = table.engineByBank(BANK_INSTRUMENTS);
  TEST_ASSERT_NOT_NULL(cells);
  TEST_ASSERT_EQUAL_STRING("cells", cells->id);
  TEST_ASSERT_EQUAL_UINT8(instruments::COUNT, cells->factoryCount);
  for (int k = 0; k < instruments::COUNT; ++k) {
    mc::cells::Instrument in;
    TEST_ASSERT_TRUE_MESSAGE(in.begin(instruments::BYTECODE[k].data, instruments::BYTECODE[k].size, 48000), in.why().c_str());
    TEST_ASSERT_TRUE(in.knobs() <= KNOBS);
    mc::cells::Instrument::Key key;
    TEST_ASSERT_TRUE(in.press(in.kit() ? in.kitNote(0) : 60, 1, &key));
  }
}

void test_the_knobs_are_eight_controls_in_a_row() {
  for (uint8_t k = 0; k < KNOBS; ++k) {
    const int i = table.indexOfNrpn(static_cast<uint16_t>(N_KNOB + k));
    TEST_ASSERT_TRUE(i >= 0);
    TEST_ASSERT_EQUAL_UINT8(CC_KNOB + k, table.at(static_cast<uint16_t>(i)).cc);
    TEST_ASSERT_EQUAL_UINT8(CELLS, table.at(static_cast<uint16_t>(i)).scope);
  }
}

void test_identity_is_model_7() { TEST_ASSERT_EQUAL_UINT8(0x07, PROTOCELL.identityModel); }

// ---- the output stage

namespace {

// `seconds` of a sine at `amplitude` on both sides (as the stage pans a voice in the middle: .707 each)
struct Played {
  std::vector<int16_t> left, right;
  int peak(size_t from = 0) const {
    int p = 0;
    for (size_t k = from; k < left.size(); ++k) p = std::max(p, std::abs(static_cast<int>(left[k])));
    return p;
  }
};
Played play(Output& o, float amplitude, float seconds, float hz = 440) {
  Played p;
  float in[64];
  int16_t out[128];
  const size_t frames = static_cast<size_t>(seconds * 48000);
  for (size_t at = 0; at < frames; at += 64) {
    for (size_t k = 0; k < 64; ++k) in[k] = 0.70710678f * amplitude * std::sin(6.2831853f * hz * static_cast<float>(at + k) / 48000.0f);
    o.run(in, in, out, 64);
    for (size_t k = 0; k < 64; ++k) p.left.push_back(out[2 * k]), p.right.push_back(out[2 * k + 1]);
  }
  return p;
}

}  // namespace

// 7.96 dBV into the amplifier's speaker at any gain, never past full scale
void test_ceiling_follows_the_gain() {
  TEST_ASSERT_EQUAL_FLOAT(1.0f, ceilingFor(GAIN_3DB));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.697f, ceilingFor(GAIN_9DB));   // -3.14 dB
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.493f, ceilingFor(GAIN_12DB));  // -6.14 dB
}

void test_a_voice_keeps_its_level_and_both_slots_carry_it() {
  Output o;
  o.begin(48000);
  o.setVolume(1);
  const Played p = play(o, 0.25f, 0.5f);
  TEST_ASSERT_INT_WITHIN(60, 8192, p.peak(12000));
  for (size_t k = 0; k < p.left.size(); ++k) TEST_ASSERT_EQUAL_INT16(p.left[k], p.right[k]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, o.takeReduction());  // the limiter kept out of it
}

void test_no_sample_passes_the_ceiling() {
  for (Gain g : {GAIN_3DB, GAIN_9DB, GAIN_12DB}) {
    Output o;
    o.begin(48000);
    o.setVolume(1);
    o.setCeiling(ceilingFor(g));
    const int top = static_cast<int>(std::lrintf(ceilingFor(g) * 32767));
    const Played p = play(o, 4.0f, 0.5f);  // sixteen loud voices at once
    TEST_ASSERT_LESS_OR_EQUAL_INT(top, p.peak());
    TEST_ASSERT_GREATER_THAN_INT(top * 95 / 100, p.peak(12000));  // and near it, not crushed
    TEST_ASSERT_TRUE(o.takeReduction() < 0.3f);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, o.takeReduction());  // taken: starts over
  }
}

void test_the_limiter_lets_go() {
  Output o;
  o.begin(48000);
  o.setVolume(1);
  o.setCeiling(0.5f);
  play(o, 4.0f, 0.2f);
  const Played p = play(o, 0.25f, 1.0f);
  TEST_ASSERT_INT_WITHIN(60, 8192, p.peak(40000));
}

// From silence to the volume and between volumes without a step bigger than the wave's own
void test_volume_glides() {
  Output o;
  o.begin(48000);
  o.setVolume(1);
  Played p = play(o, 0.5f, 0.1f, 50);
  o.setVolume(0);
  const Played q = play(o, 0.5f, 0.2f, 50);
  p.left.insert(p.left.end(), q.left.begin(), q.left.end());
  int step = 0;
  for (size_t k = 1; k < p.left.size(); ++k) step = std::max(step, std::abs(p.left[k] - p.left[k - 1]));
  TEST_ASSERT_LESS_THAN_INT(200, step);
  TEST_ASSERT_LESS_THAN_INT(2, std::abs(static_cast<int>(p.left.back())));
}

// ---- the checks' verdicts

using checks::Verdict;

void test_amp_verdicts() {
  TEST_ASSERT_TRUE(checks::amp(0).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(checks::amp(1200).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(checks::amp(2400).verdict == Verdict::Pass);
}

void test_loop_verdicts() {
  checks::Loop l;
  l.sent = 64;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Fail);
  TEST_ASSERT_NOT_NULL(strstr(checks::loop(l).detail, "jumper"));
  l.back = 64, l.sumUs = 64 * 1050, l.worstUs = 1200;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Pass);
  TEST_ASSERT_NOT_NULL(strstr(checks::loop(l).detail, "1050 us"));
  l.worstUs = 5000;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Fail);
  l.worstUs = 1200, l.back = 63;
  TEST_ASSERT_TRUE(checks::loop(l).verdict == Verdict::Fail);
}

void test_touch_verdicts() {
  checks::Pad p[board::PAD_COUNT];
  TEST_ASSERT_TRUE(checks::touch(p, board::PAD_COUNT).verdict == Verdict::Fail);
  for (checks::Pad& pad : p) pad = {30000, 60, 30050};
  TEST_ASSERT_TRUE(checks::touch(p, board::PAD_COUNT).verdict == Verdict::Yours);
  for (checks::Pad& pad : p) pad.peak = 33000;
  TEST_ASSERT_TRUE(checks::touch(p, board::PAD_COUNT).verdict == Verdict::Pass);
  TEST_ASSERT_EQUAL_UINT32(10, p[0].risePercent());
  p[0] = {30000, 2000, 33000};  // noisy: a rise it makes on its own isn't a touch
  TEST_ASSERT_FALSE(p[0].touched());
}

void test_steady_verdicts() {
  checks::Steady s;
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Fail);
  s = {45000, 1333, 90, 200, 0, 0, 0, 0, 60000000, true};
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Pass);
  s.underruns = 1;
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Fail);
  s.underruns = 0, s.spanUs = 60500000;  // a clock 0.8 % slow
  TEST_ASSERT_TRUE(checks::steady(s, 48000, 64).verdict == Verdict::Fail);
}

static void test_ways_verdicts() {
  using namespace protocell::checks;
  Wander w;
  for (const float v : {99.f, 101.f, 99.f, 101.f, 101.f}) w.add(v);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 100.2f, static_cast<float>(w.mean()));
  TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.0933f, static_cast<float>(w.percent()));
  TEST_ASSERT_EQUAL_UINT32(4, w.fresh());
  const auto pin = [](float middle, float swing) {
    Wander p;
    for (int i = 0; i < 100; ++i) p.add(middle + (i % 2 ? swing : -swing));
    return p;
  };
  const Wander quiet[] = {pin(3000, 2), pin(3000, 0)}, noisy[] = {pin(3000, 12), pin(3000, 0)}, dead[] = {pin(3000, 2), pin(0, 0)}, full[] = {pin(3000, 2), pin(4194303, 0)};
  TEST_ASSERT_TRUE(ways(3900, quiet, 2).verdict == Verdict::Pass);
  TEST_ASSERT_TRUE(ways(4100, quiet, 2).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(ways(3900, noisy, 2).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(ways(3900, dead, 2).verdict == Verdict::Fail);
  TEST_ASSERT_TRUE(ways(3900, full, 2).verdict == Verdict::Fail);
}
void test_memory_verdicts() {
  TEST_ASSERT_TRUE(checks::memory(4 << 20, (2 << 20) - 2048, board::FLASH_BYTES, board::PSRAM_BYTES).verdict == Verdict::Pass);
  TEST_ASSERT_TRUE(checks::memory(4 << 20, 0, board::FLASH_BYTES, board::PSRAM_BYTES).verdict == Verdict::Fail);
}

// ---- the free pins

namespace {
struct Finger {
  mc::sig::Contact signal;
  mc::sig::Approach approach;
  protocell::pins::Player player;
  protocell::pins::Setup set;
  std::vector<mc::MidiMsg> sent;
  uint32_t t = 0;
  uint32_t seed = 1;
  // `raw` counts for `ms`, wandering by `spread` as the board's did; a wire's touch, that charge time and resistance miss
  void hold(float raw, uint32_t ms, float spread) {
    for (uint32_t i = 0; i < ms; i += 4, t += 4) {
      seed = seed * 1664525u + 1013904223u;
      const float v = raw + spread * (static_cast<float>(seed >> 16) / 65535 - 0.5f);
      const float z[mc::sig::WAYS] = {mc::sig::logOf(v), 0, mc::sig::logOf(mc::sig::MOST_OHMS)};
      const uint8_t e = signal.update(z, 0.004f);
      const float zone = approach.update(z[0], signal.open(), signal.touched(), false, 0.8f, 0.004f);
      player.update(signal, protocell::pins::handBy(signal, zone, false, 0.8f), e, set, t, [&](const mc::MidiMsg& m) { sent.push_back(m); });
    }
  }
};
}  // namespace

// Every pin of both runs on the board (runs/), unlearned: at rest it plays nothing, touched one note as strong as the touch
void test_every_touch_of_the_boards_runs_is_a_note() {
  static constexpr struct { float rest, wander, touched; } RUNS[] = {
      {14433, 8, 16191},  {14560, 10, 73499}, {14160, 14, 154895}, {15204, 8, 169133},  {15938, 8, 126977},  {16472, 16, 140606}, {16310, 16, 144574},
      {14432, 8, 94464},  {14556, 8, 69812},  {14161, 11, 87503},  {15209, 14, 113356}, {15943, 16, 106863}, {16495, 9, 27148},   {16315, 12, 18279}};
  for (const auto& r : RUNS) {
    Finger f;
    f.signal.begin({});
    f.set.plays = PLAYS_NOTE, f.set.number = 64;
    f.hold(r.rest, 5000, r.wander);
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(f.sent.size()));
    f.hold(r.touched, 200, r.wander);
    TEST_ASSERT_TRUE(!f.sent.empty() && f.sent[0].isNoteOn());
    TEST_ASSERT_EQUAL_UINT8(64, f.sent[0].data1);
    if (r.touched > 5 * r.rest) TEST_ASSERT_TRUE(f.sent[0].data2 > 110);
    if (r.touched < 1.2f * r.rest) TEST_ASSERT_TRUE(f.sent[0].data2 >= 24 && f.sent[0].data2 < 50);
    f.hold(r.rest, 200, r.wander);
    int on = 0, off = 0;
    for (const mc::MidiMsg& m : f.sent) on += m.isNoteOn(), off += m.isNoteOff();
    TEST_ASSERT_EQUAL_INT(1, on);
    TEST_ASSERT_EQUAL_INT(1, off);
    TEST_ASSERT_TRUE(f.sent.back().isNoteOff());
  }
}

// A hand over a pin says how near it is, as a key's pressure while no note is held, and takes it back: with the note, or
// as it leaves; one leaving its note says nothing
void test_a_hand_near_a_pin() {
  Finger f;
  f.signal.begin({});
  f.set.plays = PLAYS_NOTE, f.set.number = 64;
  f.hold(14500, 2000, 8), f.hold(60000, 200, 8), f.hold(14500, 1000, 8);
  TEST_ASSERT_TRUE(f.sent.back().isNoteOff());
  f.sent.clear();
  for (int k = 0; k < 200; ++k) f.hold(14500 + 15.0f * static_cast<float>(k), 4, 8);
  TEST_ASSERT_TRUE(f.sent.size() > 5);
  for (const mc::MidiMsg& m : f.sent) TEST_ASSERT_TRUE(m.type() == 0xA0 && m.data1 == 64 && m.data2 > 0);
  TEST_ASSERT_TRUE(f.sent.back().data2 > f.sent.front().data2 + 20);
  f.sent.clear();
  f.hold(60000, 40, 8);
  TEST_ASSERT_TRUE(f.sent[0].type() == 0xA0 && f.sent[0].data2 == 0 && f.sent[1].isNoteOn());
  f.hold(14500, 1000, 8), f.sent.clear();
  for (int k = 0; k < 200; ++k) f.hold(14500 + 15.0f * static_cast<float>(k), 4, 8);
  f.hold(14500, 200, 8);
  TEST_ASSERT_TRUE(f.sent.back().type() == 0xA0 && f.sent.back().data2 == 0);
}

// Before nautilus the pins are strikes on its channel; their gestures lift its knobs, and all of it ends where they go
// back to being notes
void test_the_pins_strike_an_instrument() {
  protocell::Hands h;
  std::vector<mc::MidiMsg> sent;
  float lifted[KNOBS] = {};
  uint32_t t = 0;
  const auto play = [&](const mc::MidiMsg& m) { sent.push_back(m); };
  const auto lift = [&](uint8_t ch, int k, float v) { lifted[k] = v, TEST_ASSERT_EQUAL_UINT8(3, ch); };
  const auto run = [&](uint8_t ch, int ms) {
    for (int k = 0; k < ms; ++k) h.run(ch, ++t, play, lift);
  };
  TEST_ASSERT_FALSE(h.take(0, mc::MidiMsg::noteOn(1, 60, 100), t, play));
  run(3, 1);
  TEST_ASSERT_TRUE(h.take(0, mc::MidiMsg::noteOn(1, 60, 100), t, play));  // (pin 7, whatever note it has)
  TEST_ASSERT_TRUE(sent.back().isNoteOn() && sent.back().channel() == 3 && sent.back().data1 == 50);
  TEST_ASSERT_TRUE(h.take(0, mc::MidiMsg{0, 0xA0, 60, 127}, t, play));
  TEST_ASSERT_TRUE(h.take(4, mc::MidiMsg{0, 0xA0, 69, 64}, t, play));
  run(3, 2);
  TEST_ASSERT_EQUAL_FLOAT(1, lifted[0]);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.5f, lifted[3]);
  sent.clear();
  run(0, 1);
  TEST_ASSERT_EQUAL_FLOAT(0, lifted[0] + lifted[3]);
  int off = 0;
  for (const mc::MidiMsg& m : sent) off += m.isNoteOff() && m.data1 == 50, TEST_ASSERT_EQUAL_UINT8(3, m.channel());
  TEST_ASSERT_EQUAL_INT(1, off);
  TEST_ASSERT_FALSE(h.take(0, mc::MidiMsg::noteOff(1, 60), t, play));
  TEST_ASSERT_EQUAL_STRING("nautilus", instruments::NAMES[NAUTILUS]);
}

// Another scale lets go what is held, and the next strike is on it; the controls name the library's scales in its order
void test_the_pins_strike_another_scale() {
  protocell::Hands h;
  std::vector<mc::MidiMsg> sent;
  const auto play = [&](const mc::MidiMsg& m) { sent.push_back(m); };
  const auto lift = [](uint8_t, int, float) {};
  TEST_ASSERT_EQUAL_INT(mc::keys::MODE_COUNT, SCALES);
  for (int s = 0; s < SCALES; ++s) TEST_ASSERT_EQUAL_STRING(mc::keys::MODES[s].name, STRIKE_SCALES[s]);
  TEST_ASSERT_TRUE(fromD(ROOT_D) == 0 && fromD(9) == -5 && fromD(0) == -2 && fromD(8) == 6);
  TEST_ASSERT_TRUE(rootNamed("f#") == 6 && rootNamed("D") == 2 && rootNamed("H") == -1 && rootNamed("root") == -1);
  h.run(1, 1, play, lift);
  h.take(2, mc::MidiMsg::noteOn(1, 60, 100), 1, play);
  TEST_ASSERT_EQUAL_UINT8(53, sent.back().data1);
  sent.clear();
  h.scale(mc::keys::MODES[0].scale(), play, lift);  // the one it has
  TEST_ASSERT_TRUE(sent.empty() && h.strikes.holds(2));
  h.scale(mc::keys::MODES[2].scale(fromD(9)), play, lift);
  TEST_ASSERT_FALSE(h.strikes.holds(2));
  int off = 0;
  for (const mc::MidiMsg& m : sent) off += m.isNoteOff() && m.data1 == 53;
  TEST_ASSERT_EQUAL_INT(1, off);
  h.take(2, mc::MidiMsg::noteOff(1, 60), 2, play);
  h.take(2, mc::MidiMsg::noteOn(1, 60, 100), 3, play);
  TEST_ASSERT_EQUAL_UINT8(49, sent.back().data1);  // A lydian's third
}

void test_a_pin_as_a_controller_and_changed_while_held() {
  Finger f;
  f.signal.begin({});
  f.set.plays = PLAYS_CC, f.set.number = CC_KNOB;
  f.hold(16000, 1000, 16);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(f.sent.size()));
  f.hold(16000 * 7, 100, 16);
  TEST_ASSERT_TRUE(f.sent.back().isCc() && f.sent.back().data1 == CC_KNOB && f.sent.back().data2 == 127);
  f.hold(16000, 100, 16);
  TEST_ASSERT_EQUAL_UINT8(0, f.sent.back().data2);
  // a note whose number is changed under the finger ends as it began
  f.set.plays = PLAYS_NOTE, f.set.number = 60;
  f.hold(16000 * 7, 100, 0);
  f.set.number = 62;
  f.hold(16000 * 7, 20, 0);
  TEST_ASSERT_TRUE(f.sent.back().isNoteOff() && f.sent.back().data1 == 60);
}

// Four instruments at once: channel 1's, and three more channels' own; the others play channel 1's
void test_channels_have_programs_of_their_own() {
  Channels c;
  TEST_ASSERT_TRUE(c.set(1, 5) && c.set(10, DRUM_PROGRAM) && c.set(3, 8));
  TEST_ASSERT_EQUAL_INT(0, c.partOf(1));
  TEST_ASSERT_EQUAL_INT(0, c.partOf(2));
  TEST_ASSERT_TRUE(c.partOf(10) > 0 && c.partOf(3) > 0 && c.partOf(3) != c.partOf(10));
  TEST_ASSERT_EQUAL_INT(DRUM_PROGRAM, c.programOf(c.partOf(10)));
  TEST_ASSERT_EQUAL_INT(-1, c.programOf(3));
  TEST_ASSERT_TRUE(c.set(4, 1));
  TEST_ASSERT_FALSE(c.set(5, 1));  // the fifth: refused, and it goes on playing channel 1's
  TEST_ASSERT_EQUAL_INT(0, c.partOf(5));
  TEST_ASSERT_EQUAL_UINT8(AS_CHANNEL_1, c.program(5));
  const int three = c.partOf(3);
  TEST_ASSERT_TRUE(c.set(3, 9));  // another program: the same engine
  TEST_ASSERT_EQUAL_INT(three, c.partOf(3));
  TEST_ASSERT_TRUE(c.set(3, AS_CHANNEL_1) && c.set(5, 1));
  TEST_ASSERT_EQUAL_INT(three, c.partOf(5));
  TEST_ASSERT_EQUAL_INT(5, c.channelOf(three));
  TEST_ASSERT_FALSE(c.set(1, AS_CHANNEL_1));
}

void test_each_channel_has_its_control() {
  for (int ch = 2; ch <= 16; ++ch) {
    const int at = table.indexOfNrpn(static_cast<uint16_t>(N_PROGRAM + ch - 1));
    TEST_ASSERT_TRUE(at >= 0);
    const mc::Control& c = table.at(static_cast<uint16_t>(at));
    TEST_ASSERT_EQUAL_STRING(("ch" + std::to_string(ch) + ".program").c_str(), c.id);
    TEST_ASSERT_EQUAL_FLOAT(ch == DRUM_CHANNEL ? DRUM_PROGRAM : AS_CHANNEL_1, c.def);
    for (int p = 0; p <= AS_CHANNEL_1; ++p) TEST_ASSERT_EQUAL_FLOAT(p, mc::fromWire(c, mc::toWire(c, static_cast<float>(p))));
  }
  TEST_ASSERT_EQUAL_STRING("ensemble_kit", instruments::NAMES[DRUM_PROGRAM]);
  for (int i = 0; i < board::PAD_COUNT; ++i) {
    const int at = table.indexOfNrpn(static_cast<uint16_t>(N_PIN_CHANNEL + i));
    TEST_ASSERT_TRUE(at >= 0);
    TEST_ASSERT_EQUAL_STRING(("pin" + std::to_string(board::PADS[i]) + ".channel").c_str(), table.at(static_cast<uint16_t>(at)).id);
  }
}

// To a computer: on its channel, the pressure as asked for, and no note left hanging by a setting changed under a finger
void test_the_pins_as_a_computers_controller() {
  protocell::pins::Controller c;
  std::vector<mc::MidiMsg> out;
  const auto send = [&](const mc::MidiMsg& m) { out.push_back(m); };
  const mc::MidiMsg press{0, 0xA0, 60, 80}, firmer{0, 0xA0, 64, 100}, lighter{0, 0xA0, 64, 20};
  c.take(0, mc::MidiMsg::noteOn(1, 60, 90), true, 3, PRESSURE_KEY, send);
  c.take(0, press, true, 3, PRESSURE_KEY, send);
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(out.size()));
  TEST_ASSERT_EQUAL_HEX8(0x92, out[0].status);
  TEST_ASSERT_TRUE(out[1].status == 0xA2 && out[1].data1 == 60 && out[1].data2 == 80);
  c.take(0, press, true, 3, PRESSURE_OFF, send);
  TEST_ASSERT_EQUAL_INT(2, static_cast<int>(out.size()));
  // one pressure for the channel, the firmest key's
  c.take(1, mc::MidiMsg::noteOn(1, 64, 90), true, 3, PRESSURE_CHANNEL, send);
  c.take(0, press, true, 3, PRESSURE_CHANNEL, send);
  c.take(1, firmer, true, 3, PRESSURE_CHANNEL, send);
  TEST_ASSERT_TRUE(out.back().status == 0xD2 && out.back().data1 == 100);
  c.take(1, lighter, true, 3, PRESSURE_CHANNEL, send);
  TEST_ASSERT_EQUAL_UINT8(80, out.back().data1);
  // the channel changed, then the computer left out: both notes end where they began, and none starts
  c.take(0, mc::MidiMsg::noteOff(1, 60), true, 5, PRESSURE_KEY, send);
  TEST_ASSERT_TRUE(out.back().isNoteOff() && out.back().channel() == 3 && out.back().data1 == 60);
  c.take(1, mc::MidiMsg::noteOff(1, 64), false, 5, PRESSURE_KEY, send);
  TEST_ASSERT_TRUE(out.back().isNoteOff() && out.back().channel() == 3 && out.back().data1 == 64);
  const size_t sent = out.size();
  c.take(1, mc::MidiMsg::noteOn(1, 64, 90), false, 5, PRESSURE_KEY, send);
  c.take(1, mc::MidiMsg::noteOff(1, 64), true, 5, PRESSURE_KEY, send);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(sent), static_cast<int>(out.size()));
}

// On each kit it carries, every pin as it comes sounds a drum, and together they reach them all
void test_every_pin_plays_a_drum_of_a_kit() {
  int kits = 0;
  for (int k = 0; k < instruments::COUNT; ++k) {
    mc::cells::Instrument in;
    TEST_ASSERT_TRUE(in.begin(instruments::BYTECODE[k].data, instruments::BYTECODE[k].size, 48000));
    if (!in.kit()) continue;
    ++kits;
    uint8_t notes[mc::cells::Instrument::VOICES];
    for (int v = 0; v < in.voices(); ++v) notes[v] = static_cast<uint8_t>(in.kitNote(v));
    int reached = 0;
    for (int i = 0; i < board::PAD_COUNT; ++i) {
      const int at = table.indexOfNrpn(static_cast<uint16_t>(N_DRUM + i));
      const int note = protocell::pins::drumNote(static_cast<int>(table.at(static_cast<uint16_t>(at)).def), notes, in.voices());
      mc::cells::Instrument::Key key;
      TEST_ASSERT_TRUE(note >= 0 && in.press(note, 1, &key));
      reached += i < in.voices() && note == notes[i];
    }
    TEST_ASSERT_EQUAL_INT(in.voices(), reached);
  }
  TEST_ASSERT_EQUAL_INT(3, kits);
  TEST_ASSERT_EQUAL_INT(-1, protocell::pins::drumNote(1, nullptr, 0));
}

void test_the_pins_controls_come_three_a_pin() {
  for (uint8_t i = 0; i < board::PAD_COUNT; ++i) {
    const std::string pin = "pin" + std::to_string(board::PADS[i]);
    const char* const IDS[3] = {".plays", ".number", ".way"};
    for (int k = 0; k < 3; ++k) {
      const int at = table.indexOfNrpn(static_cast<uint16_t>(N_PIN + 3 * i + k));
      TEST_ASSERT_TRUE(at >= 0);
      TEST_ASSERT_EQUAL_STRING((pin + IDS[k]).c_str(), table.at(static_cast<uint16_t>(at)).id);
    }
  }
  for (uint8_t i = 0; i < board::PAD_COUNT; ++i) {
    const int at = table.indexOfNrpn(static_cast<uint16_t>(N_DRUM + i));
    TEST_ASSERT_TRUE(at >= 0);
    TEST_ASSERT_EQUAL_STRING(("pin" + std::to_string(board::PADS[i]) + ".drum").c_str(), table.at(static_cast<uint16_t>(at)).id);
  }
  TEST_ASSERT_EQUAL_INT(mc::sig::WAYS, WAY_AUTO);  // (after the three)
  TEST_ASSERT_EQUAL_INT(WAY_AUTO + 1, static_cast<int>(sizeof(PIN_WAYS) / sizeof(PIN_WAYS[0])));
}

// A pin's pressure routed to a knob: silent until it is pressed, up as it is, and back where it was when let go
void test_a_pins_pressure_moves_a_knob_too() {
  struct Heard : mc::route::Sink {
    std::vector<mc::MidiMsg> sent;
    void setControl(uint16_t, float) override {}
    void stepControl(uint16_t, int) override {}
    void modulate(uint16_t, float) override {}
    void midi(const mc::MidiMsg& m) override { sent.push_back(m); }
  } heard;
  mc::route::RouteTable routes(INPUTS, INPUT_COUNT, nullptr, 0);
  protocell::pins::Routed routed(routes);
  mc::sig::Contact signal;
  signal.begin({});
  protocell::pins::Setup set;
  set.plays = PLAYS_NOTE, set.number = 64;
  uint32_t t = 0;
  const auto hold = [&](float counts, uint32_t ms) {
    for (const uint32_t to = t + ms; t < to; t += 4) {
      const float z[mc::sig::WAYS] = {std::log(counts + static_cast<float>(t % 16)), 0, mc::sig::logOf(mc::sig::MOST_OHMS)};
      routed.update(2, signal, signal.update(z, 0.004f), set), routed.process(heard, t);
    }
  };
  hold(16000, 1000);
  mc::route::Route r;
  r.source = 2, r.target = mc::route::T_CC, r.number = CC_KNOB, r.channel = 3, r.lo = 0.25f, r.hi = 1;
  TEST_ASSERT_TRUE(routes.set(0, r));
  hold(16000, 200);
  TEST_ASSERT_EQUAL_INT(0, static_cast<int>(heard.sent.size()));
  hold(16000 * 7, 400);
  TEST_ASSERT_TRUE(!heard.sent.empty());
  for (const mc::MidiMsg& m : heard.sent) TEST_ASSERT_TRUE(m.isCc() && m.channel() == 3 && m.data1 == CC_KNOB && m.data2 >= 32);
  TEST_ASSERT_TRUE(heard.sent.back().data2 > 100);
  hold(16000, 400);
  TEST_ASSERT_EQUAL_UINT8(32, heard.sent.back().data2);
  TEST_ASSERT_TRUE(heard.sent.size() < 80);
  // taken off, it moves nothing more
  const size_t n = heard.sent.size();
  TEST_ASSERT_TRUE(routes.set(0, {}));
  hold(16000 * 7, 200);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(n), static_cast<int>(heard.sent.size()));
}

void test_a_pins_range_in_percent() {
  using protocell::pins::percentOf;
  using mc::sig::Way;
  mc::sig::Contact::Found f;
  f.full[0] = std::log(3.58f), f.full[2] = std::log(4.0f), f.falls = true;
  TEST_ASSERT_EQUAL_UINT16(0, percentOf(f));
  f.touches[0] = f.touches[2] = 3;
  TEST_ASSERT_EQUAL_UINT16(258, percentOf(f));  // (it is the resistance that falls)
  f.way = Way::Resistance;
  TEST_ASSERT_EQUAL_UINT16(75, percentOf(f));
}

// The first of the notes still held, over every channel
void test_the_first_note_held_has_the_led() {
  using mc::MidiMsg;
  HeldNotes h;
  TEST_ASSERT_EQUAL_INT(-1, h.first());
  h.take(MidiMsg::noteOn(1, 60, 90)), h.take(MidiMsg::noteOn(2, 64, 90)), h.take(MidiMsg::noteOn(1, 67, 90));
  TEST_ASSERT_EQUAL_INT(60, h.first());
  h.take(MidiMsg::noteOff(2, 60));  // (another channel's)
  TEST_ASSERT_EQUAL_INT(60, h.first());
  h.take(MidiMsg::noteOff(1, 60));
  TEST_ASSERT_EQUAL_INT(64, h.first());
  h.take(MidiMsg::cc(2, 123, 0));
  TEST_ASSERT_EQUAL_INT(67, h.first());
  for (uint8_t n = 0; n < 40; ++n) h.take(MidiMsg::noteOn(3, n, 90));  // (more than it holds)
  h.take(MidiMsg::noteOff(1, 67));
  TEST_ASSERT_EQUAL_INT(0, h.first());
  h.clear();
  TEST_ASSERT_EQUAL_INT(-1, h.first());
}

// Twelve colours, each as strong, an octave the same
void test_a_notes_light() {
  uint8_t c[12][3], up[3];
  for (int n = 0; n < 12; ++n) {
    ledColour(60 + n, 40, c[n]);
    TEST_ASSERT_EQUAL_UINT8(40, std::max({c[n][0], c[n][1], c[n][2]}));
    for (int m = 0; m < n; ++m) TEST_ASSERT_TRUE(std::abs(c[n][0] - c[m][0]) + std::abs(c[n][1] - c[m][1]) + std::abs(c[n][2] - c[m][2]) >= 6);
  }
  TEST_ASSERT_TRUE(c[0][0] == 40 && c[5][1] == 40 && c[9][2] == 40);  // C red, F green, A blue
  ledColour(36, 40, up);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(c[0], up, 3);
}

// Keys told by the midi task, written by the loop into the piece the channel has: the empty sequencer's bytes
void test_keys_recorded_into_a_channels_steps() {
  std::vector<uint8_t> code(instruments::EMPTY_SEQUENCER, instruments::EMPTY_SEQUENCER + sizeof(instruments::EMPTY_SEQUENCER));
  mc::cells::steps::Editor editor;
  int writes = 0, part = 2;
  const auto turn = [&](Recorder& r) {
    return r.service([&](int) { return part; }, [&](int ch, auto&& change) -> std::string {
      TEST_ASSERT_EQUAL_INT(3, ch);
      mc::cells::steps::Sequence s;
      if (!editor.read(code, s)) return editor.error();
      if (change(s)) code = editor.write(code, s), ++writes;
      return editor.error();
    });
  };
  const auto step = [&](int n) {
    mc::cells::steps::Sequence s;
    TEST_ASSERT_TRUE(editor.read(code, s));
    return s.steps[n - 1];
  };
  Recorder r;
  TEST_ASSERT_EQUAL_STRING("", turn(r).c_str());
  TEST_ASSERT_EQUAL_INT(-1, r.part());
  r.channel = 3;
  turn(r);
  TEST_ASSERT_EQUAL_INT(2, r.part());
  TEST_ASSERT_EQUAL_INT(0, writes);
  // Standing: a chord on the step chosen, in one write, then the next is
  r.step = 16;
  r.strike(60, 100, -1), r.strike(67, 100, -1), r.letGo(60, -1), r.letGo(67, -1);
  turn(r);
  TEST_ASSERT_EQUAL_INT(1, writes);
  TEST_ASSERT_EQUAL_INT(2, step(16).count);
  TEST_ASSERT_EQUAL_INT(1, r.step);
  // Playing: at the step nearest, left to the hand till that has passed; the step chosen stays
  TEST_ASSERT_EQUAL_FLOAT(5, static_cast<float>(r.strike(62, 50, 16 * 6 + 10)));
  turn(r);
  TEST_ASSERT_TRUE(step(3).has(2));
  TEST_ASSERT_EQUAL_INT(1, r.step);
  r.letGo(62, 16 * 6 + 10 + 13);
  turn(r);
  TEST_ASSERT_EQUAL_FLOAT(2, step(3).gate);
  // One step cleared, then all
  r.step = 16, r.clearStep = true;
  turn(r);
  TEST_ASSERT_TRUE(!step(16).count && step(3).count);
  r.clearAll = true;
  turn(r);
  TEST_ASSERT_FALSE(step(3).count);
  // Nothing waiting, nothing written
  const int so = writes;
  turn(r);
  TEST_ASSERT_EQUAL_INT(so, writes);
  // The channel can't be recorded for a while, a measurement say: what was struck meanwhile is dropped
  part = -1;
  turn(r);
  TEST_ASSERT_EQUAL_INT(-1, r.part());
  r.strike(60, 100, -1), r.clearAll = true;
  turn(r);
  part = 2;
  turn(r);
  turn(r);
  TEST_ASSERT_EQUAL_INT(so, writes);
  // A piece without steps ends it, and says so
  r.channel = 0;
  turn(r);
  code = {1, 2, 3};
  r.channel = 3;
  TEST_ASSERT_TRUE(turn(r).size() > 0);
  TEST_ASSERT_EQUAL_INT(0, r.channel);
  TEST_ASSERT_EQUAL_INT(-1, r.part());
}
void test_a_control_change_pressed() {
  Press p;
  const uint8_t sent[] = {0, 40, 63, 64, 127, 50, 70, 32, 31, 64, 0, 0, 127};
  const bool want[] = {0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 1};
  for (size_t k = 0; k < sizeof(sent); ++k) TEST_ASSERT_EQUAL(want[k], p(sent[k]));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound);
  RUN_TEST(test_the_manifest_says_what_it_takes);
  RUN_TEST(test_the_stage_is_a_part_a_channel);
  RUN_TEST(test_the_clock_check_wants_every_tick_a_block_ahead);
  RUN_TEST(test_the_plan_check_wants_room_for_every_part);
  RUN_TEST(test_a_level_goes_with_its_channel);
  RUN_TEST(test_a_processor_goes_with_its_channel);
  RUN_TEST(test_the_empty_sequencer);
  RUN_TEST(test_the_instruments_are_the_engines_programs);
  RUN_TEST(test_the_knobs_are_eight_controls_in_a_row);
  RUN_TEST(test_identity_is_model_7);
  RUN_TEST(test_ceiling_follows_the_gain);
  RUN_TEST(test_a_voice_keeps_its_level_and_both_slots_carry_it);
  RUN_TEST(test_no_sample_passes_the_ceiling);
  RUN_TEST(test_the_limiter_lets_go);
  RUN_TEST(test_volume_glides);
  RUN_TEST(test_amp_verdicts);
  RUN_TEST(test_loop_verdicts);
  RUN_TEST(test_touch_verdicts);
  RUN_TEST(test_steady_verdicts);
  RUN_TEST(test_ways_verdicts);
  RUN_TEST(test_memory_verdicts);
  RUN_TEST(test_every_touch_of_the_boards_runs_is_a_note);
  RUN_TEST(test_a_hand_near_a_pin);
  RUN_TEST(test_the_pins_strike_an_instrument);
  RUN_TEST(test_the_pins_strike_another_scale);
  RUN_TEST(test_a_pin_as_a_controller_and_changed_while_held);
  RUN_TEST(test_channels_have_programs_of_their_own);
  RUN_TEST(test_each_channel_has_its_control);
  RUN_TEST(test_the_pins_as_a_computers_controller);
  RUN_TEST(test_every_pin_plays_a_drum_of_a_kit);
  RUN_TEST(test_the_pins_controls_come_three_a_pin);
  RUN_TEST(test_a_pins_pressure_moves_a_knob_too);
  RUN_TEST(test_a_pins_range_in_percent);
  RUN_TEST(test_the_first_note_held_has_the_led);
  RUN_TEST(test_a_notes_light);
  RUN_TEST(test_keys_recorded_into_a_channels_steps);
  RUN_TEST(test_a_control_change_pressed);
  RUN_TEST(test_a_whole_play_has_the_engines);
  return UNITY_END();
}
