// Songs played by the brain, note by note (run.sh says which). The clock is ticked by hand.
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/song_deck.h>
#include <microcell/brain/song_play.h>
#include <microcell/brain/song_player.h>
#include <microcell/brain/song_show.h>
#include <sstream>
#include "../cells_bench/src/instruments.h"
#include "controls.h"

namespace {
using namespace mc::brain;
using mc::ui::json::Value;

// What port C hears, each message with the tick it came at.
struct Heard {
  int64_t tick;
  uint8_t d[3];
};
std::vector<Heard> heard;
int64_t tickNow = 0;

class Ear : public mc::MidiOut {
public:
  void writeRaw(const uint8_t* d, size_t n, bool = true) override {
    if (n >= 2) heard.push_back({tickNow, {d[0], d[1], n > 2 ? d[2] : uint8_t(0)}});
  }
  bool isActive(uint32_t, uint32_t = 120) const override { return false; }
};

struct Rig {
  mc::Storage storage{"fifth.brain"};
  mc::UsbMidiHost usbMidi;
  Ear a, b, c, d, e, f;
  Brain brain{storage, a, b, c, usbMidi, fifth::FIFTH, &d, &e, &f};
  SongPlayer songs{brain};
  Rig() {
    brain.wire();
    brain.attachSong(&songs);
    brain.start();
  }
  void set(const char* id, float v) { brain.host.set(static_cast<uint16_t>(brain.controlTable.indexOf(id)), v); }
  float get(const char* id) { return brain.host.get(static_cast<uint16_t>(brain.controlTable.indexOf(id))); }
  // One tick of the clock, then a pass of the brain's task, as both run on the device.
  void tick() {
    tickNow = brain.masterClock.tickCount();
    brain.masterClock.dispatchTick();
    songs.service();
  }
};

int fail(const std::string& why) {
  std::printf("FAIL: %s\n", why.c_str());
  return 1;
}

// A clip that says where it is: a note a beat, each its own key, sounding for half a beat.
constexpr int BEATS_OF_STEPS = 32, BEATS_OF_NOTES = 64;
ClipData told(const std::string& kind) {
  ClipData c;
  if (kind == "steps") {
    Pattern p;
    p.length = BEATS_OF_STEPS, p.rate = 0;
    for (uint8_t i = 0; i < BEATS_OF_STEPS; ++i) p.steps.push_back(patterndetail::step(i, {static_cast<uint8_t>(40 + i)}, 100, 50));
    c.grid = gridOf(p);
  } else {
    c.notes.length = BEATS_OF_NOTES * 24;
    for (int i = 0; i < BEATS_OF_NOTES; ++i) c.notes.notes.push_back({i * 24.0f + (i ? 0.3f : 0), 12, static_cast<uint8_t>(40 + i), 100});
  }
  return c;
}
// Tracks 1 to 3 on port C, channels 1 to 3, their notes as written
std::vector<std::pair<std::string, float>> plain() {
  std::vector<std::pair<std::string, float>> out;
  for (int t = 1; t <= 3; ++t) {
    const std::string id = "t" + std::to_string(t) + ".";
    out.insert(out.end(), {{id + "route", 2}, {id + "channel", t}, {id + "transpose_follow", 0}, {id + "scale_lock", 0}, {id + "cutoff", 100}});
  }
  return out;
}

using Notes = std::vector<std::string>;
Notes notesHeard() {
  Notes out;
  for (const auto& h : heard)
    if ((h.d[0] & 0xF0) == 0x90 && h.d[2]) out.push_back(std::to_string(h.tick) + " t" + std::to_string((h.d[0] & 0x0F) + 1) + " " + std::to_string(h.d[1]));
  std::sort(out.begin(), out.end());
  return out;
}
bool everyNoteLetGo() {
  std::map<int, int> on;
  for (const auto& h : heard) {
    if ((h.d[0] & 0xF0) == 0x90 && h.d[2]) ++on[(h.d[0] & 15) << 8 | h.d[1]];
    if ((h.d[0] & 0xF0) == 0x80 || ((h.d[0] & 0xF0) == 0x90 && !h.d[2])) on[(h.d[0] & 15) << 8 | h.d[1]] = 0;
  }
  for (const auto& o : on)
    if (o.second) return false;
  return true;
}

int contract(const char* path) {
  std::ifstream in(path);
  std::stringstream all;
  all << in.rdbuf();
  Value v;
  mc::ui::json::Reader r;
  if (!r.parse(all.str(), v)) return fail(r.error);
  int ran = 0, asked = 0;
  for (const Value& one : v["vectors"].items) {
    if (one["kind"].str() != "heard") continue;
    bool waits = false;
    for (const Value& e : one["events"].items) waits = waits || !e["ready"].isNull();
    if (waits) continue;  // (every clip is read before a song plays here: nothing is ever waited for)
    asked += 2;
    for (const char* kind : {"steps", "notes"}) {
      Rig rig;
      SongData d;
      // the song as the vector has it, its files told, its tracks plain
      const Value& s = one["song"];
      Song song;
      song.beats = static_cast<uint8_t>(s["beats"].num(4));
      song.laps = static_cast<uint8_t>(s["laps"].num(0));
      song.controls = plain();
      for (const auto& c : s["clips"].members) {
        SongClip clip{c.first, kind};
        for (uint8_t k = 0; k < 3; ++k)
          if (c.second["restart"].str() == RESTARTS[k]) clip.restart = static_cast<Restart>(k);
        song.clips.push_back(clip);
        d.clips.push_back(told(kind));
      }
      std::vector<std::string> parts;
      for (const auto& c : s["scenes"].members) {
        SongScene scene;
        scene.id = c.first, scene.bars = static_cast<uint8_t>(c.second["bars"].n);
        for (const auto& p : c.second["play"].members) {
          uint16_t clip = 0;
          while (song.clips[clip].id != p.second.str()) ++clip;
          scene.play.push_back({static_cast<uint8_t>(songdetail::indexOf(song.tracks, p.first)), clip, songdetail::indexOf(parts, p.first + " " + p.second.str())});
        }
        song.scenes.push_back(scene);
      }
      song.parts = static_cast<uint16_t>(parts.size());
      for (const auto& e : s["order"].items) {
        SongEntry entry;
        const std::string name = e.isArray() ? e[size_t(0)].str() : e.str();
        while (song.scenes[entry.scene].id != name) ++entry.scene;
        entry.times = static_cast<uint8_t>(e.isArray() ? e[size_t(1)].n : 1);
        song.order.push_back(entry);
      }
      d.song = song;
      rig.songs.play(std::move(d));
      rig.songs.soon(true);  // (what the contract's `go` means)
      heard.clear();
      rig.set("clock.play", 1);
      const int bar = song.barTicks();
      Notes want;
      for (const Value& line : one["heard"].items) {
        for (const auto& p : line[size_t(3)].members)
          for (int b = 0; b < song.beats; ++b) {
            const int beat = (static_cast<int>(p.second[size_t(1)].n) / 24 + b) % (kind[0] == 's' ? BEATS_OF_STEPS : BEATS_OF_NOTES);
            want.push_back(std::to_string(static_cast<int>(line[size_t(0)].n) + b * 24) + " " + p.first + " " + std::to_string(40 + beat));
          }
      }
      std::sort(want.begin(), want.end());
      const int ticks = static_cast<int>(one["ticks"].n) / bar * bar;
      for (int n = 0; n < ticks; ++n) {
        rig.tick();
        for (const Value& e : one["events"].items) {
          if (e["after"].n != n) continue;
          if (!e["go"].isNull()) rig.songs.go(static_cast<uint16_t>(e["go"].n));
          if (!e["hold"].isNull()) rig.songs.hold(e["hold"].flag());
        }
      }
      const std::string name = one["name"].str() + ", " + kind;
      const Notes got = notesHeard();
      if (got != want) {
        for (size_t i = 0; i < std::max(got.size(), want.size()); ++i)
          if (i >= got.size() || i >= want.size() || got[i] != want[i])
            return fail(name + ": heard " + (i < got.size() ? got[i] : "nothing") + ", not " + (i < want.size() ? want[i] : "nothing"));
      }
      const bool ends = one["heard"].items.back()[size_t(1)].isNull();
      if (rig.brain.sequencer.isPlaying() == ends) return fail(name + (ends ? ": it plays on past its end" : ": it stopped"));
      rig.set("clock.play", 0);
      if (!everyNoteLetGo()) return fail(name + ": a note is left sounding");
      ++ran;
    }
  }
  std::printf("contract: %d songs heard as they say\n", ran);
  return ran && ran == asked ? 0 : fail("not every song of the contract ran");
}

SongScene scene(const char* id, uint8_t bars, std::vector<SongPlay> play, std::vector<std::pair<uint16_t, float>> set = {}) { return {id, bars, std::move(play), std::move(set)}; }

// Two scenes sharing a bass, a lead of free notes in the second, its cutoff and the reverb of the gear set there.
SongData two() {
  SongData d;
  Song& s = d.song;
  s.name = "two";
  s.controls = plain();
  s.controls.push_back({"sam.reverb_type", 1});
  s.controls.push_back({"no.such", 1});
  s.tracks = {"t1", "t2"};
  s.clips = {{"bass", "steps"}, {"lead", "notes"}};
  Pattern p;
  p.name = "Bass", p.length = 16, p.rate = 2;
  p.steps = {patterndetail::step(0, {36}), patterndetail::step(12, {43}, 100, 100, 4)};  // the last held to the bar line
  ClipData lead;
  lead.name = lead.notes.name = "Lead", lead.notes.length = 96, lead.notes.notes = {{0, 200, 72, 90}, {30.5f, 3, 74, 80}};
  d.clips.push_back({"Bass", gridOf(p), {}});
  d.clips.push_back(std::move(lead));
  s.parts = 2;
  uint16_t cutoff = 0;
  while (s.controls[cutoff].first != "t1.cutoff") ++cutoff;
  const auto reverb = static_cast<uint16_t>(s.controls.size() - 2), none = static_cast<uint16_t>(s.controls.size() - 1);
  s.scenes = {scene("a", 1, {{0, 0, 0}}), scene("b", 1, {{0, 0, 0}, {1, 1, 1}}, {{cutoff, 20}, {reverb, 4}, {none, 2}})};
  s.order = {{0, 1}, {1, 1}};
  return d;
}

std::string whole(Rig& rig, const char* name) {
  SongData d = rig.songs.taken();
  d.song.name = name;
  std::string out = writeSong(d.song);
  for (const auto& c : d.clips) out += writeClip(c);
  return out;
}
// Read back as a card's files would be
bool readBack(Rig& from, SongData& d, std::string& err) {
  const SongData taken = from.songs.taken();
  if (!readSong(writeSong(taken.song), d.song, err)) return false;
  for (size_t i = 0; i < d.song.clips.size(); ++i) {
    d.clips.emplace_back();
    if (!readClip(d.song.clips[i].kind, writeClip(taken.clips[i]), d.clips.back(), err)) return false;
  }
  return true;
}

int scenes() {
  Rig rig;
  rig.songs.play(two());
  rig.songs.vary(false);  // (changed for every scene that plays it)
  rig.set("clock.play", 1);
  heard.clear();
  for (int n = 0; n < 97; ++n) rig.tick();
  // the scene's cutoff before its first note, on track 1's channel
  int cutoffAt = -1, noteAt = -1;
  for (size_t i = 0; i < heard.size(); ++i) {
    const auto& h = heard[i];
    if (h.tick != 96) continue;
    if (h.d[0] == 0xB0 && h.d[1] == 74 && h.d[2] == 20) cutoffAt = static_cast<int>(i);
    if (h.d[0] == 0x90 && h.d[2] && noteAt < 0) noteAt = static_cast<int>(i);
  }
  if (cutoffAt < 0 || noteAt < 0 || cutoffAt > noteAt) return fail("a scene's cutoff is set before its first note");
  if (rig.get("sam.reverb_type") != 4 || rig.get("t1.cutoff") != 20) return fail("a scene's controls");
  // edited while it plays: a step on the bass, which both scenes play, and one on a track with no clip, this scene's alone
  auto& seq = rig.brain.sequencer;
  seq.toggleStepNote(0, 4, 40);
  seq.toggleStepNote(2, 8, 60);
  rig.set("t1.volume", 77);
  rig.set("t1.cutoff", 25);
  const std::string inB = whole(rig, "x");
  heard.clear();
  for (int n = 97; n < 97 + 192; ++n) rig.tick();
  const Notes got = notesHeard();
  auto count = [&](const char* what) {
    int n = 0;
    for (const auto& g : got) n += g.find(what) != std::string::npos;
    return n;
  };
  if (count(" t1 40") != 2) return fail("a step put in a clip is heard in every scene that plays it");
  if (count(" t3 60") != 1) return fail("what is put on an empty track is its scene's alone: heard " + std::to_string(count(" t3 60")));
  if (rig.get("sam.reverb_type") != 4) return fail("the scene's reverb comes back with it");
  if (count(" t2 72") != 1 || count(" t2 74") != 1) return fail("free notes once a bar of their scene");
  // the same whichever scene it is taken in: the scene's own values with the scene
  for (int n = 0; n < 96; ++n) rig.tick();
  if (rig.get("sam.reverb_type") != 1 || rig.get("t1.cutoff") != 100) return fail("the song's controls come back after the scene");
  const std::string inA = whole(rig, "x");
  if (inA != inB) return std::printf("--- in b\n%s--- in a\n%s", inB.c_str(), inA.c_str()), fail("a song taken in another scene differs");
  if (inA.find("\"t1.length\"") != std::string::npos || inA.find("\"t4.length\"") == std::string::npos) return fail("a track's length is its clips', or its own where it has none");
  if (inA.find("no.such") != std::string::npos) return fail("a control this brain lacks is not kept");
  // read back into another brain, it is the same song
  Rig other;
  SongData d;
  std::string err;
  if (!readBack(rig, d, err)) return fail(err);
  if (!songFits(d.song, err)) return fail(err);
  other.songs.play(std::move(d));
  if (whole(other, "x") != inA) return std::printf("--- was\n%s--- is\n%s", inA.c_str(), whole(other, "x").c_str()), fail("a song read back differs");

  // a song started while another plays waits for the beat, and nothing of the first is left
  while (seq.tickCount() % 24 != 5) rig.tick();
  heard.clear();
  rig.songs.play(two());
  const auto from = static_cast<int64_t>(seq.tickCount());
  for (int n = 0; n < 30; ++n) rig.tick();
  const Notes first = notesHeard();
  if (first.size() != 1 || first[0] != std::to_string((from / 24 + 1) * 24) + " t1 36") return fail("a song starts on the next beat: " + (first.empty() ? std::string("nothing") : first[0]));
  // chosen where it stands: that scene, from its top, once it plays
  rig.set("clock.play", 0);
  rig.songs.go(1);
  if (rig.songs.at().entry() != 1 || rig.get("t1.cutoff") != 20) return fail("a scene chosen while stopped is there at once");
  heard.clear();
  rig.set("clock.play", 1);
  rig.tick();
  if (notesHeard().size() != 2) return fail("it starts with the scene chosen");
  // what a screen shows of it
  SongView v;
  for (int n = 1; n < 49; ++n) rig.tick();
  viewSong(rig.songs, seq, v);
  if (!v.on || v.entries != 2 || v.scenes != 2 || v.entry != 1 || v.next != 0 || v.songBar != 1 || v.songBars != 2) return fail("the view of the order");
  if (v.scene[1].tracks != 3 || v.scene[0].tracks != 1 || v.scene[0].entry != 0 || v.scene[1].entry != 1 || std::string(v.sceneOf(0).name) != "A") return fail("the view of the scenes");
  if (std::string(v.clip[1].name) != "Lead" || v.clip[2].name[0] || v.clip[1].at != seq.tickCount() * 255 / 96) return fail("the view of the clips");
  if (!v.clip[0].columns[0] || v.clip[0].columns[2] || !v.clip[0].columns[24] || v.clip[0].columns[0] == v.clip[0].columns[24]) return fail("a clip's notes drawn");
  SongData strange = two();
  strange.song.tracks[1] = "t9";
  if (songFits(strange.song, err) || err != "no track t9 here") return fail("a track the brain lacks");
  std::printf("scenes: controls, edits, one song taken, written and played again\n");
  return 0;
}

// A set played as before and as the song made of it: the same bytes at every tick.
int sets() {
  Set s;
  {
    Rig rig;
    for (const auto& c : plain()) rig.set(c.first.c_str(), c.second);
    auto& seq = rig.brain.sequencer;
    rig.set("t1.length", 7);  // against the bar
    rig.set("t2.rate", 3);
    rig.set("clock.swing", 60);
    for (uint8_t i : {0, 2, 5}) seq.toggleStepNote(0, i, static_cast<uint8_t>(50 + i));
    seq.setStepTie(1, 3, 6);
    seq.withLock([&] {
      auto& l = seq.track(2).euclid.lanes[1];
      l.used = true, l.steps = 5, l.pulses = 3, l.notes[0] = 64, l.notes[1] = 67, l.noteCount = 2, l.arp = mc::seq::Arp::Up;
    });
    takeSet(rig.brain, "fifth", "test", "old", "2026-12-15T06:00:00", s);
  }
  std::vector<std::string> plays[2];
  for (int way = 0; way < 2; ++way) {
    Rig rig;
    if (way) rig.songs.play(songOfSet(s));
    else giveSet(rig.brain, s);
    heard.clear();
    rig.set("clock.play", 1);
    for (int n = 0; n < 96 * 40; ++n) rig.tick();
    for (const auto& h : heard)
      if ((h.d[0] & 0xE0) == 0x80) plays[way].push_back(std::to_string(h.tick) + " " + std::to_string(h.d[0]) + " " + std::to_string(h.d[1]) + " " + std::to_string(h.d[2]));
  }
  if (plays[0].size() < 500) return fail("the set plays");
  if (plays[0] != plays[1]) return fail("a set played as a song sounds as it did");
  std::printf("sets: one as a song, %zu notes on and off the same\n", plays[0].size());
  return 0;
}

// The order as text, "a b*2", a scene played by itself last in brackets.
std::string orderOf(Rig& rig) {
  const Song s = rig.songs.now();
  std::string out;
  for (const auto& e : s.order) out += (out.empty() ? "" : " ") + s.scenes[e.scene].id + (e.times > 1 ? "*" + std::to_string(e.times) : "");
  if (Conductor::isAside(rig.songs.at().entry())) out += " (" + s.scenes[rig.songs.at().sceneNow()].id + ")";
  return out;
}
// "a: bass lead" for each scene
std::string scenesOf(Rig& rig) {
  const Song s = rig.songs.now();
  std::string out;
  for (const auto& one : s.scenes) {
    out += (out.empty() ? "" : "; ") + one.id + " " + std::to_string(one.bars) + ":";
    for (const auto& p : one.play) out += " " + s.clips[p.clip].id;
  }
  return out;
}
void run(Rig& rig, int ticks) {
  for (int n = 0; n < ticks; ++n) rig.tick();
}
int count(const char* what) {
  int n = 0;
  for (const auto& g : notesHeard()) n += g.find(what) != std::string::npos;
  return n;
}
#define SAME(want, got) \
  if (const std::string w = want, g = got; w != g) return fail(std::string(__func__) + " line " + std::to_string(__LINE__) + ": \"" + g + "\", not \"" + w + "\"");
#define TRUE(what) \
  if (!(what)) return fail(std::string(__func__) + " line " + std::to_string(__LINE__) + ": " #what);

// Scenes made, changed, put in the order and taken away while the song plays, each time what is heard and what is kept.
int made() {
  Rig rig;
  auto& seq = rig.brain.sequencer;
  rig.songs.play(two());
  rig.set("clock.play", 1);
  heard.clear();
  run(rig, 100);  // in b, a bar in
  // a clip changed where another scene plays it: this scene's own from then on
  seq.toggleStepNote(0, 4, 40);
  run(rig, 10);
  SAME("a 1: bass; b 1: bass-2 lead", scenesOf(rig));
  heard.clear();
  run(rig, 96 * 4 - 10);
  TRUE(count(" t1 40") == 2 && count(" t1 36") == 4);
  // the one left as it was is one scene's alone now, so it is changed itself
  while (seq.tickCount() % 192 != 95) rig.tick();
  seq.toggleStepNote(0, 6, 41);
  run(rig, 100);
  SAME("a 1: bass; b 1: bass-2 lead", scenesOf(rig));
  // changed with no pass of the brain's task before the scene goes
  Rig late;
  late.songs.play(two());
  late.set("clock.play", 1);
  run(late, 96);
  late.brain.sequencer.toggleStepNote(0, 4, 40);
  late.brain.masterClock.dispatchTick();
  heard.clear();
  run(late, 96 * 4);
  SAME("a 1: bass-2; b 1: bass lead", scenesOf(late));
  TRUE(count(" t1 40") == 2);
  // a new scene is what plays, the muted track off; it comes round, and nothing starts again as it is made
  Rig two_;
  two_.songs.play(two());
  two_.set("clock.play", 1);
  run(two_, 130);
  two_.set("t2.mute", 1);
  heard.clear();
  TRUE(two_.songs.newScene());
  SAME("a b (scene-1)", orderOf(two_));
  SAME("a 1: bass; b 1: bass lead; scene-1 1: bass", scenesOf(two_));
  run(two_, 96 * 5);
  TRUE(count(" t1 36") == 5 && count(" t2") == 0);
  SAME("a b (scene-1)", orderOf(two_));
  if (two_.get("t1.cutoff") != 20) return fail("a new scene has its controls too");
  TRUE(two_.songs.addToOrder());
  SAME("a b scene-1", orderOf(two_));
  two_.set("t2.mute", 0);
  run(two_, 96);
  TRUE(two_.songs.at().entry() == 0);
  // named, longer, more often
  TRUE(two_.songs.renameScene(2, "The Bridge!") && !two_.songs.renameScene(2, "A") && !two_.songs.renameScene(2, "7"));
  TRUE(two_.songs.setBars(2) && two_.songs.setTimes(3));
  SAME("a*3 b the-bridge", orderOf(two_));
  while (two_.songs.at().entry() == 0) two_.tick();
  TRUE(two_.songs.at().entry() == 1 && two_.songs.setTimes(0) && two_.songs.setBars(500));
  SAME("a 2: bass; b 128: bass lead; the-bridge 1: bass", scenesOf(two_));
  TRUE(two_.songs.setBars(1));
  // the order moved about: the song stays on what it is on
  TRUE(two_.songs.moveEntry(0, 2) && !two_.songs.moveEntry(0, 9));
  SAME("b the-bridge a*3", orderOf(two_));
  TRUE(two_.songs.at().entry() == 0);
  // an entry taken out while it plays is played to its end
  TRUE(two_.songs.takeOut(0));
  SAME("the-bridge a*3 (b)", orderOf(two_));
  run(two_, 97);
  SAME("the-bridge a*3", orderOf(two_));
  TRUE(two_.songs.at().entry() == 0);
  // a scene taken away while it plays goes at its end, and with it its places
  TRUE(two_.songs.removeScene(2) && !two_.songs.removeScene(1));
  run(two_, 97);
  SAME("a*3", orderOf(two_));
  SAME("a 2: bass; b 1: bass lead", scenesOf(two_));
  TRUE(!two_.songs.takeOut(0) && two_.songs.removeScene(0));
  run(two_, 193);
  SAME("b", orderOf(two_));
  TRUE(!two_.songs.removeScene(0));
  // read back it is the same song
  SongData d;
  std::string err;
  if (!readBack(two_, d, err)) return fail(err);
  Rig other;
  other.songs.play(std::move(d));
  SAME(whole(two_, "x"), whole(other, "x"));
  std::printf("made: scenes and their order while a song plays\n");
  return 0;
}

// A scene asked for waits for the end of the one playing; standing, all of it is there at once.
int asked() {
  Rig rig;
  SongData d = two();
  d.song.scenes[0].bars = 4;
  rig.songs.play(std::move(d));
  rig.set("clock.play", 1);
  run(rig, 100);
  rig.songs.go(1);
  run(rig, 96 * 2);
  TRUE(rig.songs.at().entry() == 0);
  run(rig, 96);
  TRUE(rig.songs.at().entry() == 1);
  rig.songs.go(Conductor::aside(0));
  run(rig, 96 * 9);
  SAME("a b (a)", orderOf(rig));
  rig.songs.soon(true);
  rig.songs.go(1);
  run(rig, 96);
  SAME("a b", orderOf(rig));
  // a track on another of its clips from the next bar line, then off, then where it was
  rig.songs.go(0);
  run(rig, 96);
  heard.clear();
  TRUE(rig.songs.switchClip(1));
  SAME("a 4: bass lead; b 1: bass lead", scenesOf(rig));
  TRUE(rig.songs.isJoining(1));
  while (rig.brain.sequencer.tickCount() % 96) rig.tick();
  TRUE(count(" t2 ") == 0);
  run(rig, 96);
  TRUE(count(" t2 72") == 1 && count(" t2 74") == 1);
  TRUE(rig.songs.switchClip(1) && rig.songs.switchClip(0, -1) && !rig.songs.switchClip(5));
  SAME("a 4:; b 1: bass lead", scenesOf(rig));
  rig.set("clock.play", 0);
  TRUE(rig.songs.switchClip(0) && rig.songs.clipOn(0) == 0 && rig.songs.clipOn(1) == SongPlayer::NONE);
  TRUE(rig.songs.newScene() && rig.songs.addToOrder() && rig.songs.takeOut(2));
  SAME("a b", orderOf(rig));
  TRUE(!rig.songs.cutHere());
  std::printf("asked: at the end, at the next bar, at once where it stands\n");
  return 0;
}

// The order written as scenes are played with Record on.
int recorded() {
  Rig rig;
  rig.songs.play(two());
  rig.songs.hold(true);
  rig.set("clock.play", 1);
  run(rig, 10);
  rig.brain.sequencer.toggleRecord();
  run(rig, 96 * 2);
  rig.songs.go(1);
  run(rig, 96 * 3);
  rig.songs.go(0);
  run(rig, 96);
  TRUE(rig.songs.orderOffered() == 0 && rig.songs.writingOrder());
  rig.brain.sequencer.toggleRecord();
  run(rig, 1);
  TRUE(rig.songs.orderOffered() == 3);
  SAME("a b", orderOf(rig));
  rig.songs.keepPlayed(true);
  SAME("a*3 b*3 a", orderOf(rig));
  TRUE(rig.songs.at().entry() == 2 && rig.songs.orderOffered() == 0);
  // steps recorded with no scene asked for leave the order as it is
  rig.brain.sequencer.toggleRecord();
  run(rig, 96 * 3);
  rig.set("clock.play", 0);
  run(rig, 1);
  TRUE(rig.songs.orderOffered() == 0);
  std::printf("recorded: the order as it was played\n");
  return 0;
}

// A scene cut in two anywhere is heard as it was, from the cut on and all the times after.
int cuts() {
  auto song = [] {
    SongData d = two();
    Song& s = d.song;
    Pattern p;
    p.length = 7, p.rate = 2;  // against the bar
    for (uint8_t i = 0; i < 7; i += 2) p.steps.push_back(patterndetail::step(i, {static_cast<uint8_t>(50 + i)}, 100, 50));
    mc::seq::EuclidLane l;
    l.used = true, l.steps = 11, l.pulses = 4, l.rotation = 3, l.flips = 0b1000010, l.notes[0] = 90, l.noteCount = 1, l.rate = 5;
    p.lanes.push_back({2, l});
    s.tracks.push_back("t3");
    s.clips.push_back({"seven", "steps"});
    d.clips.push_back({"Seven", gridOf(p), {}});
    d.clips[1].notes.length = 96 * 5, d.clips[1].notes.notes.push_back({400.5f, 10, 76, 80});
    s.scenes[1].bars = 6;
    s.scenes[1].play.push_back({2, 2, s.parts++});
    s.order = {{0, 1}, {1, 2}};
    return d;
  };
  Notes whole;
  for (int bar = 0; bar < 6; ++bar) {  // 0: not cut
    Rig rig;
    rig.songs.play(song());
    heard.clear();
    rig.set("clock.play", 1);
    const int ticks = 96 * 13 * 3;
    for (int n = 0; n < ticks; ++n) {
      rig.tick();
      if (bar && n == 96 * (7 + bar) + 37) {  // the second time it is played
        TRUE(rig.songs.cutHere());
        SAME("a b b-2 b b-2", orderOf(rig));
        TRUE(rig.songs.at().entry() == 4);
      }
    }
    if (!bar) whole = notesHeard();
    else if (notesHeard() != whole) {
      const Notes got = notesHeard();
      size_t i = 0;
      while (i < got.size() && i < whole.size() && got[i] == whole[i]) ++i;
      return fail("cut before bar " + std::to_string(bar) + ": " + (i < got.size() ? got[i] : "nothing") + ", not " + (i < whole.size() ? whole[i] : "nothing"));
    }
    if (!everyNoteLetGo() && bar) rig.set("clock.play", 0);
  }
  std::printf("cuts: a scene in two sounds as the one, %zu notes\n", whole.size());
  return 0;
}

}  // namespace

// A scene kept by itself and put in another song, one with nothing in it, and a song with nothing in it.
int kept() {
  Rig from;
  from.songs.play(two());
  from.set("clock.play", 1);
  run(from, 100);  // in b
  SongData scene = songedit::alone(from.songs.taken(), from.songs.at().sceneNow());
  std::string err;
  TRUE(songFits(scene.song, err) && scene.clips.size() == 2 && scene.song.scenes.size() == 1);
  Song read;
  TRUE(readSong(writeSong(scene.song), read, err) && songFits(read, err));
  // played as a song it sounds as the scene did, its own cutoff the song's now
  Rig own;
  SongData again;
  again.song = scene.song;
  for (const auto& c : scene.clips) {
    again.clips.emplace_back();
    TRUE(readClip(c.grid ? "steps" : "notes", writeClip(c), again.clips.back(), err));
  }
  own.songs.play(std::move(again));
  TRUE(own.get("t1.cutoff") == 20);
  // put in the song it came from: names of its own, gone to at the scene's end, coming round, the sounds the song's
  while (from.brain.sequencer.tickCount() % 192 != 10) from.tick();  // in a
  from.set("t1.volume", 55);
  SAME("b-2", from.songs.addScene(std::move(scene)));
  SAME("a 1: bass; b 1: bass lead; b-2 1: bass-2 lead-2", scenesOf(from));
  heard.clear();
  run(from, 86);
  TRUE(from.songs.at().sceneNow() == 0);
  heard.clear();
  run(from, 96 * 3);
  SAME("a b (b-2)", orderOf(from));
  TRUE(count(" t1 36") == 3 && count(" t2") > 0 && from.get("t1.volume") == 55 && from.get("t1.cutoff") != 20);
  // taken away again, as Put back does
  TRUE(from.songs.removeScene("b-2") && !from.songs.removeScene("c"));
  run(from, 97);
  SAME("a 1: bass; b 1: bass lead", scenesOf(from));
  // an empty one: silent from the next bar line, and what is put on a track is its own
  TRUE(from.songs.newScene(true));
  run(from, 96);
  heard.clear();
  run(from, 96);
  TRUE(count(" t") == 0);
  from.brain.sequencer.toggleStepNote(1, 0, 50);
  run(from, 96);
  TRUE(count(" t2 50") == 1);
  // an empty song: nothing heard, the sounds as they were where it says none, then made up from nothing and read back
  heard.clear();
  from.songs.play(songedit::empty());
  run(from, 200);
  TRUE(count(" t") == 0 && from.get("t1.volume") == 55);
  SAME("scene-1 4:", scenesOf(from));
  // the sounds kept, the tracks heard; or all as new but what goes with the gear
  from.set("t2.mute", 1), from.set("t2.length", 7), from.set("clock.bpm", 90), from.set("t2.channel", 9), from.set("l6.ch1.level", 80);
  SongData bare = songedit::empty();
  bare.song.controls = songedit::fresh(from.brain.controlTable, false);
  from.songs.play(std::move(bare));
  TRUE(from.get("t2.mute") == 0 && from.get("t2.length") == 16 && from.get("clock.bpm") == 90 && from.get("t1.volume") == 55);
  bare = songedit::empty();
  bare.song.controls = songedit::fresh(from.brain.controlTable, true);
  from.songs.play(std::move(bare));
  TRUE(from.get("clock.bpm") == 120 && from.get("t1.volume") == 105 && from.get("t2.channel") == 9 && from.get("l6.ch1.level") == 80);
  SongData d;
  if (!readBack(from, d, err)) return fail(err);
  from.brain.sequencer.toggleStepNote(0, 0, 36);
  run(from, 97);
  SAME("scene-1 4: t1-1", scenesOf(from));
  TRUE(count(" t1 36") >= 1);
  std::printf("kept: a scene by itself, an empty one, an empty song\n");
  return 0;
}

// The song on the controller's pads (pages/scenes.h): there only once a song is given, and what each tap, turn and tool does.
int pads() {
  namespace ux = mc::brain::ux;
  namespace lk4 = mc::surface::lk4;
  Rig rig;
  auto& s = rig.brain.surface;
  auto down = [&] { s.onLk4DawButton(lk4::BTN_ENC_DOWN, true); };
  auto tap = [&](uint8_t pad) { s.onLk4PadPress(pad, 100), s.onLk4PadRelease(pad); };
  auto tool = [&](uint8_t pad) { s.onLk4DawButton(lk4::BTN_SCENE_GT, true), tap(pad), s.onLk4DawButton(lk4::BTN_SCENE_GT, false); };
  auto func = [&](bool on) { s.onLk4DawButton(lk4::BTN_FUNC, on); };
  auto turn = [&](uint8_t enc, int by) { s.onLk4Encoder(enc, by, true); };
  auto lit = [&](uint32_t ms) {
    ux::Rgb px[16];
    s.page().render(px, 16, ms);
    std::string out;
    for (const auto& p : px) out += p == ux::OFF ? '.' : p.r > 60 && p.g > 60 && p.b > 60 ? 'P' : std::max({p.r, p.g, p.b}) > 80 ? 'A' : 'o';
    return out.substr(0, out.find_last_not_of('.') + 1);
  };
  auto shows = [&](int i) {
    char v[8][6];
    s.fillActiveEncValues(v);
    return std::string(v[i]);
  };
  s.onLk4EncModeReport(lk4::ENC_MODE_TRANSPORT);
  for (int i = 0; i < 5; ++i) down();
  TRUE(s.currentBank() == ux::Bank::Cells);  // no songs: no such bank
  SongDeck deck{rig.songs};
  s.attachScenes(&deck);
  down();
  TRUE(s.currentBank() == ux::Bank::Scenes);
  tap(0), turn(0, 1), turn(2, 1), turn(3, 1), tool(0), tool(8);
  SAME("No song", s.lastParamValue());

  SongData d = two();
  d.song.scenes[0].bars = 4;
  rig.songs.play(std::move(d));
  SAME("Po", lit(0));
  rig.set("clock.play", 1);
  run(rig, 100);
  // after the scene playing, blinking until then; at the next bar line with Func, which mutes nothing
  tap(1);
  SAME("After this scene", s.lastParamValue());
  SAME("P", lit(0));
  SAME("PA", lit(256));
  run(rig, 96 * 2);
  TRUE(rig.songs.at().entry() == 0);
  run(rig, 96);
  TRUE(rig.songs.at().entry() == 1);
  SAME("oP", lit(0));
  func(true), tap(0), func(false);
  SAME("At next bar", s.lastParamValue());
  TRUE(!rig.brain.sequencer.isTrackEffectivelyMuted(s.activeTrackIdx()));
  run(rig, 96);
  TRUE(rig.songs.at().entry() == 0);
  func(true), tap(1), func(false);
  run(rig, 96);
  TRUE(rig.songs.at().entry() == 1);
  tap(9);  // no scene there
  TRUE(rig.songs.at().spot().goTo == Conductor::NONE);
  // the setting turned round, and Func with it
  tool(5);
  TRUE(rig.songs.isSoon());
  tap(0);
  SAME("At next bar", s.lastParamValue());
  run(rig, 96);
  TRUE(rig.songs.at().entry() == 0);
  func(true), tap(1), func(false);
  run(rig, 96);
  TRUE(rig.songs.at().entry() == 0);
  tool(5);
  // turned: bars, how often, along the order, the track's clip
  turn(0, 1), turn(1, 1), turn(1, 1);
  SAME("5", shows(0));
  SAME("3x", shows(1));
  turn(2, 1);
  SAME("2/2", shows(2));
  turn(2, -1);
  TRUE(rig.songs.at().spot().goTo == 0);
  s.selectTrack(1);
  SAME("OFF", shows(3));
  turn(3, 1);
  SAME("1/1", shows(3));
  tool(9);  // the pad under the track
  SAME("OFF", shows(3));
  tool(12);
  SAME("No clips", s.lastParamValue());
  // held, made, put in the order, cut
  tool(4);
  TRUE(rig.songs.holding());
  tool(4);
  TRUE(!rig.songs.holding());
  tool(0);
  TRUE(rig.songs.song()->song.scenes.size() == 3);
  tool(2);
  TRUE(rig.songs.song()->song.order.size() == 3);
  while (!deck.state().canCut) rig.tick();
  tool(3);
  TRUE(rig.songs.song()->song.scenes.size() == 4);
  tool(6);
  SAME("Nothing played", s.lastParamValue());
  // a second page once they need one
  TRUE(rig.songs.song()->song.scenes.size() == 4);
  for (int i = 0; i < 14; ++i) tool(1);
  TRUE(rig.songs.song()->song.scenes.size() == 18);
  SAME("oP", lit(0));
  s.onLk4DawButton(lk4::BTN_PAD_UP, true);
  TRUE(lit(256).size() == 16);
  s.onLk4DawButton(lk4::BTN_PAD_DOWN, true), s.onLk4DawButton(lk4::BTN_PAD_DOWN, true);
  SAME("17-32", s.lastParamValue());
  // while it stands, at once
  rig.set("clock.play", 0);
  s.onLk4DawButton(lk4::BTN_PAD_UP, true);
  tap(1);
  SAME("Ready", s.lastParamValue());
  TRUE(rig.songs.at().sceneNow() == 1);
  std::printf("pads: scenes gone to, turned, made and cut from the controller\n");
  return 0;
}

// A song as one whole play (brain/song_play.h), for a device without a brain: its notes are those heard here.
struct Sound {
  int on, off, channel, key, velocity;
  bool operator<(const Sound& o) const { return std::tie(on, channel, key) < std::tie(o.on, o.channel, o.key); }
};
std::vector<Sound> soundsHeard() {
  std::vector<Sound> out;
  std::map<int, size_t> open;
  for (const auto& h : heard) {
    const int kind = h.d[0] & 0xF0, which = (h.d[0] & 15) << 8 | h.d[1];
    if (kind != 0x80 && kind != 0x90) continue;
    if (open.count(which)) out[open[which]].off = static_cast<int>(h.tick), open.erase(which);
    if (kind == 0x90 && h.d[2]) open[which] = out.size(), out.push_back({static_cast<int>(h.tick), -1, (h.d[0] & 15) + 1, h.d[1], h.d[2]});
  }
  std::sort(out.begin(), out.end());
  return out;
}
std::vector<Sound> soundsOf(const mc::cells::play::Play& p) {
  std::vector<Sound> out;
  for (const auto& part : p.parts) {
    std::map<int, size_t> last;
    uint32_t at = 0;
    mc::cells::play::Play::Note n;
    for (uint32_t from = part.notes; from < part.notesEnd && p.next(from, part.notesEnd, n);) {
      at += n.after;
      const double tick = p.ticks / 24.0;
      const Sound s{static_cast<int>(at / tick + 0.5), static_cast<int>((at + n.length) / tick + 0.5), part.channel, n.key, n.velocity};
      if (last.count(n.key)) out[last[n.key]].off = std::min(out[last[n.key]].off, s.on);
      last[n.key] = out.size(), out.push_back(s);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}
bool instrumentCalled(const std::string& name, std::vector<uint8_t>& code) {
  for (const auto& i : cells_bench::ALL)
    if (name == i.id) return code.assign(i.bytecode, i.bytecode + i.size), true;
  return false;
}
// A bass with ties, ratchets and chords under swing, lanes that run on past the scene and ratchet, a tune off the beats
SongData rich() {
  SongData d = two();
  Song& s = d.song;
  s.laps = 2;
  s.controls.push_back({"clock.swing", 62});
  s.controls.push_back({"t2.mute", 0});
  s.tracks.push_back("t3");
  s.clips.push_back({"lanes", "steps", Restart::Free}), s.clips.push_back({"hats", "steps", Restart::Resume});
  Pattern bass;
  bass.length = 15, bass.rate = 2;
  bass.steps = {patterndetail::step(0, {36, 48}), patterndetail::step(3, {41}, 90, 60), patterndetail::step(6, {38}, 70, 100, 5), patterndetail::step(13, {43}, 100, 40, 9)};
  bass.steps[1].ratchet = 3, bass.steps[2].pitchOff = -2, bass.steps[2].vel = 80;
  d.clips[0].grid = gridOf(bass);
  Pattern lanes, hats;
  lanes.length = 16, hats.length = 12, hats.rate = 3, hats.drums = false;
  mc::seq::EuclidLane l;
  l.used = true, l.steps = 7, l.pulses = 3, l.rotation = 1, l.gate = 150, l.arp = mc::seq::Arp::UpDown, l.addNote(60), l.addNote(64), l.addNote(67);
  lanes.lanes.push_back({0, l});
  l.steps = 11, l.pulses = 5, l.rate = 5, l.gate = 50, l.arp = mc::seq::Arp::Chord, l.noteCount = 0, l.addNote(72), l.addNote(76);
  lanes.lanes.push_back({3, l});
  hats.steps = {patterndetail::step(0, {90}), patterndetail::step(5, {91}), patterndetail::step(7, {92})};
  d.clips.push_back({"lanes", gridOf(lanes), {}}), d.clips.push_back({"hats", gridOf(hats), {}});
  s.parts = 4;
  s.scenes[0].play.push_back({2, 2, 2});
  s.scenes[1].play.push_back({2, 3, 3});
  s.scenes[1].bars = 2;
  s.scenes.push_back(scene("c", 3, {{0, 0, 0}, {1, 1, 1}, {2, 2, 2}}, {{static_cast<uint16_t>(s.controls.size() - 1), 1}}));
  s.order = {{0, 1}, {1, 2}, {2, 1}, {0, 2}, {1, 1}};
  return d;
}
int plays() {
  for (const bool full : {false, true}) {
    const auto make = [&] {
      SongData d = full ? rich() : two();
      d.song.laps = full ? 2 : 1;
      d.song.instruments = {{"t1", "synthbass"}, {"t2", "synthlead"}, {"t3", "synthpad"}};
      return d;
    };
    const SongData d = make();
    Rig rig;
    rig.songs.play(make());
    heard.clear();
    rig.set("clock.play", 1);
    int bars = 0;
    for (const auto& e : d.song.order) bars += d.song.scenes[e.scene].bars * e.times;
    bars *= d.song.laps;
    for (int n = 0; n < bars * 96 + 1; ++n) rig.tick();
    const auto want = soundsHeard();
    songplay::Made made;
    std::string why;
    mc::cells::play::Play p;
    if (!songplay::playOf(d, 4, instrumentCalled, made, why)) return fail("as a play: " + why);
    if (!made.left.empty() && made.left[0][0] == 't') return fail("as a play: " + made.left[0]);
    if (!p.read(made.play)) return fail("as a play: " + p.why());
    if (p.loops || p.length != static_cast<uint32_t>(bars) * 96 * p.ticks / 24) return fail("as a play: its length");
    const auto got = soundsOf(p);
    for (size_t i = 0; i < std::max(got.size(), want.size()); ++i) {
      const auto say = [&](const std::vector<Sound>& of) { return i < of.size() ? std::to_string(of[i].on) + "-" + std::to_string(of[i].off) + " t" + std::to_string(of[i].channel) + " " + std::to_string(of[i].key) + " at " + std::to_string(of[i].velocity) : std::string("nothing"); };
      if (i >= got.size() || i >= want.size() || got[i].on != want[i].on || got[i].channel != want[i].channel || got[i].key != want[i].key || got[i].velocity != want[i].velocity || std::abs(got[i].off - want[i].off) > 1)
        return fail("as a play: " + say(got) + ", not " + say(want));
    }
    std::printf("as a play: %zu notes, those heard here\n", got.size());
  }
  // round and round: as often as its clips need; a sound that isn't here, a part too many and a scene's controls said
  SongData d = two();
  songplay::Made made;
  std::string why;
  mc::cells::play::Play p;
  d.song.instruments = {{"t1", "synthbass"}, {"t2", "nobody"}};
  TRUE(songplay::playOf(d, 4, instrumentCalled, made, why) && p.read(made.play));
  TRUE(p.loops && p.parts.size() == 1 && p.length == 2 * 96 * 20u);
  SAME("t2: there is no nobody here", made.left.at(0));
  SAME("what its scenes set: 3 controls", made.left.at(1));
  Pattern three;
  three.length = 12, three.steps = {patterndetail::step(0, {40})};
  d.clips[0].grid = gridOf(three), d.song.clips[0].restart = Restart::Free;
  TRUE(songplay::playOf(d, 4, instrumentCalled, made, why) && p.read(made.play));
  TRUE(p.length == 6 * 96 * 20u && p.parts[0].count == 8);
  d.song.instruments[1].second = "synthlead";
  TRUE(songplay::playOf(d, 1, instrumentCalled, made, why) && p.read(made.play));
  TRUE(p.parts.size() == 1 && p.parts[0].name == "synthbass");
  SAME("t2: only 1 play at once here", made.left.at(0));
  d.song.instruments.clear();
  TRUE(!songplay::playOf(d, 4, instrumentCalled, made, why));
  SAME("t1: its sound is no instrument of cells", why);
  return 0;
}

int main(int, char** argv) { return contract(argv[1]) || scenes() || sets() || made() || asked() || recorded() || cuts() || kept() || pads() || plays(); }
