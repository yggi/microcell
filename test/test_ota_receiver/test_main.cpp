#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include <microcell/controls.h>
#include <microcell/control_protocol.h>
#include <microcell/ota/receiver.h>
#include <microcell/ota/sha256.h>

using namespace mc::ota;

void setUp() {}
void tearDown() {}

// ---- SHA-256 against FIPS 180-4's examples ----------------------------------------------------

static std::string hex(const uint8_t* b, size_t n) {
  static const char* H = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) { s += H[b[i] >> 4]; s += H[b[i] & 15]; }
  return s;
}

static std::string sha(const std::string& m, size_t piece = 0) {
  Sha256 h;
  if (!piece) piece = m.size() ? m.size() : 1;
  for (size_t i = 0; i < m.size(); i += piece)
    h.update(reinterpret_cast<const uint8_t*>(m.data()) + i, std::min(piece, m.size() - i));
  uint8_t out[32];
  h.finish(out);
  return hex(out, 32);
}

void test_sha256_vectors() {
  TEST_ASSERT_EQUAL_STRING("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", sha("").c_str());
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", sha("abc").c_str());
  const std::string two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  TEST_ASSERT_EQUAL_STRING("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", sha(two).c_str());
  TEST_ASSERT_EQUAL_STRING("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", sha(two, 5).c_str());
  const std::string million(1000000, 'a');
  TEST_ASSERT_EQUAL_STRING("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", sha(million, 98).c_str());
}

// ---- packing --------------------------------------------------------------------------------------

