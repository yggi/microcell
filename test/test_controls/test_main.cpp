#include <unity.h>

#include <string>
#include <vector>

#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/midi.h>

// A small device: two device controls and one engine of three, one of them a preset control.
static const char* const MODES[] = {"Off", "On", "Auto"};
static const char* const FACTORY[] = {"First", "Second"};

static const mc::Control CONTROLS[] = {
  {"led.brightness", "Brightness", "LEDs", 0, mc::CtlType::Int, 10, 255, 160, 0x001, mc::CTL_NO_CC, mc::CTL_PERSIST, nullptr, 0, ""},
  {"play.mode", "Mode", "Play", 0, mc::CtlType::Enum, 0, 2, 0, 0x002, mc::CTL_NO_CC, mc::CTL_PERSIST, MODES, 3, ""},
  {"synth.decay", "Decay", "Physics", 1, mc::CtlType::Float, 0.5f, 1.0f, 0.75f, 0x110, 74, mc::CTL_PRESET, nullptr, 0, ""},
  {"synth.gain", "Gain", "Physics", 1, mc::CtlType::Float, -1.0f, 1.0f, 0.0f, 0x111, mc::CTL_NO_CC, mc::CTL_PRESET, nullptr, 0, ""},
  {"hw.pin", "LED pin", "Hardware", 0, mc::CtlType::Int, 0, 48, 13, 0x0F0, mc::CTL_NO_CC, mc::CTL_REBOOT | mc::CTL_PERSIST, nullptr, 0, ""},
};
static const mc::EngineDecl ENGINES[] = {{"synth", "Synth", 1, 2, FACTORY}};
static const mc::DeviceDecl DEVICE = {"testdev", "Test Device", "0.1.0", 7, CONTROLS, 5, ENGINES, 1, {0, 4, true}};

struct Host : mc::ControlHost {
  float v[5] = {160, 0, 0.75f, 0.0f, 13};
  std::vector<std::pair<int, int>> recalls;
  std::vector<std::pair<int, int>> stores;
  float get(uint16_t i) override { return v[i]; }
  void set(uint16_t i, float x) override { v[i] = x; }
  bool recall(uint8_t b, uint8_t s) override { recalls.push_back({b, s}); return true; }
  bool store(uint8_t b, uint8_t s) override { if (b != 0) return false; stores.push_back({b, s}); return true; }
  uint8_t slotCount(uint8_t b) override { return b == 0 ? 4 : (b == 1 ? 2 : 0); }
  const char* slotName(uint8_t b, uint8_t s) override { return b == 1 ? FACTORY[s] : "Snap"; }
  bool slotValue(uint8_t, uint8_t s, uint16_t i, float& out) override { out = 0.5f + 0.1f * s + (i == 3 ? -0.5f : 0.0f); return true; }
  void versionBytes(uint8_t o[4]) override { o[0] = 0; o[1] = 1; o[2] = 0; o[3] = 0; }
};

struct Out : mc::MidiOut {
  std::vector<std::vector<uint8_t>> msgs;
  void writeRaw(const uint8_t* d, size_t n, bool = true) override { msgs.emplace_back(d, d + n); }
};

static std::vector<uint8_t> req(std::initializer_list<uint8_t> body) {
  std::vector<uint8_t> m = {0xF0, 0x7D, 0x6D, 0x63};
  m.insert(m.end(), body);
  m.push_back(0xF7);
  return m;
}

void test_table_is_sound_and_manifest_lists_everything() {
  mc::ControlTable t(DEVICE);
  TEST_ASSERT_EQUAL_INT(-1, t.firstProblem());
  std::string m;
  t.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"testdev\"") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("{\"id\":\"synth.decay\",\"label\":\"Decay\",\"group\":\"Physics\",\"scope\":\"synth\",\"type\":\"float\",\"lo\":0.5,\"hi\":1,\"def\":0.75,\"nrpn\":272,\"cc\":74,\"preset\":true}") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"options\":[\"Off\",\"On\",\"Auto\"]") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"factory\":[\"First\",\"Second\"]") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), t.manifestLength());
}

