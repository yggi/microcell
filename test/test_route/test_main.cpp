#include <unity.h>

#include <string>
#include <vector>

#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/route/router.h>

using namespace mc;
using namespace mc::route;

void setUp() {}
void tearDown() {}

// ---------------------------------------------------------------- a small device

static const InputDecl INPUTS[] = {
    {"pad.1", "Pad 1", KIND_PAD},
    {"joy.x", "Joystick X", KIND_BIPOLAR},
    {"joy.y", "Joystick Y", KIND_BIPOLAR},
    {"enc.turn", "Encoder", KIND_RELATIVE},
    {"enc.push", "Encoder push", KIND_GATE},
    {"fader", "Fader", KIND_UNIPOLAR},
};
enum { PAD1, JOYX, JOYY, ENC, PUSH, FADER, NIN };

static const Control CONTROLS[] = {
    {"device.volume", "Volume", "Out", 0, CtlType::Float, 0, 1, 0.8f, 0x002, 7, CTL_PERSIST, nullptr, 0, ""},
    {"synth.cutoff", "Cutoff", "Tone", 0, CtlType::Float, 0, 1, 0.5f, 0x110, CTL_NO_CC, CTL_PRESET, nullptr, 0, ""},
    {"synth.patch", "Patch", "Tone", 0, CtlType::Int, 0, 11, 0, 0x111, CTL_NO_CC, CTL_PRESET, nullptr, 0, ""},
};

static const Route ROUTES[] = {
    {PAD1, T_NOTE, NOTE_FROM_SIGNAL, 1},
    {PAD1, T_POLY_PRESSURE, NOTE_FROM_SIGNAL, 1},
    {JOYX, T_BEND, 0, 1},
    {JOYY, T_CC, 1, 1, 0.0f, 1.0f},
    {JOYY, T_MOD, 0x110, 1, -0.25f, 0.25f},
    {FADER, T_MOD, 0x110, 1, 0.0f, 0.5f},
    {ENC, T_CONTROL, 0x111, 1},
    {ENC, T_CC_RELATIVE, 20, 2},
};

static const DeviceDecl DEV{"testdev", "Test", "0.0.1", 0x7E, CONTROLS, 3, nullptr, 0, {0, 4, true},
                            INPUTS, NIN, ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0])};

// Records what the router sends.
struct Rec : Sink {
  std::vector<MidiMsg> midiOut;
  std::vector<std::pair<uint16_t, float>> sets, mods;
  std::vector<std::pair<uint16_t, int>> steps;
  void setControl(uint16_t n, float v) override { sets.push_back({n, v}); }
  void stepControl(uint16_t n, int s) override { steps.push_back({n, s}); }
  void modulate(uint16_t n, float a) override { mods.push_back({n, a}); }
  void midi(const MidiMsg& m) override { midiOut.push_back(m); }
  void clear() { midiOut.clear(); sets.clear(); mods.clear(); steps.clear(); }
};

struct Rig {
  Bus bus{INPUTS, NIN};
  RouteTable table{INPUTS, NIN, ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0])};
  Router router{table};
  Rec rec;
  Rig() { router.process(bus, rec); rec.clear(); }
  void run() { router.process(bus, rec); }
};

// ---------------------------------------------------------------- mapping and the wire form

void test_map_value_and_curves() {
  Route r;
  r.lo = 0.2f; r.hi = 0.6f;
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.4f, mapValue(r, 0.5f, false));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.2f, mapValue(r, -1.0f, true));
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.4f, mapValue(r, 0.0f, true));
  r.lo = 1.0f; r.hi = 0.0f;  // inverted
  TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0f, mapValue(r, 0.0f, false));
  r.lo = 0; r.hi = 1; r.curve = sig::CURVE_EXP; r.amount = 0.5f;
  TEST_ASSERT_LESS_THAN_FLOAT(0.25f, mapValue(r, 0.5f, false));
}

