#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/ota/receiver.h>
#include <microcell/setup_sysex.h>

using namespace mc;

void setUp() {}
void tearDown() {}

struct Capture : MidiOut {
  std::vector<std::vector<uint8_t>> sent;
  void writeRaw(const uint8_t* d, size_t n, bool = true) override { sent.emplace_back(d, d + n); }
};

struct FakePort : SetupPort {
  setup::About a;
  setup::Net n;
  std::string host = "chipcell", network = "home", password = "secret12";
  int sets = 0;
  setup::About about() override { return a; }
  setup::Net net() override {
    n.host = host.c_str();
    n.network = network.c_str();
    return n;
  }
  bool setNet(const char* h, const char* nw, const char* pw) override {
    ++sets;
    if (*h) host = h;
    if (*nw) { network = nw; password = pw; }
    else if (*pw) password = pw;
    return true;
  }
};

static std::vector<uint8_t> msg(uint8_t cmd, const std::vector<uint8_t>& payload = {}) {
  std::vector<uint8_t> m = {0xF0, 0x7D, 0x6D, 0x63, cmd};
  m.insert(m.end(), payload.begin(), payload.end());
  m.push_back(0xF7);
  return m;
}

static std::vector<uint8_t> packed(const std::string& s) {
  uint8_t buf[256];
  const size_t n = ota::pack7(reinterpret_cast<const uint8_t*>(s.data()), s.size(), buf, sizeof(buf));
  return std::vector<uint8_t>(buf, buf + n);
}

static std::vector<std::string> unpackStrings(const uint8_t* p, size_t n) {
  uint8_t buf[256];
  const size_t k = ota::unpack7(p, n, buf, sizeof(buf));
  std::vector<std::string> out;
  std::string s;
  for (size_t i = 0; i < k; ++i) {
    if (buf[i] == 0) { out.push_back(s); s.clear(); }
    else s += static_cast<char>(buf[i]);
  }
  return out;
}

static const Control CTL[] = {{"a", "A", "G", 0, CtlType::Int, 0, 1, 0, 1, CTL_NO_CC, 0, nullptr, 0, ""}};
static const DeviceDecl DEV = {"chipcell", "ChipCell", "0.0.1", 2, CTL, 1, nullptr, 0, {0, 0, false}};

struct Host : ControlHost {
  float get(uint16_t) override { return 0; }
  void set(uint16_t, float) override {}
  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
};

struct Rig {
  ControlTable table{DEV};
  Host host;
  ControlProtocol proto{table, host};
  FakePort port;
  SetupSysEx ext{port};
  Capture out;
  Rig() {
    proto.setConfigPort(1);
    proto.addExtension(&ext);
  }
  const std::vector<uint8_t>& send(const std::vector<uint8_t>& m, uint8_t on = 1) {
    out.sent.clear();
    proto.handleSysEx(m.data(), m.size(), out, on);
    TEST_ASSERT_EQUAL_UINT32(1, out.sent.size());
    return out.sent[0];
  }
};

void test_about_says_chip_flash_and_mac() {
  Rig r;
  r.port.a.chip = 9;
  r.port.a.revision = 2;
  r.port.a.flash = 4u * 1024 * 1024;
  const uint8_t mac[6] = {0xDC, 0x54, 0x75, 0xC1, 0x02, 0xFF};
  std::memcpy(r.port.a.mac, mac, 6);
  const auto& m = r.send(msg(setup::ABOUT_REQ));
  TEST_ASSERT_EQUAL_UINT8(setup::ABOUT, m[4]);
  TEST_ASSERT_EQUAL_UINT8(9, m[5]);
  TEST_ASSERT_EQUAL_UINT16(2, rd14(&m[6]));
  TEST_ASSERT_EQUAL_UINT32(4u * 1024 * 1024, ota::rd32(&m[8]));
  uint8_t back[6];
  TEST_ASSERT_EQUAL_UINT32(6, ota::unpack7(&m[13], 7, back, sizeof(back)));
  TEST_ASSERT_EQUAL_MEMORY(mac, back, 6);
  TEST_ASSERT_EQUAL_UINT8(0xF7, m[20]);
}

