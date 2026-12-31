// A device's library of cells pieces over SysEx (cells/library.h): a seed instrument sent as cell-universe sends it, what
// is refused and why, the slots listed and read back, and a slot as a file.
// transcript.txt beside it is a whole conversation as this receiver has it (`>` the host's message, `<` the answer),
// which cell-universe's own tests keep a copy of and speak word for word; MC_TRANSCRIPT=write writes it again.
#include <unity.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <microcell/cells/instrument.h>
#include <microcell/cells/library.h>

#include "../../tools/cells_bench/src/instruments.h"

using namespace mc::cells;
using namespace mc::cells::library;
using Bytes = std::vector<uint8_t>;

void setUp() {}
void tearDown() {}

struct MemoryShelf : Shelf {
  std::map<uint16_t, Entry> entries;
  std::map<uint16_t, Bytes> codes;
  bool fails = false;
  uint16_t first() const override { return 8; }
  uint16_t last() const override { return 127; }
  const Entry* find(uint16_t s) const override { return entries.count(s) ? &entries.at(s) : nullptr; }
  const Entry* from(uint16_t s) const override {
    const auto it = entries.lower_bound(s);
    return it == entries.end() ? nullptr : &it->second;
  }
  bool read(uint16_t s, Bytes& c) override { return find(s) && (c = codes[s], true); }
  bool write(uint16_t s, const std::string& n, const Bytes& c) override {
    if (fails) return false;
    entries[s] = {s, static_cast<uint32_t>(c.size()), hashOf(c.data(), c.size()), n};
    codes[s] = c;
    return true;
  }
  bool erase(uint16_t s) override { return entries.erase(s), codes.erase(s), true; }
  uint32_t freeBytes() override { return 800000; }
};
struct TestPlayer : Player {
  Playing now, kit;  // (channel 10's)
  bool measuring = false;
  std::vector<int> written;
  uint8_t profile() const override { return 3; }
  uint8_t voices() const override { return 16; }
  bool plays(uint16_t, const Bytes& c, std::string& why) override {
    Instrument in;
    if (in.check(c.data(), c.size())) return true;
    return why = in.why(), false;
  }
  void playing(Playing& out, int channel) override { out = channel == 10 ? kit : now; }
  bool busy() override { return measuring; }
  void changed(uint16_t s) override { written.push_back(s); }
};
struct Out : mc::MidiOut {
  std::vector<Bytes> sent;
  void writeRaw(const uint8_t* d, size_t n, bool) override { sent.push_back(Bytes(d, d + n)); }
};

// The library behind a control protocol, its configuration port 1, as a device wires it
struct Host : mc::ControlHost {
  float get(uint16_t) override { return 0; }
  void set(uint16_t, float) override {}
  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
};
static const mc::Control NONE[] = {{"a", "A", "G", 0, mc::CtlType::Float, 0, 1, 0, 1, mc::CTL_NO_CC, 0, nullptr, 0, ""}};
static const mc::DeviceDecl DECL = {"x", "X", "1.0.0", 7, NONE, 1, nullptr, 0, {0, 0, false}};

struct Rig {
  MemoryShelf shelf;
  TestPlayer player;
  Library lib{shelf, player, bytecode::VERSION, bytecode::DICTIONARY_HASH};
  mc::ControlTable table{DECL};
  Host host;
  mc::ControlProtocol protocol{table, host};
  Out out;
  Rig() {
    protocol.setConfigPort(1);
    protocol.addExtension(&lib);
  }
  std::string log;
  void note(char way, const Bytes& m) {
    char b[4];
    log += way;
    for (uint8_t x : m) std::snprintf(b, sizeof(b), " %02x", x), log += b;
    log += '\n';
  }
  // One message and its one answer, from the command on, without the F7
  Bytes ask(uint8_t cmd, const Bytes& body = {}, uint8_t port = 1) {
    Bytes m = {0xF0, 0x7D, 0x6D, 0x63, cmd};
    m.insert(m.end(), body.begin(), body.end());
    m.push_back(0xF7);
    TEST_ASSERT_TRUE_MESSAGE(m.size() <= mc::SysExAssembler::CAP, "a device drops a longer request");
    for (size_t i = 1; i + 1 < m.size(); ++i) TEST_ASSERT_TRUE(m[i] < 0x80);
    out.sent.clear();
    note('>', m);
    TEST_ASSERT_TRUE(protocol.handleSysEx(m.data(), m.size(), out, port));
    TEST_ASSERT_EQUAL_size_t(1, out.sent.size());
    const Bytes& a = out.sent[0];
    TEST_ASSERT_EQUAL_UINT8(0xF7, a.back());
    note('<', a);
    return Bytes(a.begin() + 4, a.end() - 1);
  }
};