void test_pack7_round_trips_every_length() {
  for (size_t n = 1; n <= CHUNK; ++n) {
    uint8_t in[CHUNK], packed[128], out[CHUNK];
    for (size_t i = 0; i < n; ++i) in[i] = static_cast<uint8_t>(i * 37 + 200);
    const size_t p = pack7(in, n, packed, sizeof(packed));
    TEST_ASSERT_EQUAL_UINT32(n + (n + 6) / 7, p);
    for (size_t i = 0; i < p; ++i) TEST_ASSERT_EQUAL_UINT8(0, packed[i] & 0x80);
    TEST_ASSERT_EQUAL_UINT32(n, unpack7(packed, p, out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY(in, out, n);
  }
  uint8_t in[CHUNK] = {}, packed[128];
  TEST_ASSERT_TRUE(pack7(in, CHUNK, packed, sizeof(packed)) <= 112); // fits a 128-byte SysEx
}

// ---- the tag -------------------------------------------------------------------------------------

void test_tag_found_across_pieces_and_only_whole() {
  const char img[] = "xxMCIMG1MCIMG1:chipcell\0yy";
  TagScanner t;
  t.reset();
  for (size_t i = 0; i < sizeof(img); ++i) t.feed(reinterpret_cast<const uint8_t*>(img) + i, 1);
  TEST_ASSERT_TRUE(t.is("chipcell"));
  TEST_ASSERT_FALSE(t.is("chromafield"));
  TEST_ASSERT_FALSE(t.is("chip"));
  TagScanner e;
  e.reset();
  const char none[] = "MCIMG1:\0MCIMG1:";
  e.feed(reinterpret_cast<const uint8_t*>(none), sizeof(none));
  TEST_ASSERT_FALSE(e.isFound());
}

// ---- the receiver --------------------------------------------------------------------------------

struct FakeFlash : Flash {
  std::vector<uint8_t> slot;
  uint32_t cap = 4096;
  bool begun = false, finished = false, aborted = false, refuse = false;
  uint32_t slotSize() override { return cap; }
  bool begin(uint32_t) override { slot.clear(); begun = true; aborted = false; return !refuse; }
  bool write(const uint8_t* d, size_t n) override { slot.insert(slot.end(), d, d + n); return true; }
  bool finish() override { finished = true; return true; }
  void abort() override { aborted = true; begun = false; }
};

struct FakeVerifier : Verifier {
  // "Signed" means the signature is the hash twice.
  bool verify(const uint8_t h[32], const uint8_t s[64]) override { return !memcmp(h, s, 32) && !memcmp(h, s + 32, 32); }
};

struct Out : mc::MidiOut {
  std::vector<std::vector<uint8_t>> msgs;
  void writeRaw(const uint8_t* d, size_t n, bool = true) override { msgs.emplace_back(d, d + n); }
};

static const mc::Control CTL[] = {
    {"a", "A", "G", 0, mc::CtlType::Int, 0, 1, 0, 1, mc::CTL_NO_CC, 0, nullptr, 0, ""},
};
static const mc::DeviceDecl DEV = {"chipcell", "ChipCell", "0.1.0", 0x02, CTL, 1, nullptr, 0, {0, 0, false}};

struct Rig {
  FakeFlash flash;
  FakeVerifier verifier;
  Receiver rx{flash, verifier, "chipcell", 2, 9};
  mc::ControlTable table{DEV};
  struct Host : mc::ControlHost {
    float get(uint16_t) override { return 0; }
    void set(uint16_t, float) override {}
    bool recall(uint8_t, uint8_t) override { return false; }
    uint8_t slotCount(uint8_t) override { return 0; }
    const char* slotName(uint8_t, uint8_t) override { return ""; }
    bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
  } host;
  mc::ControlProtocol proto{table, host};
  Out out;
  Rig() {
    proto.setConfigPort(1);
    proto.setExtension(&rx);
  }
  // Sent on port 1 (the configuration port) unless said otherwise; the last reply.
  std::vector<uint8_t> send(uint8_t c, const std::vector<uint8_t>& payload, uint8_t port = 1) {
    std::vector<uint8_t> m = {0xF0, 0x7D, 0x6D, 0x63, c};
    m.insert(m.end(), payload.begin(), payload.end());
    m.push_back(0xF7);
    TEST_ASSERT_TRUE(m.size() <= mc::SysExAssembler::CAP);
    out.msgs.clear();
    proto.handleSysEx(m.data(), m.size(), out, port);
    TEST_ASSERT_EQUAL_UINT32(1, out.msgs.size());
    return out.msgs.back();
  }
};

static std::vector<uint8_t> image(size_t n, const char* device = "chipcell", uint16_t chip = 9) {
  std::vector<uint8_t> b(n);
  for (size_t i = 0; i < n; ++i) b[i] = static_cast<uint8_t>(i * 131 + 7);
  b[0] = 0xE9;
  b[12] = chip & 0xFF;
  b[13] = chip >> 8;
  if (device) {
    std::string tag = std::string("MCIMG1:") + device;
    memcpy(&b[n / 2], tag.c_str(), tag.size() + 1);
  }
  return b;
}

static void digest(const std::vector<uint8_t>& img, uint8_t out[32]) {
  Sha256 h;
  h.update(img.data(), img.size());
  h.finish(out);
}

static std::vector<uint8_t> u32(uint32_t v) {
  return {uint8_t((v >> 28) & 0x0F), uint8_t((v >> 21) & 0x7F), uint8_t((v >> 14) & 0x7F), uint8_t((v >> 7) & 0x7F), uint8_t(v & 0x7F)};
}
static std::vector<uint8_t> u21(uint32_t v) { return {uint8_t((v >> 14) & 0x7F), uint8_t((v >> 7) & 0x7F), uint8_t(v & 0x7F)}; }
static std::vector<uint8_t> packed(const uint8_t* d, size_t n) {
  std::vector<uint8_t> o(n + (n + 6) / 7);
  o.resize(pack7(d, n, o.data(), o.size()));
  return o;
}

static std::vector<uint8_t> beginMsg(const std::vector<uint8_t>& img, uint8_t model = 2) {
  uint8_t h[32];
  digest(img, h);
  auto m = u32(static_cast<uint32_t>(img.size()));
  m.push_back(model);
  auto p = packed(h, 32);
  m.insert(m.end(), p.begin(), p.end());
  return m;
}

static std::vector<uint8_t> dataMsg(const std::vector<uint8_t>& img, uint32_t seq) {
  auto m = u21(seq);
  const size_t at = seq * CHUNK, n = std::min(CHUNK, img.size() - at);
  auto p = packed(img.data() + at, n);
  m.insert(m.end(), p.begin(), p.end());
  return m;
}

static std::vector<uint8_t> endMsg(const std::vector<uint8_t>& img, bool good = true) {
  uint8_t sig[64];
  digest(img, sig);
  memcpy(sig + 32, sig, 32);
  if (!good) sig[40] ^= 1;
  return packed(sig, 64);
}

static void expectAck(const std::vector<uint8_t>& r, uint8_t c) {
  TEST_ASSERT_EQUAL_UINT8(mc::proto::ACK, r[4]);
  TEST_ASSERT_EQUAL_UINT8(c, r[5]);
}
static void expectNak(const std::vector<uint8_t>& r, uint8_t c, uint8_t reason) {
  TEST_ASSERT_EQUAL_UINT8(mc::proto::NAK, r[4]);
  TEST_ASSERT_EQUAL_UINT8(c, r[5]);
  TEST_ASSERT_EQUAL_UINT8(reason, r[6]);
}

static void stream(Rig& g, const std::vector<uint8_t>& img) {
  const uint32_t chunks = static_cast<uint32_t>((img.size() + CHUNK - 1) / CHUNK);
  for (uint32_t s = 0; s < chunks; ++s) {
    auto r = g.send(cmd::DATA, dataMsg(img, s));
    TEST_ASSERT_EQUAL_UINT8(cmd::DATA_ACK, r[4]);
    TEST_ASSERT_EQUAL_UINT32(s + 1, rd21(&r[5]));
  }
}

void test_a_whole_update_is_written_checked_and_booted() {
  Rig g;
  auto img = image(1000);
  expectAck(g.send(cmd::BEGIN, beginMsg(img)), cmd::BEGIN);
  stream(g, img);
  expectAck(g.send(cmd::END, endMsg(img)), cmd::END);
  TEST_ASSERT_TRUE(g.flash.finished);
  TEST_ASSERT_TRUE(g.flash.slot == img);
  TEST_ASSERT_TRUE(g.rx.takeReboot());
  TEST_ASSERT_FALSE(g.rx.takeReboot());
  expectNak(g.send(cmd::BEGIN, beginMsg(img)), cmd::BEGIN, R_STATE); // until it reboots
}

void test_only_on_the_configuration_port() {
  Rig g;
  auto img = image(1000);
  expectNak(g.send(cmd::BEGIN, beginMsg(img), 0), cmd::BEGIN, R_PORT);
  expectNak(g.send(cmd::BEGIN, beginMsg(img), 0xFF), cmd::BEGIN, R_PORT);
  expectNak(g.send(cmd::BOOTLOADER, {}, 0x80), cmd::BOOTLOADER, R_PORT);
  TEST_ASSERT_FALSE(g.flash.begun);
}

void test_another_model_or_too_big_is_refused_before_erasing() {
  Rig g;
  expectNak(g.send(cmd::BEGIN, beginMsg(image(1000), 1)), cmd::BEGIN, R_MODEL);
  expectNak(g.send(cmd::BEGIN, beginMsg(image(4097))), cmd::BEGIN, R_SIZE);
  TEST_ASSERT_FALSE(g.flash.begun);
}

void test_an_image_for_another_chip_stops_at_its_first_chunk() {
  Rig g;
  auto img = image(1000, "chipcell", 5);
  expectAck(g.send(cmd::BEGIN, beginMsg(img)), cmd::BEGIN);
  expectNak(g.send(cmd::DATA, dataMsg(img, 0)), cmd::DATA, R_IMAGE);
  TEST_ASSERT_TRUE(g.flash.aborted);
  TEST_ASSERT_EQUAL(Receiver::IDLE, g.rx.currentState());
}

void test_out_of_order_chunk_names_the_one_expected_and_resumes() {
  Rig g;
  auto img = image(1000);
  expectAck(g.send(cmd::BEGIN, beginMsg(img)), cmd::BEGIN);
  g.send(cmd::DATA, dataMsg(img, 0));
  auto r = g.send(cmd::DATA, dataMsg(img, 2));
  expectNak(r, cmd::DATA, R_SEQ);
  TEST_ASSERT_EQUAL_UINT32(1, rd21(&r[7]));
  for (uint32_t s = 1; s * CHUNK < img.size(); ++s) g.send(cmd::DATA, dataMsg(img, s));
  expectAck(g.send(cmd::END, endMsg(img)), cmd::END);
}

void test_another_devices_firmware_is_refused_at_the_end() {
  Rig g;
  auto img = image(1000, "chromafield");
  g.send(cmd::BEGIN, beginMsg(img));
  stream(g, img);
  expectNak(g.send(cmd::END, endMsg(img)), cmd::END, R_DEVICE);
  TEST_ASSERT_FALSE(g.flash.finished);
  TEST_ASSERT_TRUE(g.flash.aborted);
  auto untagged = image(1000, nullptr);
  g.send(cmd::BEGIN, beginMsg(untagged));
  stream(g, untagged);
  expectNak(g.send(cmd::END, endMsg(untagged)), cmd::END, R_DEVICE);
}

void test_a_bad_signature_or_hash_is_refused() {
  Rig g;
  auto img = image(1000);
  g.send(cmd::BEGIN, beginMsg(img));
  stream(g, img);
  expectNak(g.send(cmd::END, endMsg(img, false)), cmd::END, R_SIGNATURE);
  TEST_ASSERT_FALSE(g.flash.finished);

  auto other = img;
  other[500] ^= 0xFF;
  g.send(cmd::BEGIN, beginMsg(img)); // announces img's hash, sends other
  stream(g, other);
  expectNak(g.send(cmd::END, endMsg(other)), cmd::END, R_HASH);
}

void test_a_short_image_is_refused() {
  Rig g;
  auto img = image(1000);
  g.send(cmd::BEGIN, beginMsg(img));
  g.send(cmd::DATA, dataMsg(img, 0));
  expectNak(g.send(cmd::END, endMsg(img)), cmd::END, R_SIZE);
}

void test_abort_and_idle_timeout_release_the_slot() {
  Rig g;
  auto img = image(1000);
  g.send(cmd::BEGIN, beginMsg(img));
  expectAck(g.send(cmd::ABORT, {}), cmd::ABORT);
  TEST_ASSERT_TRUE(g.flash.aborted);
  expectAck(g.send(cmd::BEGIN, beginMsg(img)), cmd::BEGIN);
  g.rx.tick(1000);
  g.rx.tick(1000 + IDLE_MS - 1);
  TEST_ASSERT_EQUAL(Receiver::RECEIVING, g.rx.currentState());
  g.rx.tick(1000 + IDLE_MS + 1);
  TEST_ASSERT_EQUAL(Receiver::IDLE, g.rx.currentState());
}

void test_status_confirm_and_bootloader() {
  Rig g;
  g.rx.setPending(true);
  g.rx.setVersion("0.2.0");
  auto r = g.send(cmd::STATUS_REQ, {});
  TEST_ASSERT_EQUAL_UINT8(cmd::STATUS, r[4]);
  TEST_ASSERT_EQUAL_UINT8(Receiver::IDLE, r[5]);
  TEST_ASSERT_EQUAL_UINT8(1, r[6]);
  TEST_ASSERT_EQUAL_UINT8(2, r[7]);
  TEST_ASSERT_EQUAL_UINT32(4096, rd32(&r[18]));
  std::string tail(r.begin() + 26, r.end() - 1);
  TEST_ASSERT_EQUAL_STRING_LEN("chipcell\0" "0.2.0\0", tail.data(), 15);
  expectAck(g.send(cmd::CONFIRM, {}), cmd::CONFIRM);
  TEST_ASSERT_TRUE(g.rx.takeConfirm());
  TEST_ASSERT_FALSE(g.rx.takeConfirm());
  expectAck(g.send(cmd::BOOTLOADER, {}), cmd::BOOTLOADER);
  TEST_ASSERT_TRUE(g.rx.takeBootloader());
}

void test_without_a_receiver_update_commands_are_unknown() {
  Rig g;
  g.proto.setExtension(nullptr);
  expectNak(g.send(cmd::BEGIN, beginMsg(image(1000))), cmd::BEGIN, mc::proto::NAK_UNKNOWN);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha256_vectors);
  RUN_TEST(test_pack7_round_trips_every_length);
  RUN_TEST(test_tag_found_across_pieces_and_only_whole);
  RUN_TEST(test_a_whole_update_is_written_checked_and_booted);
  RUN_TEST(test_only_on_the_configuration_port);
  RUN_TEST(test_another_model_or_too_big_is_refused_before_erasing);
  RUN_TEST(test_an_image_for_another_chip_stops_at_its_first_chunk);
  RUN_TEST(test_out_of_order_chunk_names_the_one_expected_and_resumes);
  RUN_TEST(test_another_devices_firmware_is_refused_at_the_end);
  RUN_TEST(test_a_bad_signature_or_hash_is_refused);
  RUN_TEST(test_a_short_image_is_refused);
  RUN_TEST(test_abort_and_idle_timeout_release_the_slot);
  RUN_TEST(test_status_confirm_and_bootloader);
  RUN_TEST(test_without_a_receiver_update_commands_are_unknown);
  return UNITY_END();
}
