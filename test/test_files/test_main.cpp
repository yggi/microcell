// A device's files over SysEx (files/files.h) with a brain's folders and readers (brain/card_files.h): listed, read,
// written and erased by path, what is refused and why, and a disk that takes its time.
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

#include <microcell/brain/card_files.h>
#include "../test_cells_processor/pieces.h"
#include <microcell/brain/song_shelf.h>
#include <microcell/files/files.h>

using namespace mc::files;
namespace proto = mc::proto;

void setUp() {}
void tearDown() {}

// A card in memory; folders are what files are in, and those made
struct MemoryDisk : Disk {
  std::map<std::string, Bytes> all;
  std::map<std::string, bool> folders;
  bool in = true, fails = false;
  int written = 0;
  bool there() override { return in; }
  bool list(const std::string& folder, std::vector<Entry>& out) override {
    const std::string top = folder + "/";
    std::map<std::string, Entry> found;
    auto add = [&](const std::string& path, size_t size, bool isFolder) {
      if (path.compare(0, top.size(), top) != 0) return;
      const std::string rest = path.substr(top.size());
      const size_t slash = rest.find('/');
      const bool deeper = slash != std::string::npos;
      Entry e;
      e.folder = deeper || isFolder, e.size = e.folder ? 0 : static_cast<uint32_t>(size), e.name = rest.substr(0, slash);
      found[e.name] = e;
    };
    for (const auto& f : folders) add(f.first, 0, true);
    for (const auto& f : all) add(f.first, f.second.size(), false);
    for (auto& f : found) out.push_back(f.second);
    return folders.count(folder) || !found.empty();
  }
  bool size(const std::string& path, uint32_t& n) override { return all.count(path) && (n = static_cast<uint32_t>(all[path].size()), true); }
  bool read(const std::string& path, Bytes& out) override { return !fails && (out = all[path], true); }
  bool write(const std::string& path, const Bytes& d) override { return !fails && (all[path] = d, ++written, true); }
  bool erase(const std::string& path) override {
    std::vector<Entry> inside;
    if (fails || (!all.count(path) && list(path, inside) && !inside.empty())) return false;
    return all.erase(path), folders.erase(path), true;
  }
  uint32_t freeBytes() override { return 3000000000u; }
};
struct TestKeeper : Keeper {
  std::vector<std::string> log;
  bool reads(const std::string& path, const Bytes& d, std::string& why) override { return mc::brain::card::reads(path, d, why); }
  void changed(const std::string& path, const Bytes&) override { log.push_back("+" + path); }
  void erased(const std::string& path) override { log.push_back("-" + path); }
};
// A worker that works when told to
struct Later : Worker {
  Job* waiting = nullptr;
  bool atOnce = true;
  void give(Job& j) override { atOnce ? j.run() : void(waiting = &j); }
};
struct Out : mc::MidiOut {
  std::vector<Bytes> sent;
  void writeRaw(const uint8_t* d, size_t n, bool) override { sent.push_back(Bytes(d, d + n)); }
};
struct Host : mc::ControlHost {
  float get(uint16_t) override { return 0; }
  void set(uint16_t, float) override {}
  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
};
static const mc::Control NONE[] = {{"a", "A", "G", 0, mc::CtlType::Float, 0, 1, 0, 1, mc::CTL_NO_CC, 0, nullptr, 0, ""}};
static const mc::FilesDecl FILES = {mc::brain::card::FOLDERS, mc::brain::card::KIND_COUNT, LARGEST};
static const mc::DeviceDecl DECL = {"x", "X", "1.0.0", 7, NONE, 1, nullptr, 0, {0, 0, false}, nullptr, 0, nullptr, 0, nullptr, nullptr, nullptr, &FILES};

