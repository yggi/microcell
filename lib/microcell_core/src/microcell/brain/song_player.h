#pragma once
// A song (song.h) played by the brain's tracks: at each bar line the conductor says what plays, and a scene that starts
// puts its clips on the tracks, where the sequencer plays them as it plays anything. The tracks stay the brain's to edit:
// what is done to a track while a scene plays is done to its clip, taken back as the scene goes and when it is saved.
//   A steps clip is a track's steps, length, rate and Euclid lanes. A notes clip is played from here, beside a track with
// no steps. A track no scene's clip is on is silent, and gets a clip of its own as soon as something is put on it.
//   While `vary` is on, a clip that other scenes play too is left as they have it: once a track differs from what the
// clip put there, the scene playing gets a clip of its own. Scenes, their order and which clip a track plays are changed
// here as well (song_edit.h), while the song plays.
//   A new kind of clip is a member of ClipData (song_clips.h), put on a track in put() and taken back in take().
//
// Two tasks: the clock's (onClockStart, onClockTick, onClockStop), which allocates nothing, and the brain's (all else). The sequencer's lock is between them. The controls of a scene's tracks and the
// tempo are set where the clock ticks, before its first notes; the rest (the gear's) by the brain's task just after.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "conductor.h"
#include "set_io.h"
#include "song_clips.h"
#include "song_edit.h"

namespace mc {
namespace brain {

class SongPlayer : public mc::ClockListener {
public:
  static constexpr uint16_t NONE = 0xFFFF;

  explicit SongPlayer(Brain& b) : brain(b), seq(b.sequencer) {
    onTrack.fill(NONE);
    played.reserve(songedit::ORDER_MOST);
  }

  // Plays a song from now on, from its first scene: at the next beat where the clock runs. The one before is let go.
  void play(SongData&& next) {
    auto d = std::make_unique<SongData>(std::move(next));
    brain.touch.release();  // laid over the sound that goes
    const uint8_t channel = brain.shape.channelUsed();
    seq.withLock([&] {
      if (data) data.reset(), onTrack.fill(NONE);
      seq.rest(true);
      for (uint8_t t = 0; t < SET_TRACKS; ++t) seq.flushTrackNotes(t);
    });
    for (const auto& c : d->song.controls) {
      const int i = brain.controlTable.indexOf(c.first.c_str());
      if (i >= 0 && inSet(brain.controlTable.at(static_cast<uint16_t>(i)))) brain.host.set(static_cast<uint16_t>(i), c.second);
    }
    everyControl(d->song);
    d->song.controls.reserve(brain.controlTable.size());
    seq.withLock([&] {
      data = std::move(d);
      data->song.scenes.reserve(songedit::SCENES_MOST);
      inForce = leaving = NONE;
      waiting = joins = 0;
      over = held = false;
      writing = offered = false;
      for (Copy& c : copies) c.owed = false;
      mapTracks();
      pairs.assign(data->song.parts, {});
      for (const auto& one : data->song.scenes)
        for (const auto& p : one.play) pairs[p.part] = {p.track, p.clip};
      conductor.begin(data->song);
      base = seq.isPlaying() ? (seq.tickCount() / 24 + 1) * 24 : 0;
      enter(base, true);
      seq.rest(seq.isPlaying());  // until its first beat
    });
    settle();
    brain.shape.setChannel(channel);  // every strip was just set: none of them by hand
    giveMotion(data->song.motion);
  }

  // From an entry of the order, or a scene by itself (Conductor::aside): once the scene playing has had its bars, or at
  // the next bar line where `soon` says so; at once where it stands.
  void go(uint16_t entry) { go(entry, atNextBar); }
  void go(uint16_t entry, bool nextBar) {
    if (!data || (Conductor::isAside(entry) ? (entry & ~Conductor::ASIDE) >= data->song.scenes.size() || (entry & ~Conductor::ASIDE) == leaving : entry >= data->song.order.size())) return;
    seq.withLock([&] {
      // (the order written as it is played has whole scenes)
      if (seq.isPlaying() && !over.load()) return byHand = writing, conductor.go(entry, !nextBar || writing);
      begin(entry);
    });
    settle();
  }
  void soon(bool on) { atNextBar = on; }
  bool isSoon() const { return atNextBar; }
  // The scene playing comes round until it is let go on.
  void hold(bool on) {
    seq.withLock([&] { conductor.hold(on), held = on; });
  }
  bool holding() const { return held; }

  // ---- the song made: each does nothing, and says so, where it can't

  // Whether a clip other scenes play too is left as it is there when it is changed here.
  void vary(bool on) {
    change([&](Song&) {
      for (uint8_t t = 0; t < SET_TRACKS; ++t) laid[t] = sumOf(t);
      return varies = on, true;
    });
  }
  bool varying() const { return varies; }
  // How many scenes play what a track plays
  uint8_t scenesWith(uint8_t t) const {
    uint8_t n = 0;
    if (data && onTrack[t & 7] != NONE)
      for (const auto& one : data->song.scenes) n += plays(one, onTrack[t & 7]);
    return n;
  }

