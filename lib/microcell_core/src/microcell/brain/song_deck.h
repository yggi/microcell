#pragma once
// The song a SongPlayer plays, for a controller's pads (scene_deck.h). A device that plays songs gives it to the
// surface (Surface::attachScenes) beside Brain::attachSong.
#include <algorithm>
#include <cstdint>

#include "scene_deck.h"
#include "song_player.h"
#include "song_show.h"

namespace mc {
namespace brain {

class SongDeck : public SceneDeck {
public:
  static_assert(BARS_MOST == songedit::BARS_MOST && TIMES_MOST == songedit::TIMES_MOST, "a turn stops where the song does");

  explicit SongDeck(SongPlayer& p) : songs(p) {}

  State state() const override {
    State s;
    const SongData* d = songs.song();
    if (!d) return s;
    const Conductor& at = songs.at();
    const Conductor::Spot spot = at.spot();
    const uint16_t next = at.next().entry;
    s.scenes = static_cast<uint8_t>(d->song.scenes.size());
    s.now = static_cast<uint8_t>(at.sceneOf(spot.entry));
    if (spot.goTo != Conductor::NONE) s.asked = static_cast<uint8_t>(at.sceneOf(spot.goTo));
    if (next != Conductor::NONE) s.next = static_cast<uint8_t>(at.sceneOf(next));
    s.bars = d->song.scenes[s.now].bars;
    s.bar = static_cast<uint8_t>(std::min<int>(at.barOfScene(), s.bars - 1));
    s.entries = static_cast<uint16_t>(d->song.order.size());
    if (!Conductor::isAside(spot.entry)) s.time = static_cast<uint8_t>(spot.time), s.times = d->song.order[spot.entry].times;
    s.entry = spot.goTo != Conductor::NONE ? spot.goTo : spot.entry;
    if (Conductor::isAside(s.entry)) s.entry = Conductor::NONE;
    s.held = songs.holding();
    s.soon = songs.isSoon();
    s.canCut = songs.canCut();
    s.ended = songs.ended();
    s.offered = songs.orderOffered();
    return s;
  }
  void name(uint8_t scene, char* out, size_t n) const override {
    char full[SongView::NAME] = "";
    if (const SongData* d = songs.song(); d && scene < d->song.scenes.size()) songview::name(full, d->song.scenes[scene].id);
    std::snprintf(out, n, "%s", full);
  }
  Clip clip(uint8_t t) const override {
    Clip c;
    songs.choices(t, c.which, c.of);
    c.joins = songs.isJoining(t);
    return c;
  }
  void go(uint8_t scene, bool other) override {
    if (const SongData* d = songs.song(); d && scene < d->song.scenes.size()) songs.go(songs.entryOf(scene), songs.isSoon() != other);
  }
  void goEntry(uint16_t entry) override { songs.go(entry); }
  void setBars(int bars) override { songs.setBars(bars); }
  void setTimes(int times) override { songs.setTimes(times); }
  bool switchClip(uint8_t t, int by) override { return songs.switchClip(t, by); }
  bool use(Tool t) override {
    if (!songs.song()) return false;
    switch (t) {
      case Tool::New: return songs.newScene();
      case Tool::Empty: return songs.newScene(true);
      case Tool::Add: return songs.addToOrder();
      case Tool::Cut: return songs.cutHere();
      case Tool::Hold: return songs.hold(!songs.holding()), true;
      case Tool::Soon: return songs.soon(!songs.isSoon()), true;
      case Tool::Keep:
      case Tool::Leave: {
        const bool any = songs.orderOffered();
        songs.keepPlayed(t == Tool::Keep);
        return any;
      }
    }
    return false;
  }

private:
  SongPlayer& songs;
};

}  // namespace brain
}  // namespace mc