struct Rig {
  MemoryDisk disk;
  TestKeeper keeper;
  Later worker;
  Files files{disk, keeper, worker, mc::brain::card::FOLDERS, mc::brain::card::KIND_COUNT};
  mc::ControlTable table{DECL};
  Host host;
  mc::ControlProtocol protocol{table, host};
  Out out;
  std::string log;
  uint32_t now = 0;
  Rig() {
    protocol.setConfigPort(1);
    protocol.addExtension(&files);
    for (const auto& k : mc::brain::card::KINDS) disk.folders[k.folder] = true;
    files.begin();
    files.tick(0);
  }
  void note(char way, const Bytes& m) {
    char b[4];
    log += way;
    for (uint8_t x : m) std::snprintf(b, sizeof(b), " %02x", x), log += b;
    log += '\n';
  }
  void say(uint8_t c, const Bytes& body = {}, uint8_t port = 1) {
    Bytes m = {0xF0, 0x7D, 0x6D, 0x63, c};
    m.insert(m.end(), body.begin(), body.end());
    m.push_back(0xF7);
    TEST_ASSERT_TRUE_MESSAGE(m.size() <= mc::SysExAssembler::CAP, "a device drops a longer request");
    for (size_t i = 1; i + 1 < m.size(); ++i) TEST_ASSERT_TRUE(m[i] < 0x80);
    note('>', m);
    out.sent.clear();
    TEST_ASSERT_TRUE(protocol.handleSysEx(m.data(), m.size(), out, port));
  }
  Bytes heard() {
    TEST_ASSERT_EQUAL_size_t(1, out.sent.size());
    const Bytes a = out.sent[0];
    TEST_ASSERT_EQUAL_UINT8(0xF7, a.back());
    note('<', a);
    out.sent.clear();
    return Bytes(a.begin() + 4, a.end() - 1);
  }
  // One message and its one answer, from the command on, without the F7
  Bytes ask(uint8_t c, const Bytes& body = {}, uint8_t port = 1) {
    say(c, body, port);
    files.tick(++now);
    return heard();
  }
};

static Bytes u14(uint32_t v) { return {uint8_t(v >> 7 & 127), uint8_t(v & 127)}; }
static Bytes u21(uint32_t v) { return {uint8_t(v >> 14 & 127), uint8_t(v >> 7 & 127), uint8_t(v & 127)}; }
static Bytes u32(uint32_t v) { return {uint8_t(v >> 28 & 15), uint8_t(v >> 21 & 127), uint8_t(v >> 14 & 127), uint8_t(v >> 7 & 127), uint8_t(v & 127)}; }
static Bytes operator+(Bytes a, const Bytes& b) { return a.insert(a.end(), b.begin(), b.end()), a; }
static Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()) + Bytes{0}; }
static Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
static Bytes pack(const Bytes& b) {
  Bytes o(b.size() * 2 + 8);
  o.resize(mc::ota::pack7(b.data(), b.size(), o.data(), o.size()));
  return o;
}
static void same(const Bytes& want, const Bytes& got) {
  TEST_ASSERT_EQUAL_size_t(want.size(), got.size());
  TEST_ASSERT_EQUAL_MEMORY(want.data(), got.data(), want.size());
}
static Bytes chunk(const Bytes& d, size_t k) {
  return Bytes(d.begin() + static_cast<long>(k * CHUNK), d.begin() + static_cast<long>(std::min(d.size(), (k + 1) * CHUNK)));
}
static Bytes begin(const std::string& path, const Bytes& d) { return u21(static_cast<uint32_t>(d.size())) + u32(hashOf(d.data(), d.size())) + text(path); }
// Sent whole but for its end
static void send(Rig& r, const std::string& path, const Bytes& d) {
  same({0x7F, cmd::BEGIN}, r.ask(cmd::BEGIN, begin(path, d)));
  for (size_t k = 0; k * CHUNK < d.size(); ++k) same(Bytes{cmd::DATA_ACK} + u21(static_cast<uint32_t>(k + 1)), r.ask(cmd::DATA, u21(static_cast<uint32_t>(k)) + pack(chunk(d, k))));
}
static Bytes give(Rig& r, const std::string& path, const Bytes& d) { return send(r, path, d), r.ask(cmd::END); }
static Bytes take(Rig& r, const std::string& path) {
  const Bytes a = r.ask(cmd::OPEN, text(path));
  TEST_ASSERT_EQUAL_UINT8(cmd::OPENED, a[0]);
  const size_t size = mc::ota::rd21(a.data() + 1);
  Bytes d;
  for (uint32_t k = 0; d.size() < size; ++k) {
    const Bytes p = r.ask(cmd::PART_REQ, u21(k));
    TEST_ASSERT_EQUAL_UINT8(cmd::PART, p[0]);
    TEST_ASSERT_EQUAL_UINT32(k, mc::ota::rd21(p.data() + 1));
    uint8_t b[CHUNK];
    const size_t n = mc::ota::unpack7(p.data() + 4, p.size() - 4, b, sizeof(b));
    d.insert(d.end(), b, b + n);
  }
  TEST_ASSERT_EQUAL_UINT32(hashOf(d.data(), d.size()), mc::ota::rd32(a.data() + 4));
  return d;
}
struct Listing {
  std::vector<std::string> names;  // a folder's with a '/' at its end
  int parts = 0, leftOut = 0;
};
static Listing list(Rig& r, const std::string& folder) {
  Listing l;
  for (bool last = false; !last; ++l.parts) {
    const Bytes a = r.ask(cmd::LIST_REQ, u14(static_cast<uint32_t>(l.names.size())) + text(folder));
    TEST_ASSERT_EQUAL_UINT8(cmd::LIST, a[0]);
    last = a[1], l.leftOut = a[2];
    size_t at = 4;
    for (int k = 0; k < a[3]; ++k) {
      const std::string name = reinterpret_cast<const char*>(a.data()) + at + 6;
      l.names.push_back(name + (a[at] ? "/" : ""));
      at += 6 + name.size() + 1;
    }
    TEST_ASSERT_EQUAL_size_t(a.size(), at);
  }
  return l;
}