  // A scene as this one is now, the muted tracks off in it; the song goes on in it, and it comes round until another is
  // asked for, or it is put in the order.
  // `empty`: with nothing on any track.
  bool newScene(bool empty = false) {
    return change([&](Song& s) {
      uint8_t off = empty ? 0xFF : 0;
      for (uint8_t t = 0; t < SET_TRACKS; ++t) off |= seq.isTrackEffectivelyMuted(t) << t;
      const uint16_t made = songedit::copyScene(s, conductor.sceneNow(), off, trackAt);
      if (made == NONE) return false;
      s.scenes[made].play.reserve(SET_TRACKS);
      conductor.moved({Conductor::aside(made), 0, NONE, NONE}, conductor.barOfScene());
      inForce = made;
      joins |= off;
      if (!seq.isPlaying()) begin(conductor.entry());
      return true;
    });
  }
  // Another song's first scene in this one, its clips on the tracks they were on, which keep their sounds; it is gone to as
  // any other. Its name here, "" where no more go in.
  std::string addScene(SongData&& from) {
    uint16_t made = NONE;
    std::string id;
    change([&](Song& s) {
      if (s.scenes.size() >= songedit::SCENES_MOST || from.song.scenes.empty()) return false;
      auto named = [](const auto& all, const std::string& want) {
        return std::none_of(all.begin(), all.end(), [&](const auto& one) { return one.id == want; }) ? want : songedit::freeName(all, want, 2);
      };
      SongScene one = std::move(from.song.scenes[0]);
      one.id = id = named(s.scenes, one.id);
      one.set.clear();
      std::vector<uint16_t> now(from.clips.size(), NONE);
      for (SongPlay& p : one.play) {
        uint16_t& clip = now[p.clip];
        if (clip == NONE) {
          clip = static_cast<uint16_t>(s.clips.size());
          SongClip c = from.song.clips[p.clip];
          c.id = named(s.clips, c.id);
          ClipData& d = from.clips[p.clip];
          d.name = c.id;
          if (!d.grid) d.notes.name = c.id;
          s.clips.push_back(std::move(c));
          data->clips.push_back(std::move(d));
        }
        p.track = static_cast<uint8_t>(songdetail::indexOf(s.tracks, from.song.tracks[p.track]));
        p.clip = clip;
        p.part = partOf(p.track, clip);
      }
      mapTracks();
      one.play.reserve(SET_TRACKS);
      s.scenes.push_back(std::move(one));
      made = static_cast<uint16_t>(s.scenes.size() - 1);
      return true;
    });
    if (made != NONE) go(Conductor::aside(made));
    return id;
  }
  bool removeScene(const std::string& id) {
    for (uint16_t i = 0; data && i < data->song.scenes.size(); ++i)
      if (data->song.scenes[i].id == id) return removeScene(i);
    return false;
  }
  // The scene playing at the end of the order; played by itself until now, it is there now.
  bool addToOrder() {
    return change([&](Song& s) {
      if (conductor.sceneNow() == leaving || !songedit::append(s, conductor.sceneNow())) return false;
      Conductor::Spot at = conductor.spot();
      if (Conductor::isAside(at.entry) && at.onward == NONE) at.entry = static_cast<uint16_t>(s.order.size() - 1), at.time = 0;
      conductor.moved(at, conductor.barOfScene());
      return true;
    });
  }
  bool moveEntry(uint16_t from, uint16_t to) {
    return change([&](Song& s) { return moved([&](Conductor::Spot& at) { return songedit::move(s, from, to, at); }); });
  }
  bool takeOut(uint16_t entry) {
    return change([&](Song& s) { return moved([&](Conductor::Spot& at) { return songedit::takeOut(s, entry, at); }); });
  }
  // Gone, with its places in the order; the one playing once it has had its bars.
  bool removeScene(uint16_t scene) {
    if (!data || leaving != NONE || scene >= data->song.scenes.size()) return false;
    const bool done = change([&](Song& s) {
      if (!moved([&](Conductor::Spot& at) { return songedit::takeOutAll(s, scene, at); })) return false;
      writing = offered = false;
      leaving = scene;
      if (conductor.sceneNow() == scene) {
        const uint16_t to = conductor.spot().goTo == NONE ? conductor.spot().onward : conductor.spot().goTo;
        if (seq.isPlaying() && !over.load()) conductor.go(to, true);
        else begin(to);
      }
      return true;
    });
    settle();
    sweep();
    return done;
  }
  bool renameScene(uint16_t scene, const std::string& typed) {
    return change([&](Song& s) { return songedit::rename(s, scene, typed); });
  }
  bool setBars(int bars) {
    return change([&](Song& s) { return s.scenes[conductor.sceneNow()].bars = static_cast<uint8_t>(std::max(1, std::min<int>(songedit::BARS_MOST, bars))), true; });
  }
  // How often the entry playing is played
  bool setTimes(int times) {
    return change([&](Song& s) {
      if (Conductor::isAside(conductor.entry())) return false;
      return s.order[conductor.entry()].times = static_cast<uint8_t>(std::max(1, std::min<int>(songedit::TIMES_MOST, times))), true;
    });
  }
  // A track of the scene playing on the next of the clips it plays anywhere in the song, off after the last: from the next
  // bar line on, at once where the song stands.
  bool switchClip(uint8_t t, int by = 1) {
    if (t >= SET_TRACKS) return false;
    return change([&](Song& s) {
      std::vector<uint16_t> parts;
      for (uint16_t i = 0; i < pairs.size(); ++i)
        if (trackAt[pairs[i].track] == t) parts.push_back(i);
      if (parts.empty()) return false;
      auto& play = s.scenes[conductor.sceneNow()].play;
      const auto now = std::find_if(play.begin(), play.end(), [&](const SongPlay& p) { return trackAt[p.track] == t; });
      const int n = static_cast<int>(parts.size()) + 1;  // (the last: off)
      const int at = now == play.end() ? n - 1 : static_cast<int>(std::find(parts.begin(), parts.end(), now->part) - parts.begin());
      const int to = ((at + by) % n + n) % n;
      if (now != play.end()) play.erase(now);
      if (to < n - 1) play.push_back({pairs[parts[to]].track, pairs[parts[to]].clip, parts[to]});
      if (seq.isPlaying()) joins |= 1u << t;
      else begin(conductor.entry());
      return true;
    });
  }
  // Which of the clips a track plays anywhere the scene has on it, from 1 (0: off), and of how many
  void choices(uint8_t t, uint8_t& which, uint8_t& of) const {
    which = of = 0;
    if (!data) return;
    const SongPlay* p = playOf(conductor.scene(), t);
    for (uint16_t i = 0; i < pairs.size(); ++i) {
      if (trackAt[pairs[i].track] != t) continue;
      ++of;
      if (p && p->part == i) which = of;
    }
  }
  // Where the order plays a scene next, from where it is now; the scene by itself where it never does.
  uint16_t entryOf(uint16_t scene) const {
    const auto& order = data->song.order;
    const uint16_t at = conductor.entry(), n = static_cast<uint16_t>(order.size()), from = Conductor::isAside(at) ? 0 : at + 1;
    for (uint16_t k = 0; k < n; ++k)
      if (order[(from + k) % n].scene == scene) return static_cast<uint16_t>((from + k) % n);
    return Conductor::aside(scene);
  }
  // Whether cutHere() would
  bool canCut() const { return data && seq.isPlaying() && !over.load() && conductor.barOfScene() && conductor.barOfScene() < conductor.scene().bars; }
  bool isJoining(uint8_t t) const { return joins >> t & 1; }
  // The scene playing cut in two before the bar it is in, which is the second one's first; heard as it was. Not in its
  // first bar.
  bool cutHere() {
    return change([&](Song& s) {
      const uint16_t scene = conductor.sceneNow(), bars = conductor.barOfScene();
      if (!seq.isPlaying() || over.load() || !bars || bars >= s.scenes[scene].bars) return false;
      Conductor::Spot at = conductor.spot();
      const uint32_t by = static_cast<uint32_t>(bars) * s.barTicks();
      std::array<uint16_t, SET_TRACKS> was = onTrack, wasPart{};
      for (const SongPlay& p : s.scenes[scene].play)
        if (trackAt[p.track] >= 0) wasPart[trackAt[p.track]] = p.part;
      const uint16_t made = songedit::cut(*data, scene, static_cast<uint8_t>(bars), at, [&](const SongPlay& p, ClipData&& c) { return newClip(p, std::move(c)); });
      if (made == NONE) return false;
      writing = offered = false;
      s.scenes[made].play.reserve(SET_TRACKS);
      at.entry = Conductor::isAside(at.entry) ? Conductor::aside(made) : static_cast<uint16_t>(at.entry + 1);
      conductor.moved(at, 0);
      inForce = made;
      for (const SongPlay& p : s.scenes[made].play) {
        const int8_t t = trackAt[p.track];
        if (t < 0 || s.clips[p.clip].restart != Restart::Restart || joins >> t & 1) continue;
        conductor.goesOnAs(p.part, wasPart[t], by);
        goOn(static_cast<uint8_t>(t), p.clip, by, was[t] != p.clip);
      }
      return true;
    });
  }

