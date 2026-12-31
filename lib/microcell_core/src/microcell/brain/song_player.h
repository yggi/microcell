#pragma once
// A song (song.h) played by the brain's tracks: at each bar line the conductor says what plays, and a scene that starts
// puts its clips on the tracks, where the sequencer plays them as it plays anything. The tracks stay the brain's to edit:
// what is done to a track while a scene plays is done to its clip, taken back as the scene goes and when it is saved.
//   A steps clip is a track's steps, length, rate and Euclid lanes. A notes clip is played from here, beside a track with
// no steps. A track no scene's clip is on is silent, and gets a clip of its own as soon as something is put on it.
//   A new kind of clip is a member of ClipData, read in readClip, put on a track in put() and taken back in take().
//
// Two tasks: the clock's (onClockStart, onClockTick, onClockStop), which allocates nothing, and the brain's (all else but
// clipText, which any task may ask for). The sequencer's lock is between them. The controls of a scene's tracks and the
// tempo are set where the clock ticks, before its first notes; the rest (the gear's) by the brain's task just after.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "conductor.h"
#include "set_io.h"
#include "song.h"

namespace mc {
namespace brain {

// A steps clip held so that the clock's task can move it without allocating.
struct Grid {
  uint8_t length = 16, rate = 2;
  bool drums = false;
  std::array<SetStep, SET_STEPS> steps;
  std::array<mc::seq::EuclidLane, SET_LANES> lanes;
};
struct ClipData {
  std::string name;
  std::unique_ptr<Grid> grid;  // a steps clip's; none for a notes clip
  NotesClip notes;
};
// A song with what its clips hold.
struct SongData {
  Song song;
  std::vector<ClipData> clips;  // as Song::clips
};

inline Pattern patternOf(const Grid& g, const std::string& name) {
  Pattern p;
  p.name = name;
  p.drums = g.drums;
  p.length = g.length;
  p.rate = g.rate;
  for (const SetStep& st : g.steps)
    if (st.worthKeeping()) p.steps.push_back(st);
  for (uint8_t i = 0; i < SET_LANES; ++i)
    if (g.lanes[i].used) p.lanes.push_back({i, g.lanes[i]});
  return p;
}
inline std::unique_ptr<Grid> gridOf(const Pattern& p) {
  auto g = std::make_unique<Grid>();
  g->length = p.length;
  g->rate = p.rate;
  g->drums = p.drums;
  for (uint8_t i = 0; i < SET_STEPS; ++i) g->steps[i].index = i;
  for (const SetStep& st : p.steps) g->steps[st.index] = st;
  for (const SetLane& l : p.lanes) g->lanes[l.index] = l.lane;
  return g;
}

// A clip's file, read as its kind; false with why not.
inline bool readClip(const std::string& kind, const std::string& text, ClipData& c, std::string& err) {
  if (kind == "notes") {
    if (!readNotes(text, c.notes, err)) return false;
    c.name = c.notes.name;
    return true;
  }
  Pattern p;
  if (!readPattern(text, p, err)) return false;
  c.name = p.name;
  c.grid = gridOf(p);
  return true;
}
inline std::string writeClip(const ClipData& c) { return c.grid ? writePattern(patternOf(*c.grid, c.name)) : writeNotes(c.notes); }

// A track's number from its name in a song, "t1" to "t8"; -1 none.
inline int trackOfName(const std::string& name) { return name.size() == 2 && name[0] == 't' && name[1] >= '1' && name[1] <= '8' ? name[1] - '1' : -1; }

// A set (set.h) as a song: one scene, each track that holds anything a clip in it. Its clips run on as they did, never
// started again at a bar line, so it sounds as the set did.
inline SongData songOfSet(const Set& s) {
  SongData d;
  Song& g = d.song;
  g.name = s.name;
  g.saved = s.saved;
  g.device = s.device;
  g.firmware = s.firmware;
  g.motion = s.motion;
  for (const auto& c : s.controls) g.controls.push_back(c);
  SongScene scene;
  scene.id = "scene-1";
  scene.bars = 4;
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    if (s.tracks[t].steps.empty() && s.tracks[t].lanes.empty()) continue;
    const std::string track = "t" + std::to_string(t + 1);
    Pattern p;
    p.name = track + "-1";
    p.steps = s.tracks[t].steps;
    p.lanes = s.tracks[t].lanes;
    if (const float* v = s.control((track + ".length").c_str())) p.length = static_cast<uint8_t>(*v < 1 ? 1 : *v > SET_STEPS ? SET_STEPS : *v);
    if (const float* v = s.control((track + ".rate").c_str())) p.rate = static_cast<uint8_t>(*v < 0 ? 0 : *v > 5 ? 5 : *v);
    if (const float* v = s.control((track + ".channel").c_str())) p.drums = *v == 10;
    SongPlay play;
    play.track = static_cast<uint8_t>(g.tracks.size());
    play.clip = static_cast<uint16_t>(g.clips.size());
    play.part = g.parts++;
    g.tracks.push_back(track);
    g.clips.push_back({p.name, "steps", Restart::Free});
    d.clips.push_back({p.name, gridOf(p), {}});
    scene.play.push_back(play);
  }
  g.scenes.push_back(scene);
  g.order.push_back({0, 1});
  return d;
}

class SongPlayer : public mc::ClockListener {
public:
  static constexpr uint16_t NONE = 0xFFFF;

