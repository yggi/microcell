// A song (brain/song.h) and its conductor (brain/conductor.h), held to yggi/music-commons contracts/song, version 1:
// vectors.json beside this is its copy. song.json and notes.json are a song and a clip as this library writes them.
#include <unity.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include <microcell/brain/conductor.h>
#include <microcell/brain/pattern.h>
#include <microcell/brain/song.h>
#include <microcell/brain/song_chains.h>

using namespace mc::brain;
using mc::ui::json::Reader;
using mc::ui::json::Value;

void setUp() {}
void tearDown() {}

static std::string file(const char* name) {
  const std::string here = __FILE__;
  std::ifstream in(here.substr(0, here.find_last_of("/\\") + 1) + name);
  std::stringstream all;
  all << in.rdbuf();
  return all.str();
}

static void write(std::string& out, const Value& v) {
  using K = Value::Kind;
  if (v.kind == K::Null) out += "null";
  else if (v.kind == K::Bool) out += v.b ? "true" : "false";
  else if (v.kind == K::Number) setdetail::num(out, static_cast<float>(v.n));
  else if (v.kind == K::String) setdetail::esc(out, v.s);
  else if (v.kind == K::Array) {
    out += '[';
    for (size_t i = 0; i < v.items.size(); ++i) {
      if (i) out += ',';
      write(out, v.items[i]);
    }
    out += ']';
  } else {
    out += '{';
    for (size_t i = 0; i < v.members.size(); ++i) {
      if (i) out += ',';
      setdetail::esc(out, v.members[i].first);
      out += ':';
      write(out, v.members[i].second);
    }
    out += '}';
  }
}
static std::string text(const Value& v) {
  std::string out;
  write(out, v);
  return out;
}

static const Value& vectors() {
  static Value v;
  if (v.isNull()) {
    Reader r;
    TEST_ASSERT_TRUE_MESSAGE(r.parse(file("vectors.json"), v), r.error.c_str());
  }
  return v;
}

// A bar line as the vectors write it, its members in one order.
static std::string row(uint32_t tick, const Conductor& c, const Song& s, bool started) {
  std::map<std::string, std::string> plays, set;
  for (const SongPlay& p : c.scene().play) plays[s.tracks[p.track]] = s.clips[p.clip].id + " " + std::to_string(c.at(p));
  if (started) c.changes([&](uint16_t control, float v) {
    std::string n;
    setdetail::num(n, v);
    set[s.controls[control].first] = n;
  });
  std::string out = std::to_string(tick) + " " + std::to_string(c.entry()) + "." + std::to_string(c.time());
  for (const auto& p : plays) out += " " + p.first + "=" + p.second;
  for (const auto& p : set) out += " " + p.first + ":" + p.second;
  return out;
}
static std::string row(const Value& v) {
  std::map<std::string, std::string> plays, set;
  std::string out = text(v[size_t(0)]);
  if (v[size_t(1)].isNull()) return out + " end";
  for (const auto& p : v[size_t(3)].members) plays[p.first] = p.second[size_t(0)].str() + " " + text(p.second[size_t(1)]);
  for (const auto& p : v[size_t(4)].members) set[p.first] = text(p.second);
  out += " " + text(v[size_t(1)]) + "." + text(v[size_t(2)]);
  for (const auto& p : plays) out += " " + p.first + "=" + p.second;
  for (const auto& p : set) out += " " + p.first + ":" + p.second;
  return out;
}