static Bytes pattern(const char* name) {
  mc::brain::Pattern p;
  p.name = name;
  return bytes(mc::brain::writePattern(p));
}
static Bytes patch(mc::brain::PatchFor what) {
  mc::brain::Patch p;
  p.name = "soft", p.what = what;
  p.values[mc::brain::PATCH_PROGRAM] = 5;
  return bytes(mc::brain::writePatch(p));
}
static Bytes refused(uint8_t c, uint8_t reason, const std::string& why = "") { return Bytes{0x7E, c, reason} + (why.empty() ? Bytes{} : text(why)); }

void test_what_it_takes_is_said() {
  Rig r;
  same(Bytes{cmd::ABOUT, 1, 0, 0} + u21(0) + u21(LARGEST) + u32(3000000000u), r.ask(cmd::ABOUT_REQ));
  std::string m;
  r.table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find(",\"files\":{\"folders\":[\"/songs\",\"/scenes\",\"/sets\",\"/patterns\",\"/patches\",\"/touch\",\"/layouts\"],\"largest\":262144}") != std::string::npos);
}

void test_a_file_is_written_listed_read_back_and_erased() {
  Rig r;
  const Bytes p = pattern("four on the floor");
  TEST_ASSERT_TRUE(p.size() > CHUNK);
  same({0x7F, cmd::END}, give(r, "/patterns/four on the floor.json", p));
  TEST_ASSERT_EQUAL_STRING("+/patterns/four on the floor.json", r.keeper.log.back().c_str());
  same(p, r.disk.all["/patterns/four on the floor.json"]);
  same({0x7F, cmd::END}, give(r, "/patches/cells/soft.json", patch(mc::brain::PatchFor::Cells)));
  TEST_ASSERT_EQUAL_STRING("four on the floor.json", list(r, "/patterns").names[0].c_str());
  TEST_ASSERT_EQUAL_STRING("cells/", list(r, "/patches").names[0].c_str());
  TEST_ASSERT_EQUAL_STRING("soft.json", list(r, "/patches/cells").names[0].c_str());
  same(p, take(r, "/patterns/four on the floor.json"));
  same({0x7F, cmd::ERASE}, r.ask(cmd::ERASE, text("/patterns/four on the floor.json")));
  TEST_ASSERT_EQUAL_STRING("-/patterns/four on the floor.json", r.keeper.log.back().c_str());
  TEST_ASSERT_EQUAL_size_t(0, list(r, "/patterns").names.size());
  same(refused(cmd::OPEN, R_NONE), r.ask(cmd::OPEN, text("/patterns/four on the floor.json")));
}