  // The order written as scenes are played, while Record is on and the song plays. Once Record or the song stops and a
  // scene was asked for by hand, what was played is offered: how many entries, 0 for nothing.
  uint16_t orderOffered() const { return offered ? static_cast<uint16_t>(played.size()) : uint16_t(0); }
  bool writingOrder() const { return writing; }
  void keepPlayed(bool keep) {
    if (!offered) return;
    offered = false;
    if (!keep) return;
    change([&](Song& s) {
      const uint16_t scene = conductor.sceneNow();
      s.order.assign(played.begin(), played.end());
      return moved([&](Conductor::Spot& at) {
        at = Conductor::Spot{};
        at.entry = Conductor::aside(scene), at.onward = 0;
        for (uint16_t i = 0; i < s.order.size(); ++i)
          if (s.order[i].scene == scene) at.entry = i, at.onward = NONE;
        return true;
      });
    });
  }

  // Every pass of the brain's task: what the clock's task left for it, and a clip for what was put on an empty track.
  void service() {
    if (!data) return;
    if (over.load() && seq.isPlaying()) seq.stop();
    settle();
    look();
    keepCopies();
    adopt();
    sweep();
    const bool write = seq.isRecording() && seq.isPlaying() && !over.load();
    if (write != writing) seq.withLock([&] {
      if (write) played.assign(1, {conductor.sceneNow(), 1}), byHand = offered = false;
      else offered = byHand;
      writing = write;
    });
  }