static Bytes u14(uint32_t v) { return {uint8_t(v >> 7 & 127), uint8_t(v & 127)}; }
static Bytes u21(uint32_t v) { return {uint8_t(v >> 14 & 127), uint8_t(v >> 7 & 127), uint8_t(v & 127)}; }
static Bytes u32(uint32_t v) { return {uint8_t(v >> 28 & 15), uint8_t(v >> 21 & 127), uint8_t(v >> 14 & 127), uint8_t(v >> 7 & 127), uint8_t(v & 127)}; }
static Bytes operator+(Bytes a, const Bytes& b) { return a.insert(a.end(), b.begin(), b.end()), a; }
static Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()) + Bytes{0}; }
static Bytes pack(const Bytes& b) {
  Bytes o(b.size() * 2 + 8);
  o.resize(mc::ota::pack7(b.data(), b.size(), o.data(), o.size()));
  return o;
}
static Bytes seed(const char* id) {
  for (const auto& i : cells_bench::ALL)
    if (std::strcmp(i.id, id) == 0) return Bytes(i.bytecode, i.bytecode + i.size);
  TEST_FAIL_MESSAGE("no such instrument");
  return {};
}
static void same(const Bytes& want, const Bytes& got) {
  TEST_ASSERT_EQUAL_size_t(want.size(), got.size());
  TEST_ASSERT_EQUAL_MEMORY(want.data(), got.data(), want.size());
}

static Bytes chunk(const Bytes& code, size_t k) {
  return Bytes(code.begin() + static_cast<long>(k * CHUNK), code.begin() + static_cast<long>(std::min(code.size(), (k + 1) * CHUNK)));
}
// Sent whole; the answer to its END
static Bytes give(Rig& r, uint16_t slot, const std::string& name, const Bytes& code) {
  same({0x7F, cmd::BEGIN}, r.ask(cmd::BEGIN, u14(slot) + u21(code.size()) + u32(hashOf(code.data(), code.size())) + text(name)));
  for (size_t k = 0; k * CHUNK < code.size(); ++k) same(Bytes{cmd::DATA_ACK} + u21(k + 1), r.ask(cmd::DATA, u21(k) + pack(chunk(code, k))));
  return r.ask(cmd::END);
}

void test_what_it_takes_is_said() {
  Rig r;
  same(Bytes{cmd::ABOUT, 0, bytecode::VERSION} + u32(bytecode::DICTIONARY_HASH) + Bytes{3, 16} + u14(8) + u14(127) + u21(LARGEST) + u32(800000) + u21(0), r.ask(cmd::ABOUT_REQ));
}

