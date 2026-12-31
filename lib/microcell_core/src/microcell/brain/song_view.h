#pragma once
// A song playing (song_player.h) as a screen shows it: the order, the scenes, what each track plays and how far along it
// is, and what comes next. Plain numbers and short names, filled in the brain's task (song_show.h) and read by the
// screen's. Pure.
#include <cstdint>

namespace mc {
namespace brain {

struct SongView {
  static constexpr uint16_t ENTRIES = 256, NONE = 0xFFFF, ASIDE = 0x8000;  // ASIDE: a scene by itself, outside the order
  static constexpr uint8_t SCENES = 64, NAME = 16, COLUMNS = 32, HEIGHTS = 12, TRACKS = 8;
  struct Entry {
    uint8_t scene = 0, times = 1;
  };
  struct Scene {
    char name[NAME] = "";
    uint8_t bars = 1, tracks = 0;  // a bit a track it plays
    uint16_t entry = NONE;         // where the order plays it next, from where it is now; NONE where it never does
  };
  // What a track plays: its clip's name ("" none), its notes in so many columns, each a bit a height from the lowest,
  // and how far it is, 0 to 255
  struct Clip {
    char name[NAME] = "";
    uint16_t columns[COLUMNS] = {};
    uint8_t at = 0;
    uint8_t scenes = 0;            // how many scenes play it
    uint8_t which = 0, of = 0;     // of the clips the track plays anywhere, from 1; 0 off
    bool joins = false;            // another, or off, at the next bar line
  };
  bool on = false, held = false, ended = false;
  bool vary = true, soon = false;  // SongPlayer::vary, SongPlayer::soon
  bool canCut = false, writing = false;
  uint16_t offered = 0;            // entries of the order as it was played, waiting to be kept or not
  uint16_t entries = 0, entry = 0, next = NONE;  // next: the entry after this scene, NONE where the song ends
  uint8_t time = 0, bar = 0;                     // of the entry's times, and of the scene's bars
  uint8_t scenes = 0;
  uint32_t songBar = 0, songBars = 0;  // of one time through the order
  Entry order[ENTRIES];
  Scene scene[SCENES];
  Clip clip[TRACKS];

  bool aside() const { return entry != NONE && (entry & ASIDE); }
  uint8_t indexOf(uint16_t e) const { return static_cast<uint8_t>((e & ASIDE ? e & 0xFF : order[e % ENTRIES].scene) % SCENES); }
  const Scene& sceneOf(uint16_t e) const { return scene[indexOf(e)]; }
  uint8_t sceneNow() const { return indexOf(entry); }
};

}  // namespace brain
}  // namespace mc