void test_route_bytes_round_trip() {
  Route r{FADER, T_NRPN, 0x1234, 16, -0.5f, 0.75f, sig::CURVE_S, 0.4f, ROUTE_ON};
  uint8_t b[ROUTE_BYTES];
  encode(r, b);
  for (uint8_t x : b) TEST_ASSERT_EQUAL_UINT8(0, x & 0x80);
  Route d;
  TEST_ASSERT_TRUE(decode(b, d));
  TEST_ASSERT_EQUAL_UINT8(FADER, d.source);
  TEST_ASSERT_EQUAL_UINT8(T_NRPN, d.target);
  TEST_ASSERT_EQUAL_UINT16(0x1234, d.number);
  TEST_ASSERT_EQUAL_UINT8(16, d.channel);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, -0.5f, d.lo);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.75f, d.hi);
  TEST_ASSERT_EQUAL_UINT8(sig::CURVE_S, d.curve);
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.4f, d.amount);
  Route z; z.lo = 0; z.hi = 0;
  encode(z, b);
  decode(b, d);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, d.lo);  // 0 is exact
  b[1] = T_COUNT;
  TEST_ASSERT_FALSE(decode(b, d));
}

// ---------------------------------------------------------------- the table

void test_table_edit_save_load() {
  RouteTable t{INPUTS, NIN, ROUTES, 8};
  TEST_ASSERT_EQUAL_UINT8(8, t.size());
  uint16_t rev = t.revision();
  Route added{FADER, T_CC, 7, 3};
  TEST_ASSERT_TRUE(t.set(8, added));  // append
  TEST_ASSERT_FALSE(t.set(10, added));  // past the end
  Route badSource{NIN, T_CC, 7, 1};
  TEST_ASSERT_FALSE(t.set(0, badSource));
  Route badCc{FADER, T_CC, 200, 1};
  TEST_ASSERT_FALSE(t.set(0, badCc));
  TEST_ASSERT_TRUE(t.set(0, Route{}));  // remove the first
  TEST_ASSERT_EQUAL_UINT8(8, t.size());
  TEST_ASSERT_EQUAL_UINT8(T_POLY_PRESSURE, t.at(0).target);
  TEST_ASSERT_NOT_EQUAL(rev, t.revision());

  uint8_t blob[RouteTable::BLOB_MAX];
  size_t n = t.save(blob, sizeof(blob));
  TEST_ASSERT_EQUAL(RouteTable::BLOB_HEADER + 8 * ROUTE_BYTES, n);
  RouteTable u{INPUTS, NIN, ROUTES, 8};
  TEST_ASSERT_TRUE(u.load(blob, n));
  TEST_ASSERT_EQUAL_UINT8(8, u.size());
  TEST_ASSERT_EQUAL_UINT8(3, u.at(7).channel);
  // Routes saved for other inputs are refused.
  RouteTable other{INPUTS, NIN - 1, ROUTES, 0};
  TEST_ASSERT_FALSE(other.load(blob, n));
  TEST_ASSERT_EQUAL_UINT8(0, other.size());
  blob[0] = 'X';
  TEST_ASSERT_FALSE(u.load(blob, n));
  u.reset();
  TEST_ASSERT_EQUAL_UINT8(T_NOTE, u.at(0).target);
}

// ---------------------------------------------------------------- the router

void test_pad_plays_a_note_with_pressure() {
  Rig g;
  g.bus.gateOn(PAD1, 0.8f, 64);
  g.bus.set(PAD1, 0.5f);
  g.run();
  TEST_ASSERT_EQUAL(2, g.rec.midiOut.size());
  TEST_ASSERT_TRUE(g.rec.midiOut[0].isNoteOn());
  TEST_ASSERT_EQUAL_UINT8(64, g.rec.midiOut[0].data1);
  TEST_ASSERT_EQUAL_UINT8(102, g.rec.midiOut[0].data2);
  TEST_ASSERT_EQUAL_HEX8(0xA0, g.rec.midiOut[1].status);
  TEST_ASSERT_EQUAL_UINT8(64, g.rec.midiOut[1].data1);
  g.rec.clear();
  g.bus.set(PAD1, 0.501f);  // the same on the wire: nothing sent
  g.run();
  TEST_ASSERT_EQUAL(0, g.rec.midiOut.size());
  g.bus.gateOff(PAD1);
  g.run();
  TEST_ASSERT_EQUAL(1, g.rec.midiOut.size());  // no pressure after the note ends
  TEST_ASSERT_TRUE(g.rec.midiOut[0].isNoteOff());
  TEST_ASSERT_EQUAL_UINT8(64, g.rec.midiOut[0].data1);
}