  explicit SongPlayer(Brain& b) : brain(b), seq(b.sequencer) { onTrack.fill(NONE); }

  // Whether this brain can play it: each of its tracks is one of the eight.
  static bool fits(const SongData& d, std::string& why) {
    for (const auto& t : d.song.tracks)
      if (trackOfName(t) < 0) return why = "no track " + t + " here", false;
    return true;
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
      inForce = nullptr;
      waiting = 0;
      over = false;
      mapTracks();
      conductor.begin(data->song);
      base = seq.isPlaying() ? (seq.tickCount() / 24 + 1) * 24 : 0;
      enter(base, true);
      seq.rest(seq.isPlaying());  // until its first beat
    });
    settle();
    brain.shape.setChannel(channel);  // every strip was just set: none of them by hand
    giveMotion(data->song.motion);
  }

  // From an entry of the order: at the next bar line while it plays, at once where it stands.
  void go(uint16_t entry) {
    if (!data || entry >= data->song.order.size()) return;
    seq.withLock([&] {
      if (seq.isPlaying()) return conductor.go(entry);
      begin(entry);
    });
    settle();
  }
  // The scene playing comes round until it is let go on.
  void hold(bool on) {
    seq.withLock([&] { conductor.hold(on), held = on; });
  }
  bool holding() const { return held; }

  // Every pass of the brain's task: what the clock's task left for it, and a clip for what was put on an empty track.
  void service() {
    if (!data) return;
    if (over.load() && seq.isPlaying()) seq.stop();
    settle();
    adopt();
  }

  // The song as it is now, its clips' files apart (clipText): what a save writes.
  Song now() {
    adopt();
    settle();
    seq.withLock([&] { takeControls(); });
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
  // A clip's file as it is now. (Its own copy, taken under the lock: no scene changes in the middle of it.)
  std::string clipText(uint16_t i) {
    ClipData c;
    c.name = data->clips[i].name;
    if (data->clips[i].grid) c.grid = std::make_unique<Grid>();
    else c.notes = data->clips[i].notes;  // (nothing here changes one)
    if (c.grid) seq.withLock([&] {
      for (uint8_t t = 0; t < SET_TRACKS; ++t)
        if (onTrack[t] == i) take(t);
      *c.grid = *data->clips[i].grid;
    });
    return writeClip(c);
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
        if (b == Conductor::Bar::Starts) enter(tick, false);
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
  SongScene* inForce = nullptr;               // the scene whose controls stand; null: the song's own
  std::atomic<bool> over{false};
  bool held = false;
  // controls a scene set that the brain's task still has to
  struct Later {
    uint16_t control;
    float value;
  };
  std::array<Later, 128> later{};
  std::atomic<uint8_t> waiting{0};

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
    std::array<const SongPlay*, SET_TRACKS> plays{};
    for (const SongPlay& p : scene.play)
      if (trackAt[p.track] >= 0) plays[trackAt[p.track]] = &p;
    for (uint8_t t = 0; t < SET_TRACKS; ++t) {
      const SongPlay* p = plays[t];
      const uint16_t clip = p ? p->clip : NONE;
      const bool restarts = p && data->song.clips[clip].restart == Restart::Restart;
      const uint32_t in = p ? conductor.at(*p) : 0;
      if (fresh || clip != onTrack[t]) {
        if (!fresh) take(t);
        seq.flushTrackNotes(t);
        onTrack[t] = clip;
        put(t, clip, in);
      } else if (p && (restarts || in == 0)) {
        seq.flushTrackNotes(t);
        for (auto& l : seq.track(t).euclid.lanes) l.restart();
      }
      auto& tr = seq.track(t);
      tr.origin = tick - in;
      cursor[t] = 0;
      if (p && !data->clips[clip].grid) {
        const NotesClip& c = data->clips[clip].notes;
        const uint32_t from = in % c.length;
        while (cursor[t] < c.notes.size() && tickOf(c, cursor[t]) < from) ++cursor[t];
      }
    }
    takeControls();
    Conductor::changes(data->song, inForce, scene, [&](uint16_t c, float v) {
      const uint16_t i = controlAt[c];
      if (ofTracks(brain.controlTable.at(i).nrpn)) {
        if (!clipOwnsNow(brain.controlTable.at(i).nrpn)) setPassing(i, v);
        return;
      }
      const uint8_t n = waiting.load();
      if (n < later.size()) later[n] = {i, v}, waiting = static_cast<uint8_t>(n + 1);
    });
    inForce = &data->song.scenes[static_cast<size_t>(&scene - data->song.scenes.data())];
  }
  // The controls as they stand: the scene's own where it sets them, else the song's.
  void takeControls() {
    if (!inForce) return;
    for (uint16_t i = 0; i < data->song.controls.size(); ++i) {
      if (waiting.load() && !ofTracks(brain.controlTable.at(controlAt[i]).nrpn)) continue;  // (what stands is not yet the scene's)
      float* v = &data->song.controls[i].second;
      for (auto& one : inForce->set)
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
  void put(uint8_t t, uint16_t clip, uint32_t in) {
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
      if (in == 0 || r == Restart::Restart) l.restart();
      else if (r == Restart::Free) {  // where it would be had it never been away, its drift apart
        l.restart();
        l.nextPos = static_cast<uint8_t>((in + l.rateTicks() - 1) / l.rateTicks() % l.curLen());
      }
    }
  }
  // What a track holds, into its clip.
  void take(uint8_t t) {
    if (onTrack[t] == NONE || !data->clips[onTrack[t]].grid) return;
    Grid& g = *data->clips[onTrack[t]].grid;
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
        if (onTrack[t] != NONE) return;  // (a scene started meanwhile)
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
        p.part = s.parts++;
        // (as the others: a song made of a set has clips that run on)
        const Restart r = s.clips.empty() || s.clips[0].restart == Restart::Free ? Restart::Free : Restart::Restart;
        s.clips.push_back({id, "steps", r});
        data->clips.push_back({id, std::make_unique<Grid>(), {}});
        s.scenes[s.order[conductor.entry()].scene].play.push_back(p);
        mapTracks();
        conductor.grew();
        onTrack[t] = p.clip;
        take(t);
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