  // The song as it is now, without what its clips hold.
  Song now() {
    adopt();
    settle();
    seq.withLock([&] {
      for (uint8_t t = 0; t < SET_TRACKS; ++t) take(t);
      takeControls();
    });
    keepCopies();
    Song s = data->song;  // (only the brain's task changes what it has, the clock's no more than the values)
    std::vector<std::pair<std::string, float>> kept;
    std::vector<uint16_t> at(s.controls.size(), NONE);
    const std::vector<uint8_t> placed = placedTracks();
    for (uint16_t i = 0; i < s.controls.size(); ++i) {
      if (clipsOwn(s.controls[i].first, placed)) continue;
      at[i] = static_cast<uint16_t>(kept.size());
      kept.push_back(s.controls[i]);
    }
    s.controls = std::move(kept);
    for (auto& one : s.scenes) {
      std::vector<std::pair<uint16_t, float>> set;
      for (const auto& c : one.set)
        if (at[c.first] != NONE) set.push_back({at[c.first], c.second});
      one.set = std::move(set);
    }
    s.motion = SetMotion{};
    takeMotion(s.motion);
    return s;
  }
  // The song with all its clips hold, as it is now: a copy to write from, elsewhere and in its own time. Each clip is
  // copied under the lock: no scene changes in the middle of one.
  SongData taken() {
    SongData out;
    out.song = now();
    for (const ClipData& c : data->clips) {
      out.clips.push_back({c.name, c.grid ? std::make_unique<Grid>() : nullptr, c.notes});  // (nothing here changes a clip of notes)
      if (c.grid) seq.withLock([&] { *out.clips.back().grid = *c.grid; });
    }
    return out;
  }

  // What the screen shows; the brain's task asks.
  const SongData* song() const { return data.get(); }
  const Conductor& at() const { return conductor; }
  bool ended() const { return over.load(); }
  uint16_t clipOn(uint8_t t) const { return onTrack[t & 7]; }
  // How far a track is into its clip, in ticks from its top, brought round at its length.
  uint32_t into(uint8_t t) const {
    if (!data || onTrack[t & 7] == NONE || !seq.isPlaying() || seq.tickCount() < base) return 0;
    const uint32_t gone = seq.tickCount() - seq.track(t).origin;
    return gone % clipTicks(t);
  }
  uint32_t clipTicks(uint8_t t) const {
    const ClipData& c = data->clips[onTrack[t & 7]];
    const auto& tr = seq.track(t);
    return c.grid ? static_cast<uint32_t>(tr.length ? tr.length : 1) * Sequencer::DIV_TICKS[tr.clockDivIdx % 6] : c.notes.length;
  }

  void onClockStart() override {
    seq.withLock([&] {
      if (!data) return;
      begin(over.load() ? 0 : conductor.entry());
    });
  }
  void onClockStop() override {}
  void onClockTick(uint32_t tick) override {
    seq.withLock([&] {
      if (!data || over.load() || tick < base) return;
      if (tick == base) seq.rest(false);
      else if ((tick - base) % data->song.barTicks() == 0) {
        const Conductor::Bar b = conductor.bar();
        if (b == Conductor::Bar::Ends) {
          for (uint8_t t = 0; t < SET_TRACKS; ++t) seq.flushTrackNotes(t);
          seq.rest(true);
          over = true;
          return;
        }
        if (b == Conductor::Bar::Starts) {
          enter(tick, false);
          if (writing) wrote(conductor.sceneNow());
        } else if (joins) {
          join(tick);
        }
      }
      for (uint8_t t = 0; t < SET_TRACKS; ++t) playNotes(t, tick);
    });
  }

private:
  Brain& brain;
  Sequencer& seq;
  std::unique_ptr<SongData> data;
  Conductor conductor;
  uint32_t base = 0;                                // the clock's tick that is the song's first
  std::array<uint16_t, SET_TRACKS> onTrack{};       // the clip each track plays, NONE for none
  std::array<uint16_t, SET_TRACKS> cursor{};        // a notes clip's next note
  std::vector<int8_t> trackAt;                      // by Song::tracks
  std::vector<uint16_t> controlAt;                  // by Song::controls: the control's place in the table
  uint16_t inForce = NONE;                          // the scene whose controls stand; NONE: the song's own
  struct Pair {
    uint8_t track = 0;  // of Song::tracks
    uint16_t clip = 0;
  };
  std::vector<Pair> pairs;                          // by part: every clip on a track there is or was
  uint8_t joins = 0;                                // the tracks that change their clip at the next bar line
  uint16_t leaving = NONE;                          // the scene that goes once the song is out of it
  bool atNextBar = false, varies = true;
  // A track changed where other scenes play its clip: what it held, by the clock's task or the brain's, until the brain's
  // makes a clip of it.
  struct Copy {
    std::unique_ptr<Grid> grid = std::make_unique<Grid>();
    uint16_t scene = 0;
    bool owed = false;
  };
  std::array<Copy, SET_TRACKS> copies;
  std::array<uint32_t, SET_TRACKS> laid{};          // each track's sum as its clip was put there
  uint8_t lookAt = 0;
  std::vector<SongEntry> played;                    // the order as it is played
  bool writing = false, byHand = false, offered = false;
  std::atomic<bool> over{false};
  bool held = false;
  // controls a scene set that the brain's task still has to
  struct Later {
    uint16_t control;
    float value;
  };
  std::array<Later, 128> later{};
  std::atomic<uint8_t> waiting{0};