void test_net_says_state_signal_and_names() {
  Rig r;
  r.port.n.state = setup::NetState::Joined;
  r.port.n.rssi = -58;
  r.port.n.joined = "home";
  r.port.n.ip = "192.168.1.23";
  const auto& m = r.send(msg(setup::NET_REQ), 0); // asked on any port: it only reads
  TEST_ASSERT_EQUAL_UINT8(setup::NET, m[4]);
  TEST_ASSERT_EQUAL_UINT8(2, m[5]);
  TEST_ASSERT_EQUAL_UINT8(58, m[6]);
  const auto s = unpackStrings(&m[7], m.size() - 8);
  TEST_ASSERT_EQUAL_UINT32(4, s.size());
  TEST_ASSERT_EQUAL_STRING("chipcell", s[0].c_str());
  TEST_ASSERT_EQUAL_STRING("home", s[1].c_str());
  TEST_ASSERT_EQUAL_STRING("home", s[2].c_str());
  TEST_ASSERT_EQUAL_STRING("192.168.1.23", s[3].c_str());
}

void test_net_set_keeps_what_is_empty() {
  Rig r;
  auto m = r.send(msg(setup::NET_SET, packed(std::string("studio-cell\0", 12) + std::string("\0", 1) + std::string("\0", 1))));
  TEST_ASSERT_EQUAL_UINT8(proto::ACK, m[4]);
  TEST_ASSERT_EQUAL_UINT8(setup::NET_SET, m[5]);
  TEST_ASSERT_EQUAL_STRING("studio-cell", r.port.host.c_str());
  TEST_ASSERT_EQUAL_STRING("home", r.port.network.c_str());
  TEST_ASSERT_EQUAL_STRING("secret12", r.port.password.c_str());

  // a network and a password with bytes past 7 bits (UTF-8) come through whole
  const std::string net = "Caf\xC3\xA9 5G", pw = "p\xC3\xA4ssword!";
  m = r.send(msg(setup::NET_SET, packed(std::string("\0", 1) + net + std::string("\0", 1) + pw + std::string("\0", 1))));
  TEST_ASSERT_EQUAL_UINT8(proto::ACK, m[4]);
  TEST_ASSERT_EQUAL_STRING(net.c_str(), r.port.network.c_str());
  TEST_ASSERT_EQUAL_STRING(pw.c_str(), r.port.password.c_str());
}

void test_net_set_refuses_bad_names_and_other_ports() {
  Rig r;
  const auto z = std::string("\0", 1);
  for (const std::string& bad : {std::string("Chip Cell"), std::string("-cell"), std::string("cell-"), std::string(32, 'a')}) {
    const auto& m = r.send(msg(setup::NET_SET, packed(bad + z + z + z)));
    TEST_ASSERT_EQUAL_UINT8(proto::NAK, m[4]);
    TEST_ASSERT_EQUAL_UINT8(proto::NAK_RANGE, m[6]);
  }
  auto m = r.send(msg(setup::NET_SET, packed(z + "home" + z + "short" + z))); // under WPA2's 8
  TEST_ASSERT_EQUAL_UINT8(proto::NAK_RANGE, m[6]);
  m = r.send(msg(setup::NET_SET, packed("cell" + z + "home")));               // fields missing
  TEST_ASSERT_EQUAL_UINT8(proto::NAK_RANGE, m[6]);
  m = r.send(msg(setup::NET_SET, packed("cell" + z + z + z)), 0);              // not the configuration port
  TEST_ASSERT_EQUAL_UINT8(proto::NAK_PORT, m[6]);
  TEST_ASSERT_EQUAL_INT(0, r.port.sets);
}

void test_extensions_side_by_side() {
  // the updates' receiver and setup both answer through one protocol
  struct Flash : ota::Flash {
    uint32_t slotSize() override { return 1024; }
    bool begin(uint32_t) override { return true; }
    bool write(const uint8_t*, size_t) override { return true; }
    bool finish() override { return true; }
    void abort() override {}
  } flash;
  struct Yes : ota::Verifier {
    bool verify(const uint8_t[32], const uint8_t[64]) override { return true; }
  } yes;
  Rig r;
  ota::Receiver rx(flash, yes, "chipcell", 2, 9);
  r.proto.addExtension(&rx);
  TEST_ASSERT_EQUAL_UINT8(ota::cmd::STATUS, r.send(msg(ota::cmd::STATUS_REQ))[4]);
  TEST_ASSERT_EQUAL_UINT8(setup::NET, r.send(msg(setup::NET_REQ))[4]);
  TEST_ASSERT_EQUAL_UINT8(proto::NAK, r.send(msg(0x66))[4]); // past both
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_about_says_chip_flash_and_mac);
  RUN_TEST(test_net_says_state_signal_and_names);
  RUN_TEST(test_net_set_keeps_what_is_empty);
  RUN_TEST(test_net_set_refuses_bad_names_and_other_ports);
  RUN_TEST(test_extensions_side_by_side);
  return UNITY_END();
}