void test_quick_tap_and_retrigger_keep_their_order() {
  Rig g;
  g.bus.gateOn(PAD1, 0.5f, 60);
  g.bus.gateOff(PAD1);  // a tap inside one routing: on, then off
  g.run();
  TEST_ASSERT_TRUE(g.rec.midiOut.front().isNoteOn());
  TEST_ASSERT_TRUE(g.rec.midiOut.back().isNoteOff());
  g.rec.clear();
  g.bus.gateOn(PAD1, 0.5f, 60);
  g.run();
  g.rec.clear();
  g.bus.gateOn(PAD1, 0.5f, 67);  // a retrigger on another note: off 60, then on 67
  g.run();
  TEST_ASSERT_TRUE(g.rec.midiOut[0].isNoteOff());
  TEST_ASSERT_EQUAL_UINT8(60, g.rec.midiOut[0].data1);
  TEST_ASSERT_TRUE(g.rec.midiOut[1].isNoteOn());
  TEST_ASSERT_EQUAL_UINT8(67, g.rec.midiOut[1].data1);
}

void test_joystick_bends_and_modulates_summed() {
  Rig g;
  g.bus.set(JOYX, 0.0f);  // already 0: nothing pending
  g.bus.set(JOYX, -1.0f);
  g.run();
  TEST_ASSERT_EQUAL(1, g.rec.midiOut.size());
  TEST_ASSERT_TRUE(g.rec.midiOut[0].isPitchBend());
  TEST_ASSERT_EQUAL_UINT8(0, g.rec.midiOut[0].data1);
  TEST_ASSERT_EQUAL_UINT8(0, g.rec.midiOut[0].data2);
  g.rec.clear();
  g.bus.set(JOYY, 1.0f);
  g.bus.set(FADER, 0.5f);
  g.run();
  // CC 1 at 127, and the cutoff modulated by +0.25 (joy) then +0.25 + 0.25 (fader).
  TEST_ASSERT_EQUAL_UINT8(1, g.rec.midiOut[0].data1);
  TEST_ASSERT_EQUAL_UINT8(127, g.rec.midiOut[0].data2);
  TEST_ASSERT_EQUAL(2, g.rec.mods.size());
  TEST_ASSERT_EQUAL_HEX16(0x110, g.rec.mods.back().first);
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.5f, g.rec.mods.back().second);
}

void test_encoder_steps_a_control_and_sends_relative_cc() {
  Rig g;
  g.bus.step(ENC, 1);
  g.bus.step(ENC, 2);
  g.run();
  TEST_ASSERT_EQUAL(1, g.rec.steps.size());
  TEST_ASSERT_EQUAL_INT(3, g.rec.steps[0].second);
  TEST_ASSERT_EQUAL(1, g.rec.midiOut.size());
  TEST_ASSERT_EQUAL_UINT8(20, g.rec.midiOut[0].data1);
  TEST_ASSERT_EQUAL_UINT8(67, g.rec.midiOut[0].data2);
  TEST_ASSERT_EQUAL_UINT8(2, g.rec.midiOut[0].channel());
  g.rec.clear();
  g.run();  // nothing pending: nothing sent
  TEST_ASSERT_EQUAL(0, g.rec.steps.size() + g.rec.midiOut.size());
}

void test_nrpn_and_control_targets() {
  Rig g;
  g.table.set(g.table.size(), Route{FADER, T_NRPN, 0x0102, 5});
  g.table.set(g.table.size(), Route{PUSH, T_CONTROL, 0x002, 1, 0.2f, 0.9f});
  g.run();  // the table changed: values go out again
  g.rec.clear();
  g.bus.set(FADER, 1.0f);
  g.bus.gateOn(PUSH, 1.0f, 0);
  g.run();
  std::vector<uint8_t> nrpn;
  for (auto& m : g.rec.midiOut) if (m.isCc() && m.channel() == 5) { nrpn.push_back(m.data1); nrpn.push_back(m.data2); }
  const uint8_t want[] = {99, 2, 98, 2, 6, 127, 38, 127};
  TEST_ASSERT_EQUAL(8, nrpn.size());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(want, nrpn.data(), 8);
  TEST_ASSERT_EQUAL(1, g.rec.sets.size());
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.9f, g.rec.sets[0].second);
  g.rec.clear();
  g.bus.gateOff(PUSH);
  g.run();
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.2f, g.rec.sets[0].second);
}