void test_every_seed_instrument_is_sent_kept_and_read_back() {
  Rig r;
  uint16_t slot = 8;
  for (const auto& i : cells_bench::ALL) {
    const Bytes code(i.bytecode, i.bytecode + i.size);
    const Bytes answer = give(r, slot, i.id, code);
    if (std::strcmp(i.id, "gm_kit") == 0) {
      same(Bytes{0x7E, cmd::END, R_UNPLAYABLE} + text("47 voices, and at most 16 are played"), answer);
      TEST_ASSERT_NULL(r.shelf.find(slot));
      continue;
    }
    same({0x7F, cmd::END}, answer);
    TEST_ASSERT_EQUAL_INT(slot, r.player.written.back());
    Bytes back;
    size_t chunks = 1;
    for (size_t k = 0; k < chunks; ++k) {
      const Bytes a = r.ask(cmd::READ_REQ, u14(slot) + u14(k));
      TEST_ASSERT_EQUAL_UINT8(cmd::READ, a[0]);
      chunks = static_cast<size_t>(a[5] << 7 | a[6]);
      uint8_t b[CHUNK];
      const size_t n = mc::ota::unpack7(a.data() + 7, a.size() - 7, b, sizeof(b));
      back.insert(back.end(), b, b + n);
    }
    same(code, back);
    ++slot;
  }
  // the list, in as many parts as it takes
  std::vector<std::string> names;
  uint32_t from = 0;
  for (bool last = false; !last;) {
    const Bytes a = r.ask(cmd::LIST_REQ, u14(from));
    TEST_ASSERT_EQUAL_UINT8(cmd::LIST, a[0]);
    last = a[1];
    size_t at = 3;
    for (int k = 0; k < a[2]; ++k) {
      from = static_cast<uint32_t>(a[at] << 7 | a[at + 1]) + 1;
      const char* name = reinterpret_cast<const char*>(a.data()) + at + 10;
      names.push_back(name);
      at += 10 + std::strlen(name) + 1;
    }
    TEST_ASSERT_EQUAL_size_t(a.size(), at);
  }
  TEST_ASSERT_EQUAL_size_t(static_cast<size_t>(slot - 8), names.size());
  TEST_ASSERT_EQUAL_STRING(cells_bench::ALL[0].id, names[0].c_str());
}

void test_a_lost_chunk_is_asked_for_again() {
  Rig r;
  const Bytes code = seed("ensemble_kit");
  r.ask(cmd::BEGIN, u14(9) + u21(code.size()) + u32(hashOf(code.data(), code.size())) + text("a"));
  same(Bytes{0x7E, cmd::DATA, R_SEQ} + u21(0), r.ask(cmd::DATA, u21(1) + pack(chunk(code, 1))));
  same({0x7E, cmd::BEGIN, R_STATE}, r.ask(cmd::BEGIN, u14(10) + u21(5) + u32(0) + text("b")));
  same({0x7E, cmd::END, R_SIZE}, r.ask(cmd::END));
  same({0x7E, cmd::DATA, R_STATE}, r.ask(cmd::DATA, u21(0) + pack(chunk(code, 0))));
}

// A sender that lost its way (its first answer never came) starts over at once, not after the ten seconds
void test_the_same_slot_is_begun_again() {
  Rig r;
  const Bytes code = seed("ensemble_kit");
  r.ask(cmd::BEGIN, u14(9) + u21(code.size()) + u32(hashOf(code.data(), code.size())) + text("a"));
  r.ask(cmd::DATA, u21(0) + pack(chunk(code, 0)));
  give(r, 9, "a", code);
}

void test_a_failed_transfer_leaves_the_slot_as_it_was() {
  Rig r;
  const Bytes was = seed("synthbass");
  give(r, 20, "bass", was);
  Bytes other = seed("synthlead");
  const uint32_t h = hashOf(other.data(), other.size());
  other[other.size() / 2] ^= 1;
  r.ask(cmd::BEGIN, u14(20) + u21(other.size()) + u32(h) + text("lead"));
  for (size_t k = 0; k * CHUNK < other.size(); ++k) r.ask(cmd::DATA, u21(k) + pack(chunk(other, k)));
  same({0x7E, cmd::END, R_HASH}, r.ask(cmd::END));
  same(Bytes{0x7E, cmd::END, R_UNPLAYABLE} + text("bytecode: no CELB at its start"), give(r, 20, "x", Bytes(60, 1)));
  Bytes older = was;
  older[5] ^= 1;  // its dictionary
  same(Bytes{0x7E, cmd::END, R_UNPLAYABLE} + text("bytecode: its dictionary is another cells version's than this reader's"), give(r, 20, "x", older));
  r.shelf.fails = true;
  same({0x7E, cmd::END, R_KEPT}, give(r, 20, "x", seed("synthlead")));
  TEST_ASSERT_EQUAL_STRING("bass", r.shelf.find(20)->name.c_str());
  same(was, r.shelf.codes[20]);
  TEST_ASSERT_EQUAL_size_t(1, r.player.written.size());
}

