#pragma once
// One of the songs a card holds, as the Songs screen lists it (songs_view.h) and the card's code finds it (songs.h). Pure.
#include <string>

namespace fifth::songs {

struct Kept {
  std::string name;
  bool set = false;  // a set, saved before there were songs
  bool operator==(const Kept& o) const { return name == o.name && set == o.set; }
};

}  // namespace fifth::songs