void test_wire_values_span_the_range() {
  const mc::Control& d = CONTROLS[2];
  TEST_ASSERT_EQUAL_UINT16(0, mc::toWire(d, 0.5f));
  TEST_ASSERT_EQUAL_UINT16(16383, mc::toWire(d, 1.0f));
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.75f, mc::fromWire(d, mc::toWire(d, 0.75f)));
  TEST_ASSERT_EQUAL_FLOAT(2.0f, mc::fromWire(CONTROLS[1], 16383)); // enum rounds
  TEST_ASSERT_EQUAL_FLOAT(1.0f, mc::fromWire(CONTROLS[1], 8192));
}

void test_nrpn_only_where_control_is() {
  mc::ControlTable t(DEVICE);
  Host h;
  mc::ControlProtocol p(t, h);
  // management off, no config port: nothing is control
  TEST_ASSERT_FALSE(p.handle(mc::MidiMsg::cc(16, 99, 0x02)));
  p.setManagementChannel(16);
  TEST_ASSERT_FALSE(p.handle(mc::MidiMsg::cc(1, 99, 0x02))); // content channel passes
  TEST_ASSERT_TRUE(p.handle(mc::MidiMsg::cc(16, 99, 0x02)));
  TEST_ASSERT_TRUE(p.handle(mc::MidiMsg::cc(16, 98, 0x10)));
  TEST_ASSERT_TRUE(p.handle(mc::MidiMsg::cc(16, 6, 127)));    // 7-bit full scale
  TEST_ASSERT_EQUAL_FLOAT(1.0f, h.v[2]);
  p.handle(mc::MidiMsg::cc(16, 6, 64));
  p.handle(mc::MidiMsg::cc(16, 38, 0));                        // exact 14-bit: 8192
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5f + 0.5f * 8192.0f / 16383.0f, h.v[2]);
  // a reboot control is never set by NRPN
  p.handle(mc::MidiMsg::cc(16, 99, 0x01));
  p.handle(mc::MidiMsg::cc(16, 98, 0x70));
  p.handle(mc::MidiMsg::cc(16, 6, 0));
  TEST_ASSERT_EQUAL_FLOAT(13.0f, h.v[4]);
  // the configuration port is control on every channel
  p.setManagementChannel(0);
  p.setConfigPort(1);
  mc::MidiMsg m = mc::MidiMsg::cc(3, 99, 0x00, 1);
  TEST_ASSERT_TRUE(p.handle(m));
  p.handle(mc::MidiMsg::cc(3, 98, 0x01, 1));
  p.handle(mc::MidiMsg::cc(3, 6, 0, 1));
  TEST_ASSERT_EQUAL_FLOAT(10.0f, h.v[0]);
  TEST_ASSERT_FALSE(p.handle(mc::MidiMsg::cc(3, 99, 0x00, 0)));
}

void test_bank_and_program_recall() {
  mc::ControlTable t(DEVICE);
  Host h;
  mc::ControlProtocol p(t, h);
  p.setConfigPort(1);
  p.handle(mc::MidiMsg::programChange(1, 3, 1));
  p.handle(mc::MidiMsg::cc(1, 0, 1, 1));
  p.handle(mc::MidiMsg::programChange(1, 1, 1));
  TEST_ASSERT_EQUAL_INT(2, (int)h.recalls.size());
  TEST_ASSERT_EQUAL_INT(0, h.recalls[0].first);
  TEST_ASSERT_EQUAL_INT(3, h.recalls[0].second);
  TEST_ASSERT_EQUAL_INT(1, h.recalls[1].first);
  TEST_ASSERT_EQUAL_INT(1, h.recalls[1].second);
}