// A shelf in halves and a worker: the end is answered once the file is kept, and the slot is what it was until then
void test_a_worker_keeps_the_piece() {
  struct Halves : MemoryShelf {
    bool keeps = true;
    int puts = 0;
    bool put(uint16_t, const std::string&, const Bytes&) override { return ++puts, keeps; }
  };
  struct Later : mc::files::Worker {
    mc::files::Job* job = nullptr;
    void give(mc::files::Job& j) override { job = &j; }
  };
  Halves shelf;
  Later later;
  TestPlayer player;
  Library lib{shelf, player, bytecode::VERSION, bytecode::DICTIONARY_HASH};
  lib.setWorker(&later);
  Out out;
  auto say = [&](uint8_t c, const Bytes& b = {}) { out.sent.clear(), lib.handle(c, b.data(), b.size(), out, true); };
  const Bytes code = seed("synthbass");
  for (const bool keeps : {true, false}) {
    shelf.keeps = keeps;
    say(cmd::BEGIN, u14(20) + u21(code.size()) + u32(hashOf(code.data(), code.size())) + text(keeps ? "bass" : "other"));
    for (size_t k = 0; k * CHUNK < code.size(); ++k) say(cmd::DATA, u21(k) + pack(chunk(code, k)));
    say(cmd::END);
    TEST_ASSERT_EQUAL_size_t(0, out.sent.size());
    say(cmd::ERASE, u14(20));
    same({0xF0, 0x7D, 0x6D, 0x63, 0x7E, cmd::ERASE, R_STATE, 0xF7}, out.sent[0]);
    out.sent.clear();
    later.job->run();
    TEST_ASSERT_EQUAL_INT(keeps ? 1 : 2, shelf.puts);
    TEST_ASSERT_EQUAL_INT(keeps ? 0 : 1, static_cast<int>(player.written.size()));
    lib.tick(1);
    TEST_ASSERT_EQUAL_size_t(1, out.sent.size());
    TEST_ASSERT_EQUAL_UINT8(keeps ? 0x7F : 0x7E, out.sent[0][4]);
    TEST_ASSERT_EQUAL_STRING("bass", shelf.find(20)->name.c_str());
  }
}

void test_a_quiet_transfer_is_dropped() {
  Rig r;
  r.ask(cmd::BEGIN, u14(9) + u21(50) + u32(0) + text("a"));
  r.lib.tick(1000);
  r.lib.tick(1000 + IDLE_MS - 1);
  TEST_ASSERT_EQUAL_UINT8(1, r.ask(cmd::ABOUT_REQ)[1]);
  r.lib.tick(20000);
  r.lib.tick(20000 + IDLE_MS);
  TEST_ASSERT_EQUAL_UINT8(0, r.ask(cmd::ABOUT_REQ)[1]);
}

void test_what_is_refused_before_a_byte_is_sent() {
  Rig r;
  const Bytes tail = u21(50) + u32(0) + text("a");
  same({0x7E, cmd::BEGIN, 3}, r.ask(cmd::BEGIN, u14(7) + tail));
  same({0x7E, cmd::BEGIN, 2}, r.ask(cmd::BEGIN, u14(128) + tail));
  same({0x7E, cmd::BEGIN, 2}, r.ask(cmd::BEGIN, u14(9) + u21(50) + u32(0) + text("")));
  same({0x7E, cmd::BEGIN, R_SIZE}, r.ask(cmd::BEGIN, u14(9) + u21(LARGEST + 1) + u32(0) + text("a")));
  same({0x7E, cmd::BEGIN, R_PORT}, r.ask(cmd::BEGIN, u14(9) + tail, 0));
  r.player.measuring = true;
  same({0x7E, cmd::BEGIN, R_STATE}, r.ask(cmd::BEGIN, u14(9) + tail));
}

void test_a_slot_is_erased_and_the_firmwares_own_are_not() {
  Rig r;
  give(r, 9, "bass", seed("synthbass"));
  same({0x7F, cmd::ERASE}, r.ask(cmd::ERASE, u14(9)));
  TEST_ASSERT_NULL(r.shelf.find(9));
  same({0x7E, cmd::READ_REQ, 2}, r.ask(cmd::READ_REQ, u14(9) + u14(0)));
  same({0x7E, cmd::ERASE, 3}, r.ask(cmd::ERASE, u14(2)));
  same(Bytes{cmd::LIST, 1, 0}, r.ask(cmd::LIST_REQ, u14(0)));
}