  static bool plays(const SongScene& one, uint16_t clip) {
    return std::any_of(one.play.begin(), one.play.end(), [&](const SongPlay& p) { return p.clip == clip; });
  }
  // The song changed by `how`, what its tracks hold in their clips first. False: nothing was.
  template <typename How>
  bool change(How how) {
    if (!data) return false;
    settle();
    seq.withLock([&] {
      for (uint8_t t = 0; t < SET_TRACKS; ++t) take(t);
    });
    keepCopies();
    bool done = false;
    seq.withLock([&] { done = how(data->song); });
    settle();
    return done;
  }
  template <typename How>
  bool moved(How how) {
    Conductor::Spot at = conductor.spot();
    if (!how(at)) return false;
    conductor.moved(at, conductor.barOfScene());
    // (standing, a scene the order lost is left at once)
    if (!seq.isPlaying() && Conductor::isAside(at.entry) && at.onward != NONE) begin(at.onward);
    return true;
  }
  // The part of a clip on a track
  uint16_t partOf(uint8_t track, uint16_t clip) {
    for (uint16_t i = 0; i < pairs.size(); ++i)
      if (pairs[i].track == track && pairs[i].clip == clip) return i;
    pairs.push_back({track, clip});
    ++data->song.parts;
    conductor.grew();
    return static_cast<uint16_t>(pairs.size() - 1);
  }
  // A clip of its own beside the one a track plays, named after it
  SongPlay newClip(const SongPlay& of, ClipData&& c) {
    Song& s = data->song;
    SongClip clip = s.clips[of.clip];
    clip.id = songedit::freeName(s.clips, clip.id, 2);
    c.name = clip.id;
    if (!c.grid) c.notes.name = clip.id;
    s.clips.push_back(clip);
    data->clips.push_back(std::move(c));
    const auto made = static_cast<uint16_t>(s.clips.size() - 1);
    return {of.track, made, partOf(of.track, made)};
  }

  // A track's steps, length, rate and lanes in one number: another once any of them is.
  uint32_t sumOf(uint8_t t) const {
    uint32_t h = 2166136261u;
    auto add = [&](uint32_t v) { h = (h ^ v) * 16777619u, h ^= h >> 15; };
    const auto& tr = seq.track(t);
    add(tr.length | tr.clockDivIdx << 8);
    for (uint8_t i = 0; i < SET_STEPS; ++i) {
      const SetStep st = takeStep(seq, t, i);
      if (!st.worthKeeping()) continue;
      add(i | st.active << 8 | static_cast<uint8_t>(st.pitchOff) << 16 | static_cast<uint32_t>(st.vel) << 24);
      add(st.gatePct | st.tieSteps << 8 | st.prob << 16 | static_cast<uint32_t>(st.ratchet) << 24);
      add(st.cutLock | st.resLock << 8 | st.fxLock << 16 | static_cast<uint32_t>(st.noteCount) << 24);
      for (uint8_t n = 0; n < st.noteCount; ++n) add(st.notes[n] | st.vels[n] << 8);
    }
    for (uint8_t i = 0; i < SET_LANES; ++i) {
      const auto& l = tr.euclid.lanes[i];
      if (!l.used) continue;
      add(i | l.muted << 8 | l.steps << 16 | static_cast<uint32_t>(l.pulses) << 24);
      add(l.rotation | l.vel << 8 | static_cast<uint32_t>(l.gate) << 16);
      add(l.prob | l.rate << 8 | l.mutate << 16 | static_cast<uint32_t>(l.arp) << 24);
      add(l.flips);
      for (uint8_t n = 0; n < l.noteCount; ++n) add(l.notes[n] | n << 8);
    }
    return h;
  }
  // Whether a track is changed that must not be in its clip: another scene plays it.
  bool varied(uint8_t t) const {
    const uint16_t clip = onTrack[t];
    if (!varies || clip == NONE || !data->clips[clip].grid || inForce == NONE) return false;
    bool other = false;
    for (uint16_t i = 0; i < data->song.scenes.size() && !other; ++i) other = i != inForce && plays(data->song.scenes[i], clip);
    return other && sumOf(t) != laid[t];
  }
  // One track a pass looked at, so that a changed clip is the scene's own soon after.
  void look() {
    lookAt = (lookAt + 1) & 7;
    if (varies) seq.withLock([&] {
      if (varied(lookAt)) take(lookAt);
    });
  }
  // On the brain's task: the clips owed.
  void keepCopies() {
    for (uint8_t t = 0; t < SET_TRACKS; ++t) {
      Copy& c = copies[t];
      if (!c.owed) continue;
      auto fresh = std::make_unique<Grid>();
      seq.withLock([&] {
        c.owed = false;
        for (SongPlay& p : data->song.scenes[c.scene].play) {
          if (trackAt[p.track] != t) continue;
          const uint16_t was = p.clip, part = p.part;
          ClipData own;
          own.grid = std::move(c.grid);
          p = newClip(p, std::move(own));
          conductor.goesOnAs(p.part, part);
          if (inForce == c.scene && onTrack[t] == was) onTrack[t] = p.clip, laid[t] = sumOf(t);
          break;
        }
        c.grid = std::move(fresh);
      });
    }
  }
  // The scene taken away, once the song is out of it
  void sweep() {
    if (leaving == NONE) return;
    seq.withLock([&] {
      if (conductor.sceneNow() == leaving || inForce == leaving) return;
      moved([&](Conductor::Spot& at) { return songedit::erase(data->song, leaving, at), true; });
      if (inForce != NONE && inForce > leaving) --inForce;
      leaving = NONE;
    });
  }
  void wrote(uint16_t scene) {
    if (!played.empty() && played.back().scene == scene && played.back().times < songedit::TIMES_MOST) ++played.back().times;
    else if (played.size() < songedit::ORDER_MOST) played.push_back({scene, 1});
  }