void test_table_change_releases_notes_and_modulation() {
  Rig g;
  g.bus.gateOn(PAD1, 0.5f, 62);
  g.bus.set(FADER, 1.0f);
  g.run();
  g.rec.clear();
  g.table.reset();
  g.run();
  bool off = false;
  for (auto& m : g.rec.midiOut) off |= m.isNoteOff() && m.data1 == 62;
  TEST_ASSERT_TRUE(off);
  TEST_ASSERT_TRUE(g.rec.mods.size() >= 2);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, g.rec.mods.front().second);
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.5f, g.rec.mods.back().second);  // the fader's route, resent
}

void test_disabled_route_is_silent() {
  Rig g;
  Route r = g.table.at(2);  // the bend
  r.flags = 0;
  g.table.set(2, r);
  g.run();
  g.rec.clear();
  g.bus.set(JOYX, 0.7f);
  g.run();
  TEST_ASSERT_EQUAL(0, g.rec.midiOut.size());
}

// ---------------------------------------------------------------- manifest and SysEx

void test_manifest_has_inputs_and_routes() {
  ControlTable t(DEV);
  TEST_ASSERT_EQUAL_INT(-1, t.firstProblem());
  std::string m;
  t.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"inputs\":[{\"id\":\"pad.1\",\"label\":\"Pad 1\",\"kind\":\"pad\"}") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("{\"source\":\"pad.1\",\"target\":\"note\",\"channel\":1,\"number\":\"signal\",\"lo\":0,\"hi\":1}") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("{\"source\":\"joy.y\",\"target\":\"mod\",\"control\":\"synth.cutoff\",\"number\":272,\"lo\":-0.25,\"hi\":0.25}") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("{\"source\":\"joy.x\",\"target\":\"bend\",\"channel\":1,\"lo\":0,\"hi\":1}") != std::string::npos);
  TEST_ASSERT_EQUAL('}', m.back());
  TEST_ASSERT_EQUAL(m.size(), t.manifestLength());
}

struct Out : MidiOut {
  std::vector<std::vector<uint8_t>> msgs;
  void writeRaw(const uint8_t* d, size_t n, bool) override { msgs.emplace_back(d, d + n); }
};
struct Host : ControlHost {
  float v[3] = {0.8f, 0.5f, 0};
  bool stored = false;
  float get(uint16_t i) override { return v[i]; }
  void set(uint16_t i, float x) override { v[i] = x; }
  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
  bool storeRoutes() override { return stored = true; }
};

static std::vector<uint8_t> sx(uint8_t cmd, std::vector<uint8_t> body = {}) {
  std::vector<uint8_t> m = {0xF0, 0x7D, 0x6D, 0x63, cmd};
  m.insert(m.end(), body.begin(), body.end());
  m.push_back(0xF7);
  return m;
}

