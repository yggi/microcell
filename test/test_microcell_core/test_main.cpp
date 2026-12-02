#include <unity.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <microcell/clock.h>
#include <microcell/midi.h>
#include <microcell/params.h>
#include <microcell/scales.h>

// ============================================================================
// Test Doubles (Zero Hardware Dependencies)
// ============================================================================

class MockMidiOut : public mc::MidiOut {
public:
  std::vector<std::vector<uint8_t>> packets;
  std::vector<uint8_t> bytes;

  void writeRaw(const uint8_t* data, size_t len, bool = true) override {
    packets.emplace_back(data, data + len);
    bytes.insert(bytes.end(), data, data + len);
  }
};

class MockMidiIn : public mc::MidiIn {
public:
  std::vector<mc::MidiMsg> queue;
  size_t cursor = 0;

  bool poll(mc::MidiMsg& out) override {
    if (cursor >= queue.size()) return false;
    out = queue[cursor++];
    return true;
  }
};

struct MockPrefs {
  std::map<std::string, int32_t> ints;

  bool isKey(const char* k) const { return ints.find(k) != ints.end(); }
  int32_t getInt(const char* k, int32_t def) const {
    auto it = ints.find(k);
    return (it != ints.end()) ? it->second : def;
  }
  void putInt(const char* k, int32_t v) { ints[k] = v; }
};

struct MockStorage {
  mutable MockPrefs prefs;

  template <typename Fn>
  bool readSession(Fn&& fn) const {
    fn(prefs);
    return true;
  }

  template <typename Fn>
  bool writeSession(Fn&& fn) const {
    fn(prefs);
    return true;
  }
};

struct RecordingClockListener : public mc::ClockListener {
  int starts = 0;
  int stops = 0;
  std::vector<uint32_t> ticks;

  void onClockStart() override { ++starts; }
  void onClockTick(uint32_t tick) override { ticks.push_back(tick); }
  void onClockStop() override { ++stops; }
};

// ============================================================================
// 1. MIDI Primitives & MidiStreamParser Tests
// ============================================================================

void test_midi_msg_helpers_and_out() {
  mc::MidiMsg nOn = mc::MidiMsg::noteOn(3, 60, 100);
  TEST_ASSERT_TRUE(nOn.isNoteOn());
  TEST_ASSERT_FALSE(nOn.isNoteOff());
  TEST_ASSERT_EQUAL_UINT8(3, nOn.channel());
  TEST_ASSERT_EQUAL_UINT8(3, nOn.byteLength());

  mc::MidiMsg nOffZeroVel = mc::MidiMsg::noteOn(3, 60, 0);
  TEST_ASSERT_FALSE(nOffZeroVel.isNoteOn());
  TEST_ASSERT_TRUE(nOffZeroVel.isNoteOff());

  mc::MidiMsg pc = mc::MidiMsg::programChange(10, 42);
  TEST_ASSERT_TRUE(pc.isProgramChange());
  TEST_ASSERT_EQUAL_UINT8(10, pc.channel());
  TEST_ASSERT_EQUAL_UINT8(2, pc.byteLength());

  mc::MidiMsg rt = mc::MidiMsg::realtime(0xF8);
  TEST_ASSERT_TRUE(rt.isRealtime());
  TEST_ASSERT_EQUAL_UINT8(1, rt.byteLength());

  MockMidiOut out;
  out.noteOn(1, 64, 127);
  out.programChange(2, 7);
  out.nrpn(1, 0x01, 0x20, 99);
  TEST_ASSERT_EQUAL_UINT(3, out.packets.size());
  TEST_ASSERT_EQUAL_UINT(3, out.packets[0].size());
  TEST_ASSERT_EQUAL_HEX8(0x90, out.packets[0][0]);
  TEST_ASSERT_EQUAL_UINT(2, out.packets[1].size());
  TEST_ASSERT_EQUAL_HEX8(0xC1, out.packets[1][0]);
  TEST_ASSERT_EQUAL_UINT(9, out.packets[2].size());
  TEST_ASSERT_EQUAL_HEX8(0x63, out.packets[2][1]);
  TEST_ASSERT_EQUAL_HEX8(0x06, out.packets[2][7]);
  TEST_ASSERT_EQUAL_UINT8(99, out.packets[2][8]);

  MockMidiIn in;
  in.queue = {nOn, pc, rt};
  size_t drainedCount = 0;
  size_t ret = in.drain([&](const mc::MidiMsg&) { ++drainedCount; });
  TEST_ASSERT_EQUAL_UINT(3, ret);
  TEST_ASSERT_EQUAL_UINT(3, drainedCount);
}