// Slots of a second kind, past the instruments': those a host may write, and the firmware's own among them, only read
void test_a_second_kind_of_slot_is_written_apart() {
  struct Two : MemoryShelf {
    bool takes(uint16_t s) const override { return MemoryShelf::takes(s) || (s > 1040 && s <= 1056); }
    bool fixed(uint16_t s) const override { return s < 8 || s == 1025; }
    const Entry* from(uint16_t s) const override {
      const Entry* e = MemoryShelf::from(s);
      return e && s <= last() && e->slot > last() ? nullptr : e;
    }
  } shelf;
  Rig r;
  Library lib{shelf, r.player, bytecode::VERSION, bytecode::DICTIONARY_HASH};
  mc::ControlProtocol protocol{r.table, r.host};
  protocol.setConfigPort(1);
  protocol.addExtension(&lib);
  const auto ask = [&](uint8_t c, const Bytes& body) {
    Bytes m = Bytes{0xF0, 0x7D, 0x6D, 0x63, c} + body + Bytes{0xF7};
    r.out.sent.clear();
    protocol.handleSysEx(m.data(), m.size(), r.out, 1);
    const Bytes& a = r.out.sent.at(0);
    return Bytes(a.begin() + 4, a.end() - 1);
  };
  const Bytes code = seed(cells_bench::ALL[0].id);
  const Bytes rest = u21(code.size()) + u32(hashOf(code.data(), code.size())) + text("tune");
  same({0x7E, cmd::BEGIN, mc::proto::NAK_READONLY}, ask(cmd::BEGIN, u14(1025) + rest));
  same({0x7E, cmd::BEGIN, mc::proto::NAK_RANGE}, ask(cmd::BEGIN, u14(1040) + rest));
  same({0x7F, cmd::BEGIN}, ask(cmd::BEGIN, u14(1043) + rest));
  for (size_t k = 0; k * CHUNK < code.size(); ++k) ask(cmd::DATA, u21(k) + pack(chunk(code, k)));
  same({0x7F, cmd::END}, ask(cmd::END, {}));
  TEST_ASSERT_EQUAL_INT(1043, r.player.written.back());
  same({cmd::LIST, 1, 0}, ask(cmd::LIST_REQ, u14(0)));  // (no instrument among them)
  TEST_ASSERT_EQUAL_UINT8(1, ask(cmd::LIST_REQ, u14(1024))[2]);
  same({0x7F, cmd::ERASE}, ask(cmd::ERASE, u14(1043)));
  same({0x7E, cmd::ERASE, mc::proto::NAK_READONLY}, ask(cmd::ERASE, u14(1025)));
}

void test_what_plays_names_its_own_knobs() {
  Rig r;
  r.player.now = {Playing::Ready, 9, false, "Warm bass", "", {{"cutoff", 0x110, 8192}, {"a_very_long_knob", 0x111, 0}}};
  same(Bytes{cmd::PLAYING, 2} + u14(9) + Bytes{0} + text("Warm bass") + text("") + Bytes{2} + u14(0x110) + u14(8192) + text("cutoff") + u14(0x111) + u14(0) + text("a_very_long_") + Bytes{0},
       r.ask(cmd::PLAYING_REQ));
  // another channel's instrument, where the device has one: its knobs are turned by their CCs, a kit says its drums' notes
  r.player.kit = {Playing::Ready, 6, true, "gm_kit", "", {{"room", Playing::BY_CC, 0}}, {36, 38, 42}};
  same(Bytes{cmd::PLAYING, 2} + u14(6) + Bytes{1} + text("gm_kit") + text("") + Bytes{1} + u14(0x3FFF) + u14(0) + text("room") + Bytes{3, 36, 38, 42}, r.ask(cmd::PLAYING_REQ, {10}));
  same({0x7E, cmd::PLAYING_REQ, 2}, r.ask(cmd::PLAYING_REQ, {17}));
  // the longest answer fits its message
  r.player.now.name = std::string(60, 'n');
  r.player.now.knobs.assign(8, {std::string(20, 'k'), 0x117, 16383});
  r.player.now.drums.assign(20, 127);
  TEST_ASSERT_EQUAL_UINT8(8, r.ask(cmd::PLAYING_REQ)[5 + LONGEST_NAME + 1 + 1]);
  r.player.now.why = std::string(300, 'w');
  r.ask(cmd::PLAYING_REQ);
}