void test_sysex_routes() {
  ControlTable t(DEV);
  Host h;
  ControlProtocol p(t, h);
  Out out;
  auto q = sx(proto::ROUTES_REQ);
  p.handleSysEx(q.data(), q.size(), out);
  TEST_ASSERT_EQUAL_HEX8(proto::NAK, out.msgs.back()[4]);  // no table handed over yet

  RouteTable rt{INPUTS, NIN, ROUTES, 8};
  p.setRoutes(&rt);
  out.msgs.clear();
  p.handleSysEx(q.data(), q.size(), out);
  TEST_ASSERT_EQUAL(1, out.msgs.size());
  auto& r = out.msgs[0];
  TEST_ASSERT_EQUAL_HEX8(proto::ROUTES, r[4]);
  TEST_ASSERT_EQUAL_UINT8(0, r[5]);  // first
  TEST_ASSERT_EQUAL_UINT8(1, r[6]);  // last
  TEST_ASSERT_EQUAL_UINT8(8, r[7]);
  TEST_ASSERT_EQUAL(8 + 8 * ROUTE_BYTES + 1, r.size());
  Route d;
  TEST_ASSERT_TRUE(decode(r.data() + 8 + 3 * ROUTE_BYTES, d));
  TEST_ASSERT_EQUAL_UINT8(T_CC, d.target);

  // Set route 0 to CC 74 from the fader, then remove route 1.
  uint8_t b[ROUTE_BYTES];
  encode(Route{FADER, T_CC, 74, 1}, b);
  std::vector<uint8_t> body = {0};
  body.insert(body.end(), b, b + ROUTE_BYTES);
  auto s = sx(proto::ROUTE_SET, body);
  p.handleSysEx(s.data(), s.size(), out);
  TEST_ASSERT_EQUAL_HEX8(proto::ACK, out.msgs.back()[4]);
  TEST_ASSERT_EQUAL_UINT16(74, rt.at(0).number);
  encode(Route{}, b);
  body = {1};
  body.insert(body.end(), b, b + ROUTE_BYTES);
  s = sx(proto::ROUTE_SET, body);
  p.handleSysEx(s.data(), s.size(), out);
  TEST_ASSERT_EQUAL_HEX8(proto::ACK, out.msgs.back()[4]);
  TEST_ASSERT_EQUAL_UINT8(7, rt.size());
  body[0] = 40;  // out of range
  encode(Route{FADER, T_CC, 74, 1}, b);
  std::copy(b, b + ROUTE_BYTES, body.begin() + 1);
  s = sx(proto::ROUTE_SET, body);
  p.handleSysEx(s.data(), s.size(), out);
  TEST_ASSERT_EQUAL_HEX8(proto::NAK, out.msgs.back()[4]);

  auto st = sx(proto::ROUTES_STORE);
  p.handleSysEx(st.data(), st.size(), out);
  TEST_ASSERT_TRUE(h.stored);
  TEST_ASSERT_EQUAL_HEX8(proto::ACK, out.msgs.back()[4]);
  auto df = sx(proto::ROUTES_DEFAULT);
  p.handleSysEx(df.data(), df.size(), out);
  TEST_ASSERT_EQUAL_UINT8(8, rt.size());
}

void test_routes_list_in_parts() {
  ControlTable t(DEV);
  Host h;
  ControlProtocol p(t, h);
  Out out;
  RouteTable rt{INPUTS, NIN, nullptr, 0};
  p.setRoutes(&rt);
  auto q = sx(proto::ROUTES_REQ);
  p.handleSysEx(q.data(), q.size(), out);
  TEST_ASSERT_EQUAL(1, out.msgs.size());  // empty: one part, count 0
  TEST_ASSERT_EQUAL_UINT8(0, out.msgs[0][7]);
  for (uint8_t i = 0; i < 20; ++i) rt.set(i, Route{FADER, T_CC, i, 1});
  out.msgs.clear();
  p.handleSysEx(q.data(), q.size(), out);
  TEST_ASSERT_EQUAL(2, out.msgs.size());
  TEST_ASSERT_EQUAL_UINT8(16, out.msgs[0][7]);
  TEST_ASSERT_EQUAL_UINT8(0, out.msgs[0][6]);
  TEST_ASSERT_EQUAL_UINT8(16, out.msgs[1][5]);
  TEST_ASSERT_EQUAL_UINT8(4, out.msgs[1][7]);
  TEST_ASSERT_EQUAL_UINT8(1, out.msgs[1][6]);
  for (auto& m : out.msgs) TEST_ASSERT_TRUE(m.size() <= SysExWriter::CAP);
}


// ---------------------------------------------------------------- the light's frame (FRAME?, 50)

struct Frames : FrameSource {
  int w, h;
  std::vector<uint8_t> px;
  uint32_t t = 1000;
  Frames(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_ * h_ * 3)) {
    for (size_t i = 0; i < px.size(); ++i) px[i] = static_cast<uint8_t>(i * 37 + 200);
  }
  int width() const override { return w; }
  int height() const override { return h; }
  const uint8_t* rgb() const override { return px.data(); }
  uint32_t nowMs() const override { return t; }
};