void test_parser_running_status_and_voice_types() {
  mc::MidiStreamParser p;
  mc::MidiMsg m;

  // Orphan data bytes before any status must be ignored
  TEST_ASSERT_FALSE(p.feed(0x3C, m));
  TEST_ASSERT_FALSE(p.feed(0x64, m));

  // Note On ch 1 + Running Status for a 2nd note + Note Off via vel=0
  const uint8_t stream[] = {0x90, 60, 100, 64, 90, 60, 0};
  std::vector<mc::MidiMsg> got;
  for (uint8_t b : stream) {
    if (p.feed(b, m, 2)) got.push_back(m);
  }
  TEST_ASSERT_EQUAL_UINT(3, got.size());
  TEST_ASSERT_EQUAL_UINT8(2, got[0].port);
  TEST_ASSERT_EQUAL_HEX8(0x90, got[0].status);
  TEST_ASSERT_EQUAL_UINT8(60, got[0].data1);
  TEST_ASSERT_EQUAL_UINT8(100, got[0].data2);

  TEST_ASSERT_EQUAL_HEX8(0x90, got[1].status);
  TEST_ASSERT_EQUAL_UINT8(64, got[1].data1);
  TEST_ASSERT_EQUAL_UINT8(90, got[1].data2);

  TEST_ASSERT_TRUE(got[2].isNoteOff());
  TEST_ASSERT_EQUAL_UINT8(60, got[2].data1);

  // 2-byte Program Change with running status, then 2-byte Channel Aftertouch, then Pitch Bend
  const uint8_t stream2[] = {0xC2, 5, 12, 0xD4, 77, 0xE0, 0x00, 0x40};
  got.clear();
  for (uint8_t b : stream2) {
    if (p.feed(b, m)) got.push_back(m);
  }
  TEST_ASSERT_EQUAL_UINT(4, got.size());
  TEST_ASSERT_TRUE(got[0].isProgramChange());
  TEST_ASSERT_EQUAL_UINT8(3, got[0].channel());
  TEST_ASSERT_EQUAL_UINT8(5, got[0].data1);
  TEST_ASSERT_EQUAL_UINT8(12, got[1].data1);
  TEST_ASSERT_TRUE(got[2].isChannelPressure());
  TEST_ASSERT_EQUAL_UINT8(5, got[2].channel());
  TEST_ASSERT_EQUAL_UINT8(77, got[2].data1);
  TEST_ASSERT_TRUE(got[3].isPitchBend());
  TEST_ASSERT_EQUAL_UINT8(0x00, got[3].data1);
  TEST_ASSERT_EQUAL_UINT8(0x40, got[3].data2);
}

void test_parser_interleaved_realtime_preserves_running_status() {
  mc::MidiStreamParser p;
  mc::MidiMsg m;

  // CC ch 1, interleaved 0xFA after status, 0xF8 between data1 and data2,
  // then running-status CC with 0xFC interleaved mid-message
  const uint8_t stream[] = {
    0xB0, 0xFA, 64, 0xF8, 127,
    74, 0xFC, 55
  };
  std::vector<mc::MidiMsg> got;
  for (uint8_t b : stream) {
    if (p.feed(b, m)) got.push_back(m);
  }
  TEST_ASSERT_EQUAL_UINT(5, got.size());
  TEST_ASSERT_EQUAL_HEX8(0xFA, got[0].status);
  TEST_ASSERT_EQUAL_HEX8(0xF8, got[1].status);
  TEST_ASSERT_TRUE(got[2].isCc());
  TEST_ASSERT_EQUAL_UINT8(64, got[2].data1);
  TEST_ASSERT_EQUAL_UINT8(127, got[2].data2);
  TEST_ASSERT_EQUAL_HEX8(0xFC, got[3].status);
  TEST_ASSERT_TRUE(got[4].isCc());
  TEST_ASSERT_EQUAL_UINT8(74, got[4].data1);
  TEST_ASSERT_EQUAL_UINT8(55, got[4].data2);
}