// What a host can't name is counted, and the device's own files aren't
void test_a_long_folder_is_listed_in_parts() {
  Rig r;
  for (int i = 0; i < 60; ++i) r.disk.all["/sets/2026-12-31 " + std::to_string(1000 + i) + ".json"] = bytes("{}");
  r.disk.all["/sets/.playing.json"] = bytes("{}");
  r.disk.all["/sets/f\xC3\xBCr.json"] = bytes("{}");
  const Listing l = list(r, "/sets");
  TEST_ASSERT_EQUAL_size_t(60, l.names.size());
  TEST_ASSERT_TRUE(l.parts > 5);
  TEST_ASSERT_EQUAL_INT(1, l.leftOut);
  TEST_ASSERT_EQUAL_STRING("2026-12-31 1059.json", l.names.back().c_str());
  same(refused(cmd::LIST_REQ, R_NONE), r.ask(cmd::LIST_REQ, u14(0) + text("/patches/nothing")));
}

void test_only_paths_in_its_folders_are_taken() {
  Rig r;
  for (const char* bad : {"/cells/064.celb", "/sets/../cells/064.celb", "/sets", "/sets/", "/sets//a.json", "/sets/.playing.json", "sets/a.json", "/setsx/a.json", "/sets/a:b.json", "/sets/a.", "/", ""}) {
    TEST_ASSERT_FALSE_MESSAGE(r.files.pathFits(bad), bad);
    same(refused(cmd::OPEN, proto::NAK_RANGE), r.ask(cmd::OPEN, text(bad)));
  }
  TEST_ASSERT_FALSE(r.files.pathFits("/sets/" + std::string(LONGEST_PATH, 'a')));
  same(refused(cmd::BEGIN, proto::NAK_RANGE), r.ask(cmd::BEGIN, begin("/cells/064.celb", bytes("x"))));
  same(refused(cmd::LIST_REQ, proto::NAK_RANGE), r.ask(cmd::LIST_REQ, u14(0) + text("/")));
  same(refused(cmd::ERASE, proto::NAK_READONLY), r.ask(cmd::ERASE, text("/sets")));
  same(refused(cmd::ERASE, proto::NAK_RANGE), r.ask(cmd::ERASE, text("/")));
  same(refused(cmd::ABOUT_REQ, R_PORT), r.ask(cmd::ABOUT_REQ, {}, 0));
}

// The brain's own readers say what is wrong with a file, and nothing is written
void test_what_the_device_cannot_read_is_refused() {
  Rig r;
  const Bytes p = pattern("a");
  same(refused(cmd::END, R_UNREADABLE, "only <name>.json is kept in this folder"), give(r, "/patterns/a.txt", p));
  same(refused(cmd::END, R_UNREADABLE, "a patch for cells in another's folder"), give(r, "/patches/chip/a.json", patch(mc::brain::PatchFor::Cells)));
  same(refused(cmd::END, R_UNREADABLE, "a patch is kept in the folder of what plays it"), give(r, "/patches/a.json", patch(mc::brain::PatchFor::Cells)));
  for (const char* path : {"/sets/a.json", "/touch/presets.json", "/layouts/face.json"}) {
    const Bytes a = give(r, path, p);
    TEST_ASSERT_EQUAL_UINT8(R_UNREADABLE, a[2]);
    TEST_ASSERT_TRUE_MESSAGE(a.size() > 5, "and why");
  }
  same({0x7F, cmd::END}, give(r, "/touch/presets.json", bytes(mc::brain::writeTouchPresets(mc::brain::TOUCH_DEFAULTS))));
  mc::brain::Set s;
  s.name = "one";
  same({0x7F, cmd::END}, give(r, "/sets/one.json", bytes(mc::brain::writeSet(s))));
  TEST_ASSERT_EQUAL_INT(2, r.disk.written);
}

