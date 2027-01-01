#pragma once
// A song's chains of cells processors (song.h `processors`): what its tracks' links hold said by name as it is taken,
// and the links put on the slots those names are in here as it is given. A slot's number is this card's alone; a name
// and the piece the song brings are not. Which slots there are is the device's to say. Pure.
#include <map>
#include <string>
#include <vector>

#include "controls.h"
#include "song.h"

namespace mc {
namespace brain {
namespace songchains {

inline std::string control(const std::string& track, size_t link) { return track + ".p" + std::to_string(link + 1); }
inline bool isLink(const std::string& id) { return id.size() == 5 && trackOfName(id.substr(0, 2)) >= 0 && id[2] == '.' && id[3] == 'p' && id[4] >= '1' && id[4] <= '0' + TRACK_CHAIN; }

// The names of what its links hold, from its controls: nameOf(slot) is "" for none and for a link the device has itself
// (the track's own steps), which its control says.
template <typename NameOf>
void name(Song& s, NameOf nameOf) {
  s.processors.clear();
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    const std::string track = "t" + std::to_string(t + 1);
    std::vector<std::string> links;
    for (const auto& c : s.controls)
      if (isLink(c.first) && c.first.compare(0, 2, track) == 0 && c.second > 0) {
        const std::string is = nameOf(static_cast<int>(c.second));
        const size_t k = static_cast<size_t>(c.first[4] - '1');
        if (is.empty()) continue;
        if (links.size() <= k) links.resize(k + 1);
        links[k] = is;
      }
    if (!links.empty()) s.processors.emplace_back(track, std::move(links));
  }
}

// Its links on the slots their pieces are in now: slotOf(name, was) says which, `was` where the song had it (-1: it says
// nowhere), below 0 where there is none. A scene that puts one of those on a link follows it. False, and nothing
// changed, where one is in none: the device puts it in one first, and asks again.
template <typename SlotOf>
bool fit(Song& s, SlotOf slotOf) {
  std::map<std::string, int> on;
  std::map<int, int> moved;
  bool all = true;
  for (const auto& [track, links] : s.processors) {
    if (trackOfName(track) < 0) continue;
    for (size_t k = 0; k < links.size() && k < TRACK_CHAIN; ++k) {
      if (links[k].empty()) continue;
      const std::string id = control(track, k);
      int was = -1;
      for (const auto& c : s.controls)
        if (c.first == id) was = static_cast<int>(c.second);
      const int now = slotOf(links[k], was);
      if (now < 0) all = false;
      on[id] = now;
      if (was > 0) moved[was] = now;
    }
  }
  if (!all) return false;
  for (auto& scene : s.scenes)
    for (auto& [at, value] : scene.set)
      if (isLink(s.controls[at].first))
        if (const auto to = moved.find(static_cast<int>(value)); to != moved.end()) value = static_cast<float>(to->second);
  for (const auto& [id, slot] : on) {
    bool there = false;
    for (auto& c : s.controls)
      if (c.first == id) c.second = static_cast<float>(slot), there = true;
    if (!there) s.controls.emplace_back(id, static_cast<float>(slot));
  }
  return true;
}

}  // namespace songchains
}  // namespace brain
}  // namespace mc