void test_parser_sysex_and_system_common_skipping() {
  mc::MidiStreamParser p;
  mc::MidiMsg m;

  // Establish running status, then SysEx with interleaved 0xF8 clock, then orphan bytes,
  // then Song Position Pointer (0xF2 + 2 data bytes), then MTC (0xF1 + 1 data byte),
  // then a clean Note On.
  const uint8_t stream[] = {
    0x90, 60, 100,
    0xF0, 0x7E, 0x7F, 0xF8, 0x06, 0x01, 0xF7,
    0x3C, 0x64,             // orphan after SysEx cleared running status
    0xF2, 0x10, 0x20,       // SPP (2 data bytes)
    0xF1, 0x05,             // MTC (1 data byte)
    0xF6,                   // Tune Request (0 data bytes)
    0x91, 62, 80            // Valid Note On ch 2
  };
  std::vector<mc::MidiMsg> got;
  for (uint8_t b : stream) {
    if (p.feed(b, m)) got.push_back(m);
  }
  TEST_ASSERT_EQUAL_UINT(3, got.size());
  TEST_ASSERT_EQUAL_HEX8(0x90, got[0].status);
  TEST_ASSERT_EQUAL_UINT8(60, got[0].data1);
  TEST_ASSERT_EQUAL_HEX8(0xF8, got[1].status); // Realtime inside SysEx still passes!
  TEST_ASSERT_EQUAL_HEX8(0x91, got[2].status);
  TEST_ASSERT_EQUAL_UINT8(62, got[2].data1);
  TEST_ASSERT_EQUAL_UINT8(80, got[2].data2);
  TEST_ASSERT_FALSE(p.isInSysEx());
}

// ============================================================================
// 2. ParamRegistry Tests (Clamping, NVS, CC Learn/Dispatch, JSON Escaping)
// ============================================================================

struct ParamState {
  int32_t bpm = 120;
  int32_t mute = 0;
  int32_t mode = 1;
  int32_t triggerHits = 0;
};

void test_params_clamping_and_nvs_roundtrip() {
  ParamState st;
  mc::ParamRegistry reg;
  static const char* const MODES[] = {"Room \"1\"", "Hall\\2", "Plate"};

  TEST_ASSERT_FALSE(reg.addInt("", "Bad", "G", 0, 10, &st, nullptr, nullptr));
  TEST_ASSERT_TRUE(reg.addInt("clock.bpm", "Tempo \"BPM\"", "Clock\\Core", 40, 240, &st,
    [](void* c) { return static_cast<ParamState*>(c)->bpm; },
    [](void* c, int32_t v) { static_cast<ParamState*>(c)->bpm = v; },
    "bpm"));
  TEST_ASSERT_TRUE(reg.addBool("mix.mute", "Mute", "Mixer", &st,
    [](void* c) { return static_cast<ParamState*>(c)->mute; },
    [](void* c, int32_t v) { static_cast<ParamState*>(c)->mute = v; },
    "mute"));
  TEST_ASSERT_TRUE(reg.addEnum("fx.mode", "FX Mode", "FX", MODES, 3, &st,
    [](void* c) { return static_cast<ParamState*>(c)->mode; },
    [](void* c, int32_t v) { static_cast<ParamState*>(c)->mode = v; },
    "fxm"));
  TEST_ASSERT_TRUE(reg.addTrigger("sys.panic", "Panic", "Sys", &st,
    [](void* c, int32_t) { static_cast<ParamState*>(c)->triggerHits++; }));

  // Clamping checks
  TEST_ASSERT_TRUE(reg.setById("clock.bpm", 999));
  TEST_ASSERT_EQUAL_INT32(240, st.bpm);
  TEST_ASSERT_TRUE(reg.setById("clock.bpm", 10));
  TEST_ASSERT_EQUAL_INT32(40, st.bpm);
  TEST_ASSERT_TRUE(reg.setById("mix.mute", 42));
  TEST_ASSERT_EQUAL_INT32(1, st.mute);
  TEST_ASSERT_TRUE(reg.setById("fx.mode", 99));
  TEST_ASSERT_EQUAL_INT32(2, st.mode);
  TEST_ASSERT_FALSE(reg.setById("does.not.exist", 1));

  // Save to mock NVS, mutate in memory, reload and verify restoration
  MockStorage store;
  st.bpm = 135;
  st.mute = 1;
  st.mode = 2;
  reg.saveTo(store);
  TEST_ASSERT_EQUAL_INT32(135, store.prefs.getInt("bpm", 0));

  st.bpm = 90;
  st.mute = 0;
  st.mode = 0;
  reg.loadFrom(store);
  TEST_ASSERT_EQUAL_INT32(135, st.bpm);
  TEST_ASSERT_EQUAL_INT32(1, st.mute);
  TEST_ASSERT_EQUAL_INT32(2, st.mode);

  // Corrupt out-of-range value in NVS must be clamped on load
  store.prefs.putInt("bpm", 5000);
  reg.loadFrom(store);
  TEST_ASSERT_EQUAL_INT32(240, st.bpm);

  // JSON serialization + escaping of quotes & backslashes
  TEST_ASSERT_TRUE(reg.bindCc("clock.bpm", 74));
  std::string json;
  reg.appendJsonArray(json);
  TEST_ASSERT_TRUE(json.find("\"lbl\":\"Tempo \\\"BPM\\\"\"") != std::string::npos);
  TEST_ASSERT_TRUE(json.find("\"grp\":\"Clock\\\\Core\"") != std::string::npos);
  TEST_ASSERT_TRUE(json.find("\"cc\":74") != std::string::npos);
  TEST_ASSERT_TRUE(json.find("\"opts\":[\"Room \\\"1\\\"\",\"Hall\\\\2\",\"Plate\"]") != std::string::npos);
}

