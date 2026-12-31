// Songs played by the brain, note by note (run.sh says which). The clock is ticked by hand.
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/song_player.h>
#include <microcell/brain/song_show.h>
#include <sstream>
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

}  // namespace

int main(int, char** argv) { return contract(argv[1]) || scenes() || sets(); }
