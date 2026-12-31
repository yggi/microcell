// The size of everything a finger can touch on fifth's face, in millimetres on the Tab5's screen
// (tools/fifth_face/fingers.sh): each page's hit test asked at every other pixel (FaceView::targetAt, the
// very one a touch goes through), each target as wide and as tall as it answers through its middle.
// Prints each page's smallest and fails when one is under mc::ui::FINGER_MM and not in KEYS.
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>

#include "controls.h"
#include "face_view.h"

static mc::ControlTable table(fifth::FIFTH);
static int failures = 0;
static bool notesUp = false, drumsAcross = false;

// Narrower on purpose: piano keys and a roll's 32 columns, and an octave's eight notes up the touch surface,
// which a finger slides along; the surface's sixteen drums are 6.3 mm.
static bool allowed(const std::string& name, bool drums) {
  if ((notesUp || drumsAcross) && name.rfind("pad ", 0) == 0) return true;
  return name.rfind("keys ", 0) == 0 || (!drums && (name.rfind("details key ", 0) == 0 || name.rfind("steps ", 0) == 0));
}

static void measure(fifth::FaceView& v, const fifth::FaceState& s, const char* what) {
  struct Box { int x0 = 1 << 20, x1 = -1, y0 = 1 << 20, y1 = -1; };
  std::map<std::string, Box> found;
  constexpr int BY = 2;
  for (int y = 64; y < fifth::H; y += BY)
    for (int x = 0; x < fifth::W; x += BY) {
      const std::string t = v.targetAt(x, y, s);
      if (t.empty()) continue;
      auto& b = found[t];
      b.x0 = std::min(b.x0, x), b.x1 = std::max(b.x1, x + BY), b.y0 = std::min(b.y0, y), b.y1 = std::max(b.y1, y + BY);
    }
  const float mm = mc::ui::pxPerMm(fifth::W, fifth::H, fifth::DIAGONAL_IN);
  std::string least;
  float leastMm = 1e9f;
  for (const auto& [name, b] : found) {
    const float w = (b.x1 - b.x0) / mm, h = (b.y1 - b.y0) / mm, side = std::min(w, h);
    // a pixel or two is lost to the grid the page is asked on
    const bool small = side < mc::ui::FINGER_MM - BY / mm;
    if (small && !allowed(name, s.drums)) std::printf("FAIL  %-22s %s: %.1f x %.1f mm\n", what, name.c_str(), w, h), ++failures;
    if (side < leastMm && !allowed(name, s.drums)) leastMm = side, least = name;
  }
  std::printf("ok    %-22s %3d targets, the smallest %s: %.1f mm\n", what, static_cast<int>(found.size()), least.c_str(), leastMm);
}

int main() {
  mc::ui::Face f;
  std::string err;
  if (!mc::ui::readFace(std::string(fifth::FACE_JSON), f, err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
  fifth::FaceView v(table, f);
  v.setBounds(mc::ui::Rect{0, 64, fifth::W, fifth::H - 64});
  fifth::FaceState s;
  for (uint16_t i = 0; i < table.size(); ++i) s.values[i] = table.at(i).def;
  s.cellsLoaded = true, s.cellsBars = 32;
  // a song of more than a page of entries and of scenes
  s.song.on = true, s.song.entries = 24, s.song.scenes = 12;
  for (int i = 0; i < 24; ++i) s.song.order[i] = {static_cast<uint8_t>(i % 12), static_cast<uint8_t>(1 + i % 4)};
  for (int i = 0; i < 12; ++i) s.song.scene[i].bars = static_cast<uint8_t>(1 + i * 3), s.song.scene[i].entry = static_cast<uint16_t>(i);
  for (const auto& c : f.choices) {
    v.choose(c.id);
    // a melodic track, 16 steps and 8 lanes; a drum track, 32 and 16 (its program the kits); an external one
    s.drums = false, s.length = 16, s.laneCount = 8, s.laneLen = 16, s.tracks[0].route = 0, s.tracks[0].channel = 1;
    measure(v, s, c.id.c_str());
    if (c.id == "touch") {  // each kind of way, across and up: notes, chords, a track's value, the SAM2695's
      auto ways = [&](float x, float y, const char* what) {
        s.values[table.indexOfNrpn(mc::brain::N_TOUCH_X)] = x, s.values[table.indexOfNrpn(mc::brain::N_TOUCH_Y)] = y;
        v.draw(s);
        measure(v, s, what);
      };
      ways(20, 21, "touch, chords up");
      ways(1, 2, "touch, values");
      ways(21, 4, "touch, chords across");
      notesUp = true;
      ways(3, 20, "touch, notes up");
      notesUp = false;
      s.drums = drumsAcross = true;
      ways(20, 1, "touch, drums");
      s.drums = drumsAcross = false;
      ways(20, 1, "touch, notes");
    }
    if (c.id == "sound") {
      s.tracks[0].route = 2;
      measure(v, s, "sound, external");
    }
    if (c.id == "sound" || c.id == "tone") {  // its other face: a track on the Cells route, its instrument's knobs
      const int route = table.indexOfNrpn(mc::brain::TRACK_NRPN_BASE + mc::brain::TP_ROUTE);
      s.values[route] = 5, s.tracks[0].route = 5;  // (mc::brain::routes::Cells)
      v.draw(s);
      measure(v, s, (c.id + ", cells").c_str());
      s.values[route] = table.at(static_cast<uint16_t>(route)).def, s.tracks[0].route = 0;
      v.draw(s);
    }
    s.drums = true, s.length = 32, s.laneCount = 16, s.laneLen = 32, s.tracks[0].route = 0, s.tracks[0].channel = 10;
    if (c.id == "play" || c.id == "sound" || c.id == "steps" || c.id == "euclid") measure(v, s, (c.id + ", drums").c_str());
    if (c.id == "play" || c.id == "steps")
      for (bool drums : {false, true}) {
        s.drums = drums, s.length = 16, s.step = 3;
        v.draw(s);
        measure(v, s, (c.id + (drums ? ", a drum step" : ", a step")).c_str());
        s.step = 0xFF;
        v.draw(s);
      }
  }
  return failures ? 1 : 0;
}