void test_sysex_hello_identity_manifest() {
  mc::ControlTable t(DEVICE);
  Host h;
  mc::ControlProtocol p(t, h);
  Out o;
  std::vector<uint8_t> inq = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};
  TEST_ASSERT_TRUE(p.handleSysEx(inq.data(), inq.size(), o));
  std::vector<uint8_t> id = {0xF0, 0x7E, 0x7F, 0x06, 0x02, 0x7D, 0x01, 0x00, 0x07, 0x00, 0, 1, 0, 0, 0xF7};
  TEST_ASSERT_TRUE(o.msgs.back() == id);

  auto hello = req({0x01});
  p.handleSysEx(hello.data(), hello.size(), o);
  const auto& r = o.msgs.back();
  TEST_ASSERT_EQUAL_HEX8(0x02, r[4]);
  TEST_ASSERT_EQUAL_UINT8(1, r[5]);
  uint32_t hash = (uint32_t(r[6]) << 28) | (uint32_t(r[7]) << 21) | (uint32_t(r[8]) << 14) | (uint32_t(r[9]) << 7) | r[10];
  TEST_ASSERT_EQUAL_HEX32(t.manifestHash(), hash);
  std::string tail(r.begin() + 15, r.end() - 1);
  TEST_ASSERT_EQUAL_STRING_LEN("testdev\0" "0.1.0\0", tail.data(), 14);

  // the manifest, chunk by chunk, is the manifest
  std::string whole, m;
  t.appendManifest(m);
  uint16_t chunks = p.manifestChunks();
  TEST_ASSERT_TRUE(chunks >= 2);
  for (uint16_t c = 0; c < chunks; ++c) {
    auto q = req({0x03, uint8_t(c >> 7), uint8_t(c & 0x7F)});
    p.handleSysEx(q.data(), q.size(), o);
    const auto& a = o.msgs.back();
    TEST_ASSERT_EQUAL_HEX8(0x04, a[4]);
    TEST_ASSERT_EQUAL_UINT16(c, mc::rd14(&a[5]));
    TEST_ASSERT_EQUAL_UINT16(chunks, mc::rd14(&a[7]));
    whole.append(a.begin() + 9, a.end() - 1);
  }
  TEST_ASSERT_EQUAL_STRING(m.c_str(), whole.c_str());
  // past the end: NAK
  auto q = req({0x03, 0x7F, 0x7F});
  p.handleSysEx(q.data(), q.size(), o);
  TEST_ASSERT_EQUAL_HEX8(0x7E, o.msgs.back()[4]);
  // another maker's SysEx is not ours
  std::vector<uint8_t> other = {0xF0, 0x42, 0x30, 0x00, 0xF7};
  TEST_ASSERT_FALSE(p.handleSysEx(other.data(), other.size(), o));
}

void test_sysex_get_values_names_dump_store() {
  mc::ControlTable t(DEVICE);
  Host h;
  mc::ControlProtocol p(t, h);
  Out o;
  auto g = req({0x10, 0x02, 0x10});
  p.handleSysEx(g.data(), g.size(), o);
  TEST_ASSERT_EQUAL_HEX8(0x11, o.msgs.back()[4]);
  TEST_ASSERT_EQUAL_UINT16(0x110, mc::rd14(&o.msgs.back()[5]));
  TEST_ASSERT_EQUAL_UINT16(mc::toWire(CONTROLS[2], 0.75f), mc::rd14(&o.msgs.back()[7]));

  auto all = req({0x12});
  p.handleSysEx(all.data(), all.size(), o);
  const auto& v = o.msgs.back();
  TEST_ASSERT_EQUAL_HEX8(0x13, v[4]);
  TEST_ASSERT_EQUAL_UINT8(1, v[5]);   // last
  TEST_ASSERT_EQUAL_UINT8(5, v[6]);   // every control with an NRPN, triggers aside

  auto names = req({0x20, 0x01});
  p.handleSysEx(names.data(), names.size(), o);
  std::vector<uint8_t> n = {0xF0, 0x7D, 0x6D, 0x63, 0x21, 1, 2, 'F', 'i', 'r', 's', 't', 0, 'S', 'e', 'c', 'o', 'n', 'd', 0, 0xF7};
  TEST_ASSERT_TRUE(o.msgs.back() == n);

  auto dump = req({0x22, 0x01, 0x01});
  p.handleSysEx(dump.data(), dump.size(), o);
  const auto& d = o.msgs.back();
  TEST_ASSERT_EQUAL_HEX8(0x23, d[4]);
  TEST_ASSERT_EQUAL_UINT8(2, d[8]); // the engine's two preset controls
  TEST_ASSERT_EQUAL_UINT16(0x110, mc::rd14(&d[9]));
  TEST_ASSERT_EQUAL_UINT16(mc::toWire(CONTROLS[2], 0.6f), mc::rd14(&d[11]));

  auto st = req({0x24, 0x00, 0x02});
  p.handleSysEx(st.data(), st.size(), o);
  TEST_ASSERT_EQUAL_HEX8(0x7F, o.msgs.back()[4]);
  auto st2 = req({0x24, 0x01, 0x00});
  p.handleSysEx(st2.data(), st2.size(), o);
  TEST_ASSERT_EQUAL_HEX8(0x7E, o.msgs.back()[4]); // factory presets are read-only
}