// Where a device's clock is comes last, and only from one that has a clock
void test_where_the_clock_is() {
  Rig r;
  const Bytes before = r.ask(cmd::PLAYING_REQ);
  r.player.now.clocked = true, r.player.now.running = true, r.player.now.ticks = 1000;
  same(before + Bytes{1} + u21(1000), r.ask(cmd::PLAYING_REQ));
}

void test_a_slot_as_a_file() {
  const Bytes code = seed("synthbass");
  Bytes f = toFile("Warm bass", code), back;
  Entry e;
  TEST_ASSERT_TRUE(fromFile(f, e, &back));
  TEST_ASSERT_EQUAL_STRING("Warm bass", e.name.c_str());
  same(code, back);
  for (size_t n = 0; n < f.size(); ++n) TEST_ASSERT_FALSE(fromFile(Bytes(f.begin(), f.begin() + static_cast<long>(n)), e));
  f[40] ^= 4;
  TEST_ASSERT_FALSE(fromFile(f, e));
}

void test_the_transcript_is_what_was_said() {
  Rig r;
  r.ask(cmd::ABOUT_REQ);
  r.ask(cmd::LIST_REQ, u14(0));
  give(r, 8, "Warm bass", seed("synthbass"));
  give(r, 9, "gm_kit", seed("gm_kit"));
  give(r, 10, "clarinet", seed("clarinet"));
  r.ask(cmd::LIST_REQ, u14(0));
  r.player.now = {Playing::Ready, 8, false, "Warm bass", "", {{"cutoff", 0x110, 2458}, {"res", 0x111, 4096}}};
  r.ask(cmd::PLAYING_REQ);
  r.player.kit = {Playing::Ready, 9, true, "gm_kit", "", {{"room", Playing::BY_CC, 8192}}, {36, 38, 42}};
  r.ask(cmd::PLAYING_REQ, {10});
  r.ask(cmd::READ_REQ, u14(8) + u14(0));
  r.ask(cmd::READ_REQ, u14(8) + u14(1));
  r.ask(cmd::ERASE, u14(10));
  r.ask(cmd::ERASE, u14(3));
  r.ask(cmd::ABORT);
  std::string path = __FILE__, kept;
  path = path.substr(0, path.find_last_of("/\\") + 1) + "transcript.txt";
  const char* write = std::getenv("MC_TRANSCRIPT");
  if (write && std::strcmp(write, "write") == 0) {
    FILE* f = std::fopen(path.c_str(), "wb");
    TEST_ASSERT_NOT_NULL(f);
    std::fwrite(r.log.data(), 1, r.log.size(), f);
    std::fclose(f);
  }
  FILE* f = std::fopen(path.c_str(), "rb");
  TEST_ASSERT_NOT_NULL_MESSAGE(f, path.c_str());
  char b[4096];
  for (size_t n; (n = std::fread(b, 1, sizeof(b), f)) > 0;) kept.append(b, n);
  std::fclose(f);
  TEST_ASSERT_TRUE_MESSAGE(kept == r.log, "transcript.txt is not this conversation: run once with MC_TRANSCRIPT=write, and tell cell-universe");
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_what_it_takes_is_said);
  RUN_TEST(test_every_seed_instrument_is_sent_kept_and_read_back);
  RUN_TEST(test_a_lost_chunk_is_asked_for_again);
  RUN_TEST(test_the_same_slot_is_begun_again);
  RUN_TEST(test_a_failed_transfer_leaves_the_slot_as_it_was);
  RUN_TEST(test_a_worker_keeps_the_piece);
  RUN_TEST(test_a_quiet_transfer_is_dropped);
  RUN_TEST(test_what_is_refused_before_a_byte_is_sent);
  RUN_TEST(test_a_slot_is_erased_and_the_firmwares_own_are_not);
  RUN_TEST(test_a_second_kind_of_slot_is_written_apart);
  RUN_TEST(test_what_plays_names_its_own_knobs);
  RUN_TEST(test_where_the_clock_is);
  RUN_TEST(test_a_slot_as_a_file);
  RUN_TEST(test_the_transcript_is_what_was_said);
  return UNITY_END();
}