void test_a_failed_transfer_leaves_the_file_as_it_was() {
  Rig r;
  const std::string path = "/patterns/a.json";
  const Bytes was = pattern("was"), next = pattern("next");
  give(r, path, was);
  same(refused(cmd::DATA, R_STATE), r.ask(cmd::DATA, u21(0) + pack(chunk(next, 0))));
  same(refused(cmd::BEGIN, R_SIZE), r.ask(cmd::BEGIN, u21(LARGEST + 1) + u32(0) + text(path)));
  // a lost part is asked for again; another file waits; the same one starts over
  same({0x7F, cmd::BEGIN}, r.ask(cmd::BEGIN, begin(path, next)));
  same(refused(cmd::DATA, R_SEQ) + u21(0), r.ask(cmd::DATA, u21(1) + pack(chunk(next, 1))));
  same(refused(cmd::BEGIN, R_STATE), r.ask(cmd::BEGIN, begin("/patterns/b.json", next)));
  same(refused(cmd::ERASE, R_STATE), r.ask(cmd::ERASE, text(path)));
  same(refused(cmd::END, R_SIZE), r.ask(cmd::END));
  // not what was announced
  same({0x7F, cmd::BEGIN}, r.ask(cmd::BEGIN, u21(static_cast<uint32_t>(next.size())) + u32(1) + text(path)));
  for (size_t k = 0; k * CHUNK < next.size(); ++k) r.ask(cmd::DATA, u21(static_cast<uint32_t>(k)) + pack(chunk(next, k)));
  same(refused(cmd::END, R_HASH), r.ask(cmd::END));
  r.disk.fails = true;
  same(refused(cmd::END, R_KEPT), give(r, path, next));
  same(refused(cmd::OPEN, R_KEPT), r.ask(cmd::OPEN, text(path)));
  r.disk.fails = false;
  same(was, take(r, path));
}

void test_without_a_card() {
  Rig r;
  r.disk.in = false;
  r.files.begin();
  r.files.tick(1);
  same(Bytes{cmd::ABOUT, 0, 0, 0} + u21(0) + u21(LARGEST) + u32(0), r.ask(cmd::ABOUT_REQ));
  same(refused(cmd::BEGIN, R_KEPT), r.ask(cmd::BEGIN, begin("/patterns/a.json", pattern("a"))));
  same(refused(cmd::LIST_REQ, R_NONE), r.ask(cmd::LIST_REQ, u14(0) + text("/patterns")));
}

// The disk's work is the worker's: nothing is answered until it is done and the loop has seen it, and meanwhile the device
// says it is busy
void test_a_slow_disk_is_waited_for_by_the_answer_alone() {
  Rig r;
  const std::string path = "/patterns/a.json";
  send(r, path, pattern("a"));
  r.worker.atOnce = false;
  r.say(cmd::END);
  r.files.tick(100000), r.files.tick(200000);
  TEST_ASSERT_EQUAL_size_t(0, r.out.sent.size());
  TEST_ASSERT_EQUAL_INT(0, r.disk.written);
  const Bytes a = r.ask(cmd::ABOUT_REQ);
  TEST_ASSERT_EQUAL_UINT8(1, a[3]);
  same(refused(cmd::OPEN, R_STATE), r.ask(cmd::OPEN, text(path)));
  same(refused(cmd::LIST_REQ, R_STATE), r.ask(cmd::LIST_REQ, u14(0) + text("/patterns")));
  r.worker.waiting->run();
  TEST_ASSERT_EQUAL_INT(1, r.disk.written);
  TEST_ASSERT_EQUAL_size_t(0, r.out.sent.size());
  TEST_ASSERT_EQUAL_size_t(0, r.keeper.log.size());
  r.files.tick(300000);
  same({0x7F, cmd::END}, r.heard());
  TEST_ASSERT_EQUAL_size_t(1, r.keeper.log.size());
}

void test_a_quiet_transfer_is_dropped() {
  Rig r;
  r.ask(cmd::BEGIN, begin("/patterns/a.json", pattern("a")));
  r.files.tick(IDLE_MS);  // (the last message was at 1)
  TEST_ASSERT_EQUAL_UINT8(1, r.ask(cmd::ABOUT_REQ)[2]);
  r.files.tick(20000);
  r.files.tick(20000 + IDLE_MS);
  TEST_ASSERT_EQUAL_UINT8(0, r.ask(cmd::ABOUT_REQ)[2]);
}