  void mapTracks() {
    trackAt.clear();
    for (const auto& t : data->song.tracks) trackAt.push_back(static_cast<int8_t>(trackOfName(t)));
  }
  static bool ofTracks(uint16_t nrpn) {
    return (nrpn >= TRACK_NRPN_BASE && nrpn < TRACK_NRPN_BASE + SET_TRACKS * TRACK_NRPN_STRIDE) ||
           (nrpn >= TRACK_KNOB_NRPN_BASE && nrpn < TRACK_KNOB_NRPN_BASE + SET_TRACKS * TRACK_KNOB_NRPN_STRIDE) || nrpn == N_BPM || nrpn == N_SWING;
  }

  // The song's controls made every control the brain has, as it has them now; a scene's that it lacks goes.
  void everyControl(Song& s) {
    std::vector<std::pair<std::string, float>> all;
    controlAt.clear();
    for (uint16_t i = 0; i < brain.controlTable.size(); ++i) {
      const mc::Control& c = brain.controlTable.at(i);
      if (!inSet(c)) continue;
      all.emplace_back(c.id, brain.host.get(i));
      controlAt.push_back(i);
    }
    for (auto& scene : s.scenes) {
      std::vector<std::pair<uint16_t, float>> set;
      for (const auto& c : scene.set) {
        const int i = brain.controlTable.indexOf(s.controls[c.first].first.c_str());
        for (uint16_t k = 0; i >= 0 && k < controlAt.size(); ++k)
          if (controlAt[k] == i) set.push_back({k, c.second});
      }
      scene.set = std::move(set);
    }
    s.controls = std::move(all);
  }

  // The tracks some scene has a clip on: their length and rate are the clips', no control's.
  std::vector<uint8_t> placedTracks() const {
    std::vector<uint8_t> out(SET_TRACKS, 0);
    for (const auto& scene : data->song.scenes)
      for (const auto& p : scene.play)
        if (trackAt[p.track] >= 0) out[trackAt[p.track]] = 1;
    return out;
  }
  static bool clipsOwn(const std::string& id, const std::vector<uint8_t>& placed) {
    return id.size() > 3 && id[2] == '.' && trackOfName(id.substr(0, 2)) >= 0 && placed[trackOfName(id.substr(0, 2))] &&
           (id.compare(3, std::string::npos, "length") == 0 || id.compare(3, std::string::npos, "rate") == 0);
  }

  // (under the lock, as all below)
  void begin(uint16_t entry) {
    base = 0;
    over = false;
    conductor.begin(data->song, entry);
    conductor.hold(held);
    enter(0, false);
    seq.rest(false);
  }