static void test_every_bar_line_of_the_contracts_songs() {
  int ran = 0;
  for (const Value& v : vectors()["vectors"].items) {
    if (v["kind"].str() != "heard") continue;
    ++ran;
    const char* name = v["name"].str().c_str();
    Song s;
    std::string err;
    TEST_ASSERT_TRUE_MESSAGE(readSong(text(v["song"]), s, err), err.c_str());
    Conductor c;
    c.begin(s);
    const auto& heard = v["heard"].items;
    TEST_ASSERT_EQUAL_STRING_MESSAGE(row(heard[0]).c_str(), row(0, c, s, true).c_str(), name);
    const uint32_t bar = s.barTicks();
    size_t line = 1;
    for (uint32_t tick = bar; tick < v["ticks"].num(); tick += bar, ++line) {
      for (const Value& e : v["events"].items) {
        if (e["after"].n < tick - bar || e["after"].n >= tick) continue;
        if (!e["hold"].isNull()) c.hold(e["hold"].flag());
        if (!e["ready"].isNull()) c.ready(e["ready"].flag());
        if (!e["go"].isNull()) c.go(static_cast<uint16_t>(e["go"].n));
      }
      const Conductor::Bar b = c.bar();
      TEST_ASSERT_TRUE_MESSAGE(line < heard.size(), name);
      const std::string got = b == Conductor::Bar::Ends ? std::to_string(tick) + " end" : row(tick, c, s, b == Conductor::Bar::Starts);
      TEST_ASSERT_EQUAL_STRING_MESSAGE(row(heard[line]).c_str(), got.c_str(), name);
      if (b == Conductor::Bar::Ends) {
        ++line;
        break;
      }
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(heard.size(), line, name);
  }
  TEST_ASSERT_EQUAL_INT(28, ran);
}

static void test_what_is_wrong_is_said_in_the_contracts_words() {
  int ran = 0;
  for (const Value& v : vectors()["vectors"].items) {
    const bool song = v["kind"].str() == "song";
    if (!song && v["kind"].str() != "notes") continue;
    ++ran;
    const auto got = song ? songProblems(v["song"]) : notesProblems(v["clip"]);
    std::string want, have;
    for (const Value& p : v["problems"].items) want += p.str() + "\n";
    for (const auto& p : got) have += p + "\n";
    TEST_ASSERT_EQUAL_STRING(want.c_str(), have.c_str());
    // (the reader refuses with the first of them)
    Song s;
    NotesClip c;
    std::string err;
    TEST_ASSERT_EQUAL(got.empty(), song ? readSong(text(v["song"]), s, err) : readNotes(text(v["clip"]), c, err));
    if (!got.empty()) TEST_ASSERT_EQUAL_STRING(got[0].c_str(), err.c_str());
  }
  TEST_ASSERT_EQUAL_INT(25, ran);
}

static void test_a_kind_this_brain_lacks_is_refused() {
  Song s;
  std::string err;
  TEST_ASSERT_FALSE(readSong(file("song.json"), s, err, {"steps"}));
  TEST_ASSERT_EQUAL_STRING("clip lead: no kind notes here", err.c_str());
}

static void test_files_read_and_written_again_are_the_same_bytes() {
  Song s;
  NotesClip c;
  std::string err;
  const std::string song = file("song.json"), notes = file("notes.json");
  TEST_ASSERT_TRUE_MESSAGE(readSong(song, s, err), err.c_str());
  TEST_ASSERT_EQUAL_STRING(song.c_str(), writeSong(s).c_str());
  TEST_ASSERT_TRUE_MESSAGE(readNotes(notes, c, err), err.c_str());
  TEST_ASSERT_EQUAL_STRING(notes.c_str(), writeNotes(c).c_str());
  TEST_ASSERT_EQUAL_INT(3, s.parts);  // the bass, the lead and the drums, each on one track, however many scenes play them
}

static void test_what_comes_next_can_be_made_ready() {
  Song s;
  std::string err;
  TEST_ASSERT_TRUE(readSong(file("song.json"), s, err));
  Conductor c;
  c.begin(s);
  TEST_ASSERT_EQUAL_STRING("verse", s.scenes[s.order[c.next().entry].scene].id.c_str());
  c.go(2);
  TEST_ASSERT_EQUAL_STRING("intro", s.scenes[s.order[c.next().entry].scene].id.c_str());
  TEST_ASSERT_EQUAL(Conductor::Bar::Starts, c.bar());
  TEST_ASSERT_EQUAL_INT(2, c.entry());
  c.go(99);  // no such entry: nothing asked
  TEST_ASSERT_EQUAL_INT(Conductor::NONE, c.next().entry);  // the last of one lap
  while (c.bar() != Conductor::Bar::Ends) TEST_ASSERT_LESS_THAN(10, c.barOfScene());
  TEST_ASSERT_TRUE(c.ended());
  TEST_ASSERT_EQUAL(Conductor::Bar::Ends, c.bar());
}

static void test_a_steps_clip_is_as_long_as_its_pattern_says() {
  const Value& ticks = vectors()["stepTicks"];
  TEST_ASSERT_EQUAL_INT(sizeof(SONG_STEP_TICKS), ticks.size());
  for (size_t i = 0; i < sizeof(SONG_STEP_TICKS); ++i) TEST_ASSERT_EQUAL_INT(ticks[i].n, SONG_STEP_TICKS[i]);
}

// A song's chains: named from this card's slots, and put on another's, the scene that sets a link with them.
static void test_chains_go_by_name() {
  Song s;
  std::string err;
  TEST_ASSERT_TRUE_MESSAGE(readSong(R"({"format":"microcell-song","version":1,"name":"chained","beats":4,
    "controls":{"t1.p1":1,"t1.p2":70,"t1.p3":0,"t4.p1":64,"t4.p2":70},
    "clips":{"c":{"kind":"steps"}},"scenes":{"a":{"bars":1,"play":{"t1":"c"}},"b":{"bars":1,"set":{"t1.p2":64}}},"order":["a","b"]})", s, err), err.c_str());
  std::map<int, std::string> here{{64, "Echo"}, {70, "Arp"}};
  songchains::name(s, [&](int slot) { return here.count(slot) ? here[slot] : ""; });
  TEST_ASSERT_EQUAL_INT(2, s.processors.size());
  const std::string text = writeSong(s);
  TEST_ASSERT_TRUE_MESSAGE(text.find(R"("processors":{"t1":[null,"Arp"],"t4":["Echo","Arp"]})") != std::string::npos, text.c_str());
  TEST_ASSERT_TRUE(readSong(text, s, err));
  TEST_ASSERT_EQUAL_STRING(text.c_str(), writeSong(s).c_str());
  // elsewhere: one of them there, the other not yet, and nothing changed until both are
  std::map<std::string, int> there{{"Echo", 70}};
  const auto slotOf = [&](const std::string& n, int) { return there.count(n) ? there[n] : -1; };
  TEST_ASSERT_FALSE(songchains::fit(s, slotOf));
  TEST_ASSERT_EQUAL_STRING(text.c_str(), writeSong(s).c_str());
  there["Arp"] = 65;
  TEST_ASSERT_TRUE(songchains::fit(s, slotOf));
  const std::string fitted = writeSong(s);
  TEST_ASSERT_TRUE_MESSAGE(fitted.find(R"("t1.p1":1,"t1.p2":65,"t1.p3":0,"t4.p1":70,"t4.p2":65)") != std::string::npos, fitted.c_str());
  TEST_ASSERT_TRUE_MESSAGE(fitted.find(R"("set":{"t1.p2":70})") != std::string::npos, fitted.c_str());
  // one the controls say nothing of is chosen all the same
  s.controls.clear(), s.scenes[1].set.clear();
  TEST_ASSERT_TRUE(songchains::fit(s, slotOf));
  TEST_ASSERT_EQUAL_INT(3, s.controls.size());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_every_bar_line_of_the_contracts_songs);
  RUN_TEST(test_what_is_wrong_is_said_in_the_contracts_words);
  RUN_TEST(test_a_kind_this_brain_lacks_is_refused);
  RUN_TEST(test_files_read_and_written_again_are_the_same_bytes);
  RUN_TEST(test_what_comes_next_can_be_made_ready);
  RUN_TEST(test_a_steps_clip_is_as_long_as_its_pattern_says);
  RUN_TEST(test_chains_go_by_name);
  return UNITY_END();
}