// One conversation, kept byte for byte: what a card holds, a pattern sent, one refused, read back, erased
void test_the_transcript() {
  Rig r;
  r.disk.all["/patterns/old.json"] = pattern("old");
  r.ask(cmd::ABOUT_REQ);
  list(r, "/patterns");
  give(r, "/patterns/new.json", pattern("new"));
  give(r, "/patches/chip/a.json", patch(mc::brain::PatchFor::Cells));
  list(r, "/patches");
  take(r, "/patterns/new.json");
  r.ask(cmd::ERASE, text("/patterns/new.json"));
  r.ask(cmd::OPEN, text("/patterns/new.json"));
  r.ask(cmd::OPEN, text("/cells/064.celb"));
  std::string at = __FILE__;
  at = at.substr(0, at.find_last_of("/\\") + 1) + "transcript.txt";
  const char* write = std::getenv("MC_TRANSCRIPT");
  if (write && std::strcmp(write, "write") == 0) {
    FILE* f = std::fopen(at.c_str(), "wb");
    std::fwrite(r.log.data(), 1, r.log.size(), f);
    std::fclose(f);
  }
  FILE* f = std::fopen(at.c_str(), "rb");
  TEST_ASSERT_NOT_NULL_MESSAGE(f, at.c_str());
  std::string kept;
  char b[4096];
  for (size_t n; (n = std::fread(b, 1, sizeof(b), f)) > 0;) kept.append(b, n);
  std::fclose(f);
  kept.erase(std::remove(kept.begin(), kept.end(), '\r'), kept.end());
  TEST_ASSERT_TRUE_MESSAGE(kept == r.log, "the conversation changed: MC_TRANSCRIPT=write keeps it, and cell-universe's copy follows");
}

// The songs on a card (brain/song_shelf.h), a folder each
static mc::brain::SongData aSong() {
  using namespace mc::brain;
  SongData d;
  d.song.name = "Pop", d.song.saved = "2026-12-31T20:00:00", d.song.tracks = {"t1", "t2"};
  d.song.clips = {{"bass", "steps"}, {"tune", "notes"}};
  Pattern p;
  p.name = "Bass", p.steps = {patterndetail::step(0, {36})};
  d.clips.push_back({"Bass", gridOf(p), {}});
  ClipData tune;
  tune.name = tune.notes.name = "Tune", tune.notes.length = 96, tune.notes.notes = {{0, 24, 60, 100}};
  d.clips.push_back(std::move(tune));
  d.song.scenes = {{"a", 1, {{0, 0, 0}, {1, 1, 1}}, {}}};
  d.song.order = {{0, 1}};
  d.song.parts = 2;
  return d;
}