void test_params_midi_cc_binding_and_learn() {
  ParamState st;
  mc::ParamRegistry reg;

  reg.addInt("clock.bpm", "BPM", "Clock", 40, 240, &st,
    [](void* c) { return static_cast<ParamState*>(c)->bpm; },
    [](void* c, int32_t v) { static_cast<ParamState*>(c)->bpm = v; });
  reg.addBool("mix.mute", "Mute", "Mixer", &st,
    [](void* c) { return static_cast<ParamState*>(c)->mute; },
    [](void* c, int32_t v) { static_cast<ParamState*>(c)->mute = v; });
  reg.addTrigger("sys.panic", "Panic", "Sys", &st,
    [](void* c, int32_t) { static_cast<ParamState*>(c)->triggerHits++; });

  // Bind BPM via MIDI CC Learn
  TEST_ASSERT_TRUE(reg.startCcLearn("clock.bpm"));
  TEST_ASSERT_TRUE(reg.isLearningCc());
  TEST_ASSERT_EQUAL_STRING("clock.bpm", reg.learningParamId());

  // Non-CC messages do not satisfy learn
  TEST_ASSERT_FALSE(reg.handleMidiCc(mc::MidiMsg::noteOn(1, 60, 100)));
  TEST_ASSERT_TRUE(reg.isLearningCc());

  // First CC captures binding (CC 21) without altering BPM yet
  st.bpm = 120;
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(5, 21, 127)));
  TEST_ASSERT_FALSE(reg.isLearningCc());
  TEST_ASSERT_EQUAL_INT32(120, st.bpm);

  // Subsequent CC 21 drives BPM across 40..240
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(1, 21, 0)));
  TEST_ASSERT_EQUAL_INT32(40, st.bpm);
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(1, 21, 127)));
  TEST_ASSERT_EQUAL_INT32(240, st.bpm);

  // Channel-filtered binding on ch 3 only
  TEST_ASSERT_TRUE(reg.bindCc("mix.mute", 64, 3));
  TEST_ASSERT_FALSE(reg.handleMidiCc(mc::MidiMsg::cc(1, 64, 127))); // wrong channel
  TEST_ASSERT_EQUAL_INT32(0, st.mute);
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(3, 64, 64)));   // ch 3, >=64 -> ON
  TEST_ASSERT_EQUAL_INT32(1, st.mute);
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(3, 64, 63)));   // ch 3, <64 -> OFF
  TEST_ASSERT_EQUAL_INT32(0, st.mute);

  // Trigger only fires on val >= 64
  TEST_ASSERT_TRUE(reg.bindCc("sys.panic", 120));
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(1, 120, 0)));
  TEST_ASSERT_EQUAL_INT32(0, st.triggerHits);
  TEST_ASSERT_TRUE(reg.handleMidiCc(mc::MidiMsg::cc(1, 120, 127)));
  TEST_ASSERT_EQUAL_INT32(1, st.triggerHits);

  // Unbind stops updates
  TEST_ASSERT_TRUE(reg.unbindCc("clock.bpm"));
  TEST_ASSERT_FALSE(reg.handleMidiCc(mc::MidiMsg::cc(1, 21, 0)));
  TEST_ASSERT_EQUAL_INT32(240, st.bpm);
}