  // The scene the conductor is at, from this tick. `fresh`: nothing on the tracks is a clip's yet.
  void enter(uint32_t tick, bool fresh) {
    const SongScene& scene = conductor.scene();
    joins = 0;
    for (uint8_t t = 0; t < SET_TRACKS; ++t) {
      const SongPlay* p = playOf(scene, t);
      const uint16_t clip = p ? p->clip : NONE;
      const bool restarts = p && data->song.clips[clip].restart == Restart::Restart;
      const uint32_t in = p ? conductor.at(*p) : 0;
      // (a clip changed here goes with its scene, also where the next one plays the same)
      if (fresh || clip != onTrack[t] || (inForce != conductor.sceneNow() && varied(t))) {
        if (!fresh) take(t);
        seq.flushTrackNotes(t);
        onTrack[t] = clip;
        put(t, clip, in);
        laid[t] = varies ? sumOf(t) : 0;
      } else if (p && (restarts || in == 0)) {
        seq.flushTrackNotes(t);
        for (auto& l : seq.track(t).euclid.lanes) l.restart();
      }
      seq.track(t).origin = tick - in;
      findNote(t, in);
    }
    takeControls();
    Conductor::changes(data->song, inForce == NONE ? nullptr : &data->song.scenes[inForce], scene, [&](uint16_t c, float v) {
      const uint16_t i = controlAt[c];
      if (ofTracks(brain.controlTable.at(i).nrpn)) {
        if (!clipOwnsNow(brain.controlTable.at(i).nrpn)) setPassing(i, v);
        return;
      }
      const uint8_t n = waiting.load();
      if (n < later.size()) later[n] = {i, v}, waiting = static_cast<uint8_t>(n + 1);
    });
    brain.surface.notifyExternalConfigChanged();  // (flags alone: the controller shows the steps there are now)
    inForce = conductor.sceneNow();
  }
  const SongPlay* playOf(const SongScene& scene, uint8_t t) const {
    const SongPlay* out = nullptr;
    for (const SongPlay& p : scene.play)
      if (trackAt[p.track] == t) out = &p;
    return out;
  }
  // A notes clip's next note, `in` ticks from its top
  void findNote(uint8_t t, uint32_t in) {
    cursor[t] = 0;
    if (onTrack[t] == NONE || data->clips[onTrack[t]].grid) return;
    const NotesClip& c = data->clips[onTrack[t]].notes;
    while (cursor[t] < c.notes.size() && tickOf(c, cursor[t]) < in % c.length) ++cursor[t];
  }
  // At a bar line in the middle of a scene: the tracks given another clip in it.
  void join(uint32_t tick) {
    for (uint8_t t = 0; t < SET_TRACKS; ++t) {
      if (!(joins >> t & 1)) continue;
      const SongPlay* p = playOf(conductor.scene(), t);
      if ((p ? p->clip : NONE) == onTrack[t]) continue;
      take(t);
      seq.flushTrackNotes(t);
      onTrack[t] = p ? p->clip : NONE;
      if (p) conductor.joins(*p);
      const uint32_t in = p ? conductor.at(*p) : 0;
      put(t, onTrack[t], in, true);
      laid[t] = sumOf(t);
      seq.track(t).origin = tick - in;
      findNote(t, in);
    }
    joins = 0;
    brain.surface.notifyExternalConfigChanged();
  }
  // A track on a clip that is its own from `by` ticks in, or (not `other`) at its top there: nothing starts or stops.
  void goOn(uint8_t t, uint16_t clip, uint32_t by, bool other) {
    auto& tr = seq.track(t);
    tr.origin += by;
    onTrack[t] = clip;
    if (other && data->clips[clip].grid) {
      std::array<mc::seq::EuclidLane, SET_LANES> was;
      std::copy(std::begin(tr.euclid.lanes), std::begin(tr.euclid.lanes) + SET_LANES, was.begin());
      put(t, clip, 0);
      for (uint8_t i = 0; i < SET_LANES; ++i) {
        auto& l = tr.euclid.lanes[i];
        const uint8_t n = l.curLen(), on = static_cast<uint8_t>(by / l.rateTicks() % n);
        l.nextPos = static_cast<uint8_t>((was[i].nextPos + n - on) % n);
        l.pos = static_cast<uint8_t>((was[i].pos + n - on) % n);
        l.arpPos = was[i].arpPos;
      }
    }
    laid[t] = sumOf(t);
    findNote(t, seq.tickCount() - tr.origin);
  }
  // The controls as they stand: the scene's own where it sets them, else the song's.
  void takeControls() {
    if (inForce == NONE) return;
    for (uint16_t i = 0; i < data->song.controls.size(); ++i) {
      if (waiting.load() && !ofTracks(brain.controlTable.at(controlAt[i]).nrpn)) continue;  // (what stands is not yet the scene's)
      float* v = &data->song.controls[i].second;
      for (auto& one : data->song.scenes[inForce].set)
        if (one.first == i) v = &one.second;
      *v = brain.host.get(controlAt[i]);
    }
  }
  bool clipOwnsNow(uint16_t nrpn) const {
    if (nrpn < TRACK_NRPN_BASE || nrpn >= TRACK_NRPN_BASE + SET_TRACKS * TRACK_NRPN_STRIDE) return false;
    const uint16_t what = (nrpn - TRACK_NRPN_BASE) % TRACK_NRPN_STRIDE;
    return (what == TP_LENGTH || what == TP_RATE) && onTrack[(nrpn - TRACK_NRPN_BASE) / TRACK_NRPN_STRIDE] != NONE;
  }
  void setPassing(uint16_t i, float v) {
    brain.host.passing(true);
    brain.host.set(i, v);
    brain.host.passing(false);
  }
  // On the brain's task: the controls left for it.
  void settle() {
    if (!waiting.load()) return;
    std::array<Later, 128> all;
    uint8_t n = 0;
    seq.withLock([&] { all = later, n = waiting.exchange(0); });
    for (uint8_t i = 0; i < n; ++i) setPassing(all[i].control, all[i].value);
  }