void test_songs_on_a_card() {
  using namespace mc::brain;
  MemoryDisk disk;
  SongShelf shelf(disk);
  std::string err;
  SongData d = aSong(), back;
  SongFiles f = filesOf(d);
  const uint32_t music = f.music;
  f.all.insert(f.all.begin(), {SongShelf::instrumentPath("my bass"), bytes("CELB")});
  f.all.insert(f.all.begin(), {SongShelf::processorPath("Arp up"), bytes("CELP")});
  TEST_ASSERT_TRUE(shelf.write("Pop", f, err));
  TEST_ASSERT_TRUE(shelf.write(SongShelf::PLAYING, f, err));
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(shelf.list().size()));  // (the one playing has no name)
  TEST_ASSERT_EQUAL_STRING("Pop", shelf.list()[0].c_str());
  for (const char* path : {"/songs/Pop/song.json", "/songs/Pop/clips/bass.json", "/songs/Pop/clips/tune.json", "/songs/Pop/instruments/my bass.celb", "/songs/Pop/processors/Arp up.celb"})
    TEST_ASSERT_TRUE_MESSAGE(disk.all.count(path) == 1, path);
  TEST_ASSERT_TRUE(shelf.read("Pop", back, err));
  TEST_ASSERT_EQUAL_UINT32(music, filesOf(back).music);
  Bytes code;
  TEST_ASSERT_TRUE(shelf.instrument("Pop", "my bass", code) && code == bytes("CELB"));
  TEST_ASSERT_FALSE(shelf.instrument("Pop", "another", code));
  TEST_ASSERT_TRUE(shelf.processor("Pop", "Arp up", code) && code == bytes("CELP"));
  // its name and time are not its music; a step is
  back.song.name = "Other", back.song.saved = "";
  TEST_ASSERT_EQUAL_UINT32(music, filesOf(back).music);
  back.clips[0].grid->steps[3].active = true;
  TEST_ASSERT_TRUE(music != filesOf(back).music);
  // the one playing: the clip that changed and song.json alone are written, and what is no more goes
  disk.written = 0;
  TEST_ASSERT_TRUE(shelf.write(SongShelf::PLAYING, f, err));
  TEST_ASSERT_EQUAL_INT(0, disk.written);
  SongFiles g = filesOf(back);
  g.all.erase(g.all.begin() + 1);
  TEST_ASSERT_TRUE(shelf.write(SongShelf::PLAYING, g, err));
  TEST_ASSERT_EQUAL_INT(2, disk.written);
  TEST_ASSERT_TRUE(!disk.all.count("/songs/.playing/clips/tune.json") && !disk.all.count("/songs/.playing/instruments/my bass.celb") && !disk.all.count("/songs/.playing/processors/Arp up.celb"));
  // what can't be played says why
  disk.all.erase("/songs/Pop/clips/bass.json");
  TEST_ASSERT_FALSE(shelf.read("Pop", back, err));
  TEST_ASSERT_EQUAL_STRING("its clip bass is missing", err.c_str());
  disk.fails = true;
  TEST_ASSERT_FALSE(shelf.write("Pop", f, err));
  disk.in = false;
  TEST_ASSERT_TRUE(shelf.list().empty() && !shelf.write("Pop", f, err));
}
void test_a_host_writes_a_song() {
  using mc::brain::card::reads;
  std::string why;
  const mc::brain::SongFiles f = mc::brain::filesOf(aSong());
  for (const auto& one : f.all) TEST_ASSERT_TRUE_MESSAGE(reads("/songs/Pop/" + one.first, one.second, why), why.c_str());
  const Bytes arp(ARPEGGIATOR.begin(), ARPEGGIATOR.end());
  TEST_ASSERT_TRUE_MESSAGE(reads("/songs/Pop/processors/Arp up.celb", arp, why), why.c_str());
  TEST_ASSERT_FALSE(reads("/songs/Pop/instruments/Arp up.celb", arp, why));
  auto strange = aSong();
  strange.song.tracks[1] = "bass";
  TEST_ASSERT_FALSE(reads("/songs/Pop/song.json", mc::brain::filesOf(strange).all.back().second, why));
  TEST_ASSERT_EQUAL_STRING("no track bass here", why.c_str());
  for (const char* path : {"/songs/song.json", "/songs/Pop/other.json", "/songs/Pop/clips/deep/a.json", "/songs/Pop/instruments/bass.txt", "/songs/Pop/instruments/bass.celb", "/songs/Pop/processors/arp.celb"})
    TEST_ASSERT_FALSE_MESSAGE(reads(path, bytes("{}"), why), path);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_what_it_takes_is_said);
  RUN_TEST(test_a_file_is_written_listed_read_back_and_erased);
  RUN_TEST(test_a_long_folder_is_listed_in_parts);
  RUN_TEST(test_only_paths_in_its_folders_are_taken);
  RUN_TEST(test_what_the_device_cannot_read_is_refused);
  RUN_TEST(test_a_failed_transfer_leaves_the_file_as_it_was);
  RUN_TEST(test_without_a_card);
  RUN_TEST(test_a_slow_disk_is_waited_for_by_the_answer_alone);
  RUN_TEST(test_a_quiet_transfer_is_dropped);
  RUN_TEST(test_the_transcript);
  RUN_TEST(test_songs_on_a_card);
  RUN_TEST(test_a_host_writes_a_song);
  return UNITY_END();
}