// ============================================================================
// 3. MasterClock & MidiClockOut Tests
// ============================================================================

void test_master_clock_and_midi_clock_out() {
  mc::MasterClock clk;
  mc::MidiClockOut clkOut;
  MockMidiOut busB;
  MockMidiOut busC;
  RecordingClockListener rec;

  clkOut.addOutput(busB);
  clkOut.addOutput(busC);
  TEST_ASSERT_TRUE(clk.addListener(&clkOut));
  TEST_ASSERT_TRUE(clk.addListener(&rec));

  // BPM clamping & timing math
  clk.setBpm(10);
  TEST_ASSERT_EQUAL_UINT16(40, clk.bpm());
  clk.setBpm(999);
  TEST_ASSERT_EQUAL_UINT16(240, clk.bpm());
  clk.setBpm(120);
  TEST_ASSERT_EQUAL_UINT64(20833ULL, clk.usPerTick());

  // Ticks ignored while stopped
  clk.dispatchTick();
  TEST_ASSERT_EQUAL_UINT32(0, clk.tickCount());
  TEST_ASSERT_EQUAL_UINT(0, rec.ticks.size());

  // Start -> 3 ticks -> Stop
  clk.start();
  clk.start(); // idempotent
  TEST_ASSERT_TRUE(clk.isPlaying());
  TEST_ASSERT_EQUAL_INT(1, rec.starts);

  clk.dispatchTick();
  clk.dispatchTick();
  clk.dispatchTick();
  TEST_ASSERT_EQUAL_UINT32(3, clk.tickCount());
  TEST_ASSERT_EQUAL_UINT(3, rec.ticks.size());
  TEST_ASSERT_EQUAL_UINT32(0, rec.ticks[0]);
  TEST_ASSERT_EQUAL_UINT32(1, rec.ticks[1]);
  TEST_ASSERT_EQUAL_UINT32(2, rec.ticks[2]);

  clk.stop();
  clk.stop(); // idempotent
  TEST_ASSERT_FALSE(clk.isPlaying());
  TEST_ASSERT_EQUAL_INT(1, rec.stops);

  // Both MIDI outputs received: FA, F8, F8, F8, FC
  const uint8_t expected[5] = {0xFA, 0xF8, 0xF8, 0xF8, 0xFC};
  TEST_ASSERT_EQUAL_UINT(5, busB.bytes.size());
  TEST_ASSERT_EQUAL_UINT(5, busC.bytes.size());
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, busB.bytes.data(), 5);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, busC.bytes.data(), 5);
}

// ============================================================================
// 4. Scales & TransposeEngine Tests
// ============================================================================

