#pragma once
// A song playing, as a controller's pads take hold of it: its scenes by their place in the song, what a tap does, and
// what it says back. A surface knows no more of songs than this (pages/scenes.h); song_deck.h is it over a SongPlayer.
// All of it is called in the brain's task. Pure.
#include <cstddef>
#include <cstdint>

namespace mc {
namespace brain {

class SceneDeck {
public:
  static constexpr uint8_t NONE = 0xFF, BARS_MOST = 128, TIMES_MOST = 99;  // (as song_edit.h)
  struct State {
    uint8_t scenes = 0;           // how many; none: no song
    uint8_t now = NONE;           // the one playing
    uint8_t asked = NONE;         // the one chosen by hand, waited for
    uint8_t next = NONE;          // the one to follow, asked for or not; NONE where the song ends
    uint8_t bar = 0, bars = 1;    // of the scene playing
    uint8_t time = 0, times = 0;  // of its entry in the order; times 0: it plays outside the order
    uint16_t entry = 0, entries = 0;  // its entry, or the one asked for
    bool held = false, soon = false, canCut = false, ended = false;
    uint16_t offered = 0;         // entries of an order as it was played, to be kept or not
  };
  struct Clip {
    uint8_t which = 0, of = 0;  // of the clips a track plays anywhere in the song, from 1; which 0: none
    bool joins = false;         // changed, heard from the next bar line
  };
  enum class Tool : uint8_t { New, Empty, Add, Cut, Hold, Soon, Keep, Leave };

  virtual ~SceneDeck() = default;
  virtual State state() const = 0;
  virtual void name(uint8_t scene, char* out, size_t n) const = 0;
  virtual Clip clip(uint8_t track) const = 0;
  // To a scene, where the order has it next, else by itself. `other`: at the next bar line where scenes wait for the
  // end of the one playing, and the other way round.
  virtual void go(uint8_t scene, bool other) = 0;
  virtual void goEntry(uint16_t entry) = 0;
  virtual void setBars(int bars) = 0;
  virtual void setTimes(int times) = 0;
  virtual bool switchClip(uint8_t track, int by) = 0;
  virtual bool use(Tool t) = 0;  // false: nothing it could do
};

}  // namespace brain
}  // namespace mc