void test_sysex_assembler_from_a_stream() {
  mc::SysExAssembler a;
  const uint8_t s[] = {0x90, 0x40, 0xF0, 0x7D, 0xF8, 0x6D, 0x63, 0x01, 0xF7};
  int done = 0;
  for (uint8_t b : s) if (a.feed(b)) ++done;
  TEST_ASSERT_EQUAL_INT(1, done);
  TEST_ASSERT_EQUAL_UINT32(6, a.size()); // realtime skipped
  // too long: dropped whole
  a.feed(0xF0);
  for (int i = 0; i < 200; ++i) a.feed(0x11);
  TEST_ASSERT_FALSE(a.feed(0xF7));
}

// A device with a face: the manifest carries it last, under "layouts", its whitespace dropped and its
// strings (spaces, escapes) whole; the length and the hash count what is sent.
void test_manifest_carries_the_layout_face() {
  static const char FACE[] = "{\n  \"choices\": [ {\"id\": \"play\", \"label\": \"Play \\\"it\\\"\"} ],\n\t\"chosen\": \"play\"\n}\n";
  static const mc::DeviceDecl WITH_FACE = {"testdev", "Test Device", "0.1.0", 7, CONTROLS, 5, ENGINES, 1, {0, 4, true},
                                           nullptr, 0, nullptr, 0, FACE};
  mc::ControlTable plain(DEVICE), faced(WITH_FACE);
  std::string a, b;
  plain.appendManifest(a);
  faced.appendManifest(b);
  TEST_ASSERT_TRUE(a.find("layouts") == std::string::npos);
  const std::string tail = ",\"layouts\":{\"face\":{\"choices\":[{\"id\":\"play\",\"label\":\"Play \\\"it\\\"\"}],\"chosen\":\"play\"}}}";
  TEST_ASSERT_EQUAL_STRING((a.substr(0, a.size() - 1) + tail).c_str(), b.c_str());
  TEST_ASSERT_EQUAL_UINT32(b.size(), faced.manifestLength());
  TEST_ASSERT_TRUE(plain.manifestHash() != faced.manifestHash());
}