// What a FRAME reply's packed bytes hold.
static std::vector<uint8_t> unpacked(const std::vector<uint8_t>& m, size_t from) {
  std::vector<uint8_t> out;
  for (size_t i = from; i < m.size() - 1;) {
    const uint8_t top = m[i++];
    for (int j = 0; j < 7 && i < m.size() - 1; ++j) out.push_back(static_cast<uint8_t>(m[i++] | (((top >> j) & 1) << 7)));
  }
  return out;
}

void test_frame_read_in_parts_on_the_config_port_only() {
  ControlTable t(DEV);
  Host h;
  ControlProtocol p(t, h);
  Out out;
  auto q = sx(proto::FRAME_REQ);
  p.setConfigPort(1);
  p.handleSysEx(q.data(), q.size(), out, 1);
  TEST_ASSERT_EQUAL_HEX8(proto::NAK, out.msgs.back()[4]);  // no light handed over
  TEST_ASSERT_EQUAL_UINT8(proto::NAK_UNKNOWN, out.msgs.back()[6]);

  Frames f(16, 16);
  p.setFrames(&f);
  out.msgs.clear();
  p.handleSysEx(q.data(), q.size(), out, 0);  // the music port
  TEST_ASSERT_EQUAL_UINT8(proto::NAK_PORT, out.msgs.back()[6]);

  out.msgs.clear();
  p.handleSysEx(q.data(), q.size(), out, 1);
  TEST_ASSERT_EQUAL(6, out.msgs.size());  // 16 rows of 48 bytes, 3 to a part
  std::vector<uint8_t> all;
  for (size_t k = 0; k < out.msgs.size(); ++k) {
    const auto& m = out.msgs[k];
    TEST_ASSERT_TRUE(m.size() <= 256);
    TEST_ASSERT_EQUAL_HEX8(proto::FRAME, m[4]);
    TEST_ASSERT_EQUAL_UINT16(16, rd14(&m[5]));
    TEST_ASSERT_EQUAL_UINT16(16, rd14(&m[7]));
    TEST_ASSERT_EQUAL_UINT16(k * 3, rd14(&m[9]));
    TEST_ASSERT_EQUAL_UINT8(k == 5 ? 1 : 3, m[11]);
    TEST_ASSERT_EQUAL_UINT8(k == 5 ? 1 : 0, m[12]);
    for (size_t i = 5; i < m.size() - 1; ++i) TEST_ASSERT_EQUAL_UINT8(0, m[i] & 0x80);
    auto b = unpacked(m, 13);
    all.insert(all.end(), b.begin(), b.end());
  }
  TEST_ASSERT_EQUAL(f.px.size(), all.size());
  TEST_ASSERT_EQUAL_UINT8_ARRAY(f.px.data(), all.data(), all.size());

  // at most 15 a second
  out.msgs.clear();
  f.t += 30;
  p.handleSysEx(q.data(), q.size(), out, 1);
  TEST_ASSERT_EQUAL(1, out.msgs.size());
  TEST_ASSERT_EQUAL_UINT8(proto::NAK_BUSY, out.msgs.back()[6]);
  f.t += 40;
  out.msgs.clear();
  p.handleSysEx(q.data(), q.size(), out, 1);
  TEST_ASSERT_EQUAL_HEX8(proto::FRAME, out.msgs[0][4]);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_map_value_and_curves);
  RUN_TEST(test_route_bytes_round_trip);
  RUN_TEST(test_table_edit_save_load);
  RUN_TEST(test_pad_plays_a_note_with_pressure);
  RUN_TEST(test_quick_tap_and_retrigger_keep_their_order);
  RUN_TEST(test_joystick_bends_and_modulates_summed);
  RUN_TEST(test_encoder_steps_a_control_and_sends_relative_cc);
  RUN_TEST(test_nrpn_and_control_targets);
  RUN_TEST(test_table_change_releases_notes_and_modulation);
  RUN_TEST(test_disabled_route_is_silent);
  RUN_TEST(test_manifest_has_inputs_and_routes);
  RUN_TEST(test_sysex_routes);
  RUN_TEST(test_routes_list_in_parts);
  RUN_TEST(test_frame_read_in_parts_on_the_config_port_only);
  return UNITY_END();
}