  // A track's steps and lanes as its clip has them, `in` ticks from its top; none for no clip and for one of notes.
  // `midway`: a clip that joins its scene part of the way, where its lanes are too.
  void put(uint8_t t, uint16_t clip, uint32_t in, bool midway = false) {
    static const Grid EMPTY{};
    const Grid* g = clip == NONE ? nullptr : data->clips[clip].grid.get();
    auto& tr = seq.track(t);
    for (uint8_t i = 0; i < SET_STEPS; ++i) {
      SetStep st = (g ? g : &EMPTY)->steps[i];
      st.index = i;
      giveStep(seq, t, st);
    }
    if (g) tr.length = g->length, tr.clockDivIdx = g->rate;
    for (uint8_t i = 0; i < SET_LANES; ++i) {
      auto& l = tr.euclid.lanes[i];
      l = (g ? g : &EMPTY)->lanes[i];
      if (!l.used) continue;
      const Restart r = data->song.clips[clip].restart;
      if (in == 0 || (r == Restart::Restart && !midway)) l.restart();
      else if (r != Restart::Resume) {  // where it would be had it never been away, its drift apart
        l.restart();
        l.nextPos = static_cast<uint8_t>((in + l.rateTicks() - 1) / l.rateTicks() % l.curLen());
      }
    }
  }
  // What a track holds, into its clip.
  void take(uint8_t t) {
    if (onTrack[t] == NONE || !data->clips[onTrack[t]].grid) return;
    const bool own = varied(t);
    if (own) copies[t].owed = true, copies[t].scene = inForce;
    Grid& g = own ? *copies[t].grid : *data->clips[onTrack[t]].grid;
    const auto& tr = seq.track(t);
    g.length = tr.length;
    g.rate = tr.clockDivIdx;
    g.drums = tr.midiCh == 10;
    for (uint8_t i = 0; i < SET_STEPS; ++i) g.steps[i] = takeStep(seq, t, i);
    for (uint8_t i = 0; i < SET_LANES; ++i) g.lanes[i] = tr.euclid.lanes[i];
  }

  bool holdsAny(uint8_t t) const {
    const auto& tr = seq.track(t);
    for (const auto& st : tr.steps)
      if (st.active || st.headNote >= 0) return true;
    for (const auto& l : tr.euclid.lanes)
      if (l.used) return true;
    return false;
  }
  // Something put on a track without a clip becomes one, in the scene that plays.
  void adopt() {
    for (uint8_t t = 0; t < SET_TRACKS; ++t) {
      if (onTrack[t] != NONE || !holdsAny(t)) continue;
      seq.withLock([&] {
        if (onTrack[t] != NONE || playOf(conductor.scene(), t)) return;  // (a scene started meanwhile, or a clip is on its way)
        Song& s = data->song;
        const std::string track = "t" + std::to_string(t + 1);
        std::string id;
        bool taken = true;
        for (int n = 1; taken; ++n) {
          id = track + "-" + std::to_string(n);
          taken = false;
          for (const auto& c : s.clips) taken = taken || c.id == id;
        }
        SongPlay p;
        p.track = static_cast<uint8_t>(songdetail::indexOf(s.tracks, track));
        p.clip = static_cast<uint16_t>(s.clips.size());
        // (as the others: a song made of a set has clips that run on)
        const Restart r = s.clips.empty() || s.clips[0].restart == Restart::Free ? Restart::Free : Restart::Restart;
        s.clips.push_back({id, "steps", r});
        data->clips.push_back({id, std::make_unique<Grid>(), {}});
        mapTracks();
        p.part = partOf(p.track, p.clip);
        s.scenes[conductor.sceneNow()].play.push_back(p);
        conductor.joins(p);
        onTrack[t] = p.clip;
        take(t);
        laid[t] = sumOf(t);
      });
    }
  }

  // The tick a note is nearest to, within its clip.
  static uint32_t tickOf(const NotesClip& c, uint16_t i) {
    const uint32_t at = static_cast<uint32_t>(c.notes[i].at + 0.5f);
    return at < c.length ? at : c.length - 1u;
  }
  void playNotes(uint8_t t, uint32_t tick) {
    if (onTrack[t] == NONE || data->clips[onTrack[t]].grid) return;
    const NotesClip& c = data->clips[onTrack[t]].notes;
    const uint32_t at = (tick - seq.track(t).origin) % c.length;
    if (at == 0) cursor[t] = 0;
    for (; cursor[t] < c.notes.size() && tickOf(c, cursor[t]) <= at; ++cursor[t]) {
      const SongNote& n = c.notes[cursor[t]];
      const float lasts = n.lasts + 0.5f;
      seq.playFree(t, n.key, n.velocity, tick, lasts < 1 ? 1 : lasts > 65535 ? 65535 : static_cast<uint16_t>(lasts));
    }
  }

  void takeMotion(SetMotion& m) const {
    if (!brain.touch.looping()) return;
    m.tracks = brain.shape.reached(0);
    m.tracksUp = brain.shape.reached(1);
    m.channel = brain.shape.reachedChannel();
    m.track = brain.touch.motionTrack();
    for (uint16_t i = 0; i < brain.touch.ticks(); ++i) writePoint(m.path, brain.touch.point(i).x, brain.touch.point(i).y);
  }
  void giveMotion(const SetMotion& m) {
    if (m.path.empty()) return;
    Touch::Point points[Touch::TICKS_MAX];
    const uint16_t n = readMotion(m.path, points, Touch::TICKS_MAX);
    if (brain.touch.map().plays()) brain.surface.selectTrack(m.track);  // its notes are played there
    brain.touch.giveMotion(points, n, m.tracks, m.tracksUp, m.channel);
  }
};

}  // namespace brain
}  // namespace mc