// A device with a stage: its sources, its parts by the controls that set them, its main chain and where it is heard, last in
// the manifest; a control, a source or an engine it hasn't is found
void test_manifest_carries_the_stage() {
  static const mc::StageSourceDecl SOURCES[] = {{"usb", "USB", nullptr, "usb.midi.in"}, {"pads", "Pads", "its own", nullptr}};
  const char* const id = CONTROLS[0].id;
  const char* const takes[] = {id, id};
  const mc::StagePartDecl parts[] = {{"a", "A", "and the rest", 1, 0b11, 1, id, -1, id, nullptr}, {"b", "B", nullptr, 2, 0b10, 1, id, 128, nullptr, id, id, takes, 2}};
  const char* const controls[] = {id};
  const mc::StageEffectDecl chain[] = {{"out", "Output", nullptr, controls, 1}};
  static const char* const TO[] = {"speaker.audio.out"};
  const auto device = [](const mc::StageDecl& s) {
    return mc::DeviceDecl{"testdev", "Test Device", "0.1.0", 7, CONTROLS, 5, ENGINES, 1, {0, 4, true}, nullptr, 0, nullptr, 0, nullptr, nullptr, &s};
  };
  const mc::StageDecl stage = {SOURCES, 2, parts, 2, 2, chain, 1, TO, 1};
  const mc::DeviceDecl d = device(stage);
  mc::ControlTable plain(DEVICE), staged(d);
  TEST_ASSERT_NULL(plain.stageProblem());
  TEST_ASSERT_NULL(staged.stageProblem());
  std::string a, b;
  plain.appendManifest(a);
  staged.appendManifest(b);
  const std::string c = std::string("\"") + id + "\"", engine = std::string("\"") + ENGINES[0].id + "\"";
  const std::string tail = ",\"stage\":{\"sources\":[{\"id\":\"usb\",\"label\":\"USB\",\"stream\":\"usb.midi.in\"},{\"id\":\"pads\",\"label\":\"Pads\",\"sub\":\"its own\"}],"
                           "\"parts\":[{\"id\":\"a\",\"label\":\"A\",\"note\":\"and the rest\",\"channel\":1,\"from\":[\"usb\",\"pads\"],\"engine\":" + engine + ",\"program\":" + c + ",\"level\":" + c + "},"
                           "{\"id\":\"b\",\"label\":\"B\",\"channel\":2,\"from\":[\"pads\"],\"engine\":" + engine + ",\"program\":" + c + ",\"none\":128,\"pan\":" + c + ",\"processor\":" + c + ",\"processing\":[" + c + "," + c + "]}],"
                           "\"at_once\":2,\"main\":[{\"id\":\"out\",\"label\":\"Output\",\"controls\":[" + c + "]}],\"to\":[\"speaker.audio.out\"]}}";
  TEST_ASSERT_EQUAL_STRING((a.substr(0, a.size() - 1) + tail).c_str(), b.c_str());
  TEST_ASSERT_EQUAL_UINT32(b.size(), staged.manifestLength());
  const auto wrong = [&](mc::StagePartDecl p) {
    const mc::StageDecl s = {SOURCES, 2, &p, 1, 1, chain, 1, TO, 1};
    const mc::DeviceDecl x = device(s);
    return mc::ControlTable(x).stageProblem();
  };
  mc::StagePartDecl p = parts[0];
  p.level = "nothing";
  TEST_ASSERT_NOT_NULL(wrong(p));
  p = parts[0], p.from = 0b100;
  TEST_ASSERT_NOT_NULL(wrong(p));
  p = parts[0], p.engine = 2;
  TEST_ASSERT_NOT_NULL(wrong(p));
}

// How the inputs stand, for a page that shows them: asked for, on the configuration port alone
void test_inputs_as_they_stand() {
  struct Source : mc::InputSource {
    uint8_t count() const override { return 2; }
    mc::InputNow now(uint8_t i) const override {
      mc::InputNow n;
      if (i == 1) n.value = 64, n.flags = mc::InputNow::GATE | mc::InputNow::KNOWN, n.way = 2, n.range = 258;
      return n;
    }
    mc::InputLearning learning() const override { return {1, mc::InputLearning::TOUCH, mc::InputLearning::NONE, 40}; }
  } source;
  mc::ControlTable t(DEVICE);
  Host h;
  Out out;
  mc::ControlProtocol p(t, h);
  p.setConfigPort(1);
  const auto ask = [&](uint8_t port) {
    const std::vector<uint8_t> m = req({0x36});
    p.handleSysEx(m.data(), m.size(), out, port);
    return out.msgs.back();
  };
  TEST_ASSERT_TRUE(ask(1) == req({0x7E, 0x36, 1}));
  p.setInputs(&source);
  TEST_ASSERT_TRUE(ask(0) == req({0x7E, 0x36, 13}));
  TEST_ASSERT_TRUE(ask(1) == req({0x37, 2, 0, 0, 0x7F, 0, 0, 64, 3, 2, 2, 2, 1, 2, 0, 40}));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound_and_manifest_lists_everything);
  RUN_TEST(test_wire_values_span_the_range);
  RUN_TEST(test_nrpn_only_where_control_is);
  RUN_TEST(test_bank_and_program_recall);
  RUN_TEST(test_sysex_hello_identity_manifest);
  RUN_TEST(test_sysex_get_values_names_dump_store);
  RUN_TEST(test_sysex_assembler_from_a_stream);
  RUN_TEST(test_manifest_carries_the_layout_face);
  RUN_TEST(test_manifest_carries_the_stage);
  RUN_TEST(test_inputs_as_they_stand);
  return UNITY_END();
}