void test_scale_quantize_and_formatting() {
  char buf[16];
  mc::music::formatNote(0, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("C-1", buf);
  mc::music::formatNote(48, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("C3", buf);
  mc::music::formatNote(69, buf, sizeof(buf));
  TEST_ASSERT_EQUAL_STRING("A4", buf);

  TEST_ASSERT_EQUAL_STRING("I", mc::music::romanForSemis(0));
  TEST_ASSERT_EQUAL_STRING("V", mc::music::romanForSemis(7));
  TEST_ASSERT_EQUAL_STRING("V", mc::music::romanForSemis(-5)); // -5 mod 12 == 7 (V)

  // C Major (rootPc = 0): C#4 (61) snaps down to C4 (60); F#4 (66) snaps down to F4 (65)
  TEST_ASSERT_EQUAL_UINT8(60, mc::music::quantizeNote(60, 0, mc::ScaleType::Major));
  TEST_ASSERT_EQUAL_UINT8(60, mc::music::quantizeNote(61, 0, mc::ScaleType::Major));
  TEST_ASSERT_EQUAL_UINT8(65, mc::music::quantizeNote(66, 0, mc::ScaleType::Major));

  // Chromatic passes all notes unchanged
  TEST_ASSERT_EQUAL_UINT8(61, mc::music::quantizeNote(61, 0, mc::ScaleType::Chromatic));

  // D Natural Minor (rootPc = 2): pitch classes D(2), E(4), F(5), G(7), A(9), Bb(10), C(0)
  // F#4 (66) -> F4 (65); B4 (71) -> Bb4 (70)
  TEST_ASSERT_EQUAL_UINT8(65, mc::music::quantizeNote(66, 2, mc::ScaleType::NatMinor));
  TEST_ASSERT_EQUAL_UINT8(70, mc::music::quantizeNote(71, 2, mc::ScaleType::NatMinor));

  // Out-of-range clamping
  TEST_ASSERT_EQUAL_UINT8(0, mc::music::quantizeNote(-10, 0, mc::ScaleType::Major));
  TEST_ASSERT_EQUAL_UINT8(127, mc::music::quantizeNote(200, 0, mc::ScaleType::Chromatic));
}

void test_transpose_engine_clock_quantization_and_transform() {
  mc::TransposeEngine tr;
  tr.rootNote = 48; // C3
  tr.scale = mc::ScaleType::Major;
  tr.scaleLocked = true;
  tr.quantize = mc::QuantizeMode::Beat;

  // When clock is stopped, request applies immediately
  tr.requestFromKey(55, false); // G3 (+7)
  TEST_ASSERT_EQUAL_INT8(7, tr.activeSemi);
  TEST_ASSERT_FALSE(tr.hasPending);
  TEST_ASSERT_TRUE(tr.consumeChanged());

  // Transform with scale lock enabled vs disabled:
  // Input F4 (65) + 7 = C5 (72, in C Major)
  TEST_ASSERT_EQUAL_UINT8(72, tr.transform(65, true, true));
  // Input B3 (59) + 7 = F#4 (66) -> quantized to F4 (65) when scaleLocked, else 66
  TEST_ASSERT_EQUAL_UINT8(65, tr.transform(59, true, true));
  TEST_ASSERT_EQUAL_UINT8(66, tr.transform(59, true, false));
  // Track that does not follow transpose (e.g. Drums) stays untouched
  TEST_ASSERT_EQUAL_UINT8(36, tr.transform(36, false, false));

  // Beat-quantized request while clock is running waits for tick % 24 == 0
  tr.requestFromKey(50, true); // D3 (+2)
  TEST_ASSERT_TRUE(tr.hasPending);
  TEST_ASSERT_EQUAL_INT8(7, tr.activeSemi);

  char shortBuf[16];
  tr.formatShort(shortBuf, sizeof(shortBuf));
  TEST_ASSERT_EQUAL_STRING(">+2II", shortBuf);

  tr.onClockTick(23);
  TEST_ASSERT_TRUE(tr.hasPending);
  TEST_ASSERT_EQUAL_INT8(7, tr.activeSemi);

  tr.onClockTick(24);
  TEST_ASSERT_FALSE(tr.hasPending);
  TEST_ASSERT_EQUAL_INT8(2, tr.activeSemi);
  TEST_ASSERT_TRUE(tr.consumeChanged());

  // Bar-quantized request waits for tick % 96 == 0
  tr.quantize = mc::QuantizeMode::Bar;
  tr.requestFromKey(48, true); // C3 (0)
  tr.onClockTick(48);
  TEST_ASSERT_TRUE(tr.hasPending);
  tr.onClockTick(96);
  TEST_ASSERT_FALSE(tr.hasPending);
  TEST_ASSERT_EQUAL_INT8(0, tr.activeSemi);

  tr.formatShort(shortBuf, sizeof(shortBuf));
  TEST_ASSERT_EQUAL_STRING("I", shortBuf);
}

// ============================================================================
// Test Runner
// ============================================================================

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_midi_msg_helpers_and_out);
  RUN_TEST(test_parser_running_status_and_voice_types);
  RUN_TEST(test_parser_interleaved_realtime_preserves_running_status);
  RUN_TEST(test_parser_sysex_and_system_common_skipping);
  RUN_TEST(test_params_clamping_and_nvs_roundtrip);
  RUN_TEST(test_params_midi_cc_binding_and_learn);
  RUN_TEST(test_master_clock_and_midi_clock_out);
  RUN_TEST(test_scale_quantize_and_formatting);
  RUN_TEST(test_transpose_engine_clock_quantization_and_transform);
  return UNITY_END();
}
