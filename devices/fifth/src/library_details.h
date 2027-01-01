#pragma once
// What the Library says of the one chosen (library_view.h): lines, and under them a pattern's steps or a sound's values.
#include <M5Unified.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include <microcell/brain/patch.h>
#include <microcell/brain/pattern.h>
#include <microcell/brain/song.h>
#include <microcell/brain/song_clips.h>
#include <microcell/gear/gm.h>
#include <microcell/ui/face.h>

#include "screen.h"

namespace fifth::library {

struct Details {
  std::vector<std::string> lines;  // "left|right": a row of a table
  std::optional<mc::brain::Pattern> steps;
  std::optional<mc::brain::Patch> sound;
  bool ok = true;  // it reads, so it can be loaded
};

// What a song holds, a line each, for the details beside the list.
inline std::vector<std::string> describeSong(const mc::brain::Song& s) {
  std::vector<std::string> out;
  auto ctl = [&](const char* id, float none) {
    for (const auto& c : s.controls)
      if (c.first == id) return c.second;
    return none;
  };
  char line[96];
  if (!s.saved.empty()) {
    std::string when = s.saved;
    if (when.size() >= 16) when = when.substr(0, 10) + " " + when.substr(11, 5);
    std::snprintf(line, sizeof(line), "Saved %s%s%s", when.c_str(), s.firmware.empty() ? "" : "   firmware ", s.firmware.c_str());
    out.push_back(line);
  }
  static constexpr const char* NOTES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  static constexpr const char* SCALES[] = {"chromatic", "major", "minor", "dorian", "mixolydian", "pentatonic"};
  const int root = static_cast<int>(ctl("keys.root", 48)), scale = static_cast<int>(ctl("keys.scale", 1));
  std::snprintf(line, sizeof(line), "%d bpm   swing %d%%   %s %s", static_cast<int>(ctl("clock.bpm", 120)),
                static_cast<int>(ctl("clock.swing", 50)), NOTES[((root % 12) + 12) % 12], SCALES[scale >= 0 && scale < 6 ? scale : 1]);
  out.push_back(line);
  uint32_t bars = 0;
  for (const auto& e : s.order) bars += static_cast<uint32_t>(e.times) * s.scenes[e.scene].bars;
  const unsigned scenes = static_cast<unsigned>(s.scenes.size());
  if (s.laps) std::snprintf(line, sizeof(line), "%u scene%s   %u bars, %u time%s", scenes, scenes == 1 ? "" : "s", static_cast<unsigned>(bars), s.laps, s.laps == 1 ? "" : "s");
  else std::snprintf(line, sizeof(line), "%u scene%s   %u bars, round and round", scenes, scenes == 1 ? "" : "s", static_cast<unsigned>(bars));
  out.push_back(line);
  static constexpr const char* ROUTES[7] = {"SAM", "L6M", "EXT", "A+C", "D", "CEL", "CHP"};
  for (int t = 0; t < 8; ++t) {
    char id[24];
    auto tc = [&](const char* what, float none) {
      std::snprintf(id, sizeof(id), "t%d.%s", t + 1, what);
      return static_cast<int>(ctl(id, none));
    };
    const int kept = tc("route", t < 4 ? 0 : 2), route = kept >= 0 && kept < 7 ? kept : 0, ch = tc("channel", t + 1), prog = tc("program", 0) & 127;
    char sound[40];
    if ((route == 0 || route == 3) && ch == 10) std::snprintf(sound, sizeof(sound), "%s", mc::gm::drumKitName(static_cast<uint8_t>(prog)));
    else if (route == 0 || route == 3) std::snprintf(sound, sizeof(sound), "%03d %s", prog, mc::gm::PATCH_NAMES[prog]);
    else std::snprintf(sound, sizeof(sound), "ch %d prog %d", ch, prog);
    for (const auto& in : s.instruments)
      if (mc::brain::trackOfName(in.first) == t && route == 5) std::snprintf(sound, sizeof(sound), "%s", in.second.c_str());
    std::string chain;  // the processors its notes pass
    for (const auto& p : s.processors)
      if (mc::brain::trackOfName(p.first) == t)
        for (const std::string& name : p.second)
          if (!name.empty()) chain += " + " + name;
    if (!chain.empty()) std::snprintf(sound + std::strlen(sound), sizeof(sound) - std::strlen(sound), "%s", chain.c_str());
    std::vector<uint16_t> clips;
    for (const auto& scene : s.scenes)
      for (const auto& p : scene.play)
        if (mc::brain::trackOfName(s.tracks[p.track]) == t && std::find(clips.begin(), clips.end(), p.clip) == clips.end()) clips.push_back(p.clip);
    char what[32] = "-";
    if (!clips.empty()) std::snprintf(what, sizeof(what), "%u clip%s", static_cast<unsigned>(clips.size()), clips.size() == 1 ? "" : "s");
    std::snprintf(line, sizeof(line), "T%d %s %s|%s", t + 1, ROUTES[route], sound, what);
    out.push_back(line);
  }
  return out;
}

// A scene kept by itself: how long, and what each track plays in it.
inline std::vector<std::string> describeScene(const mc::brain::SongData& d) {
  static constexpr const char* RATES[6] = {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
  const auto& one = d.song.scenes[0];
  std::vector<std::string> out{std::to_string(one.bars) + (one.bars == 1 ? " bar" : " bars")};
  char line[96];
  for (const auto& p : one.play) {
    const auto& clip = d.clips[p.clip];
    int t = mc::brain::trackOfName(d.song.tracks[p.track]), lanes = 0;
    if (clip.grid) {
      for (const auto& l : clip.grid->lanes) lanes += l.used;
      std::snprintf(line, sizeof(line), "T%d %s|%u steps at %s%s", t + 1, d.song.clips[p.clip].id.c_str(), clip.grid->length, RATES[clip.grid->rate % 6], lanes ? ", with Euclid" : "");
    } else {
      std::snprintf(line, sizeof(line), "T%d %s|%u notes", t + 1, d.song.clips[p.clip].id.c_str(), static_cast<unsigned>(clip.notes.notes.size()));
    }
    out.push_back(line);
  }
  if (one.play.empty()) out.push_back("Nothing on any track");
  return out;
}
inline std::string describePattern(const mc::brain::Pattern& p) {
  static constexpr const char* RATES[6] = {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
  char line[96];
  std::snprintf(line, sizeof(line), "%u steps at %s, %d play%s", p.length, RATES[p.rate % 6], p.playing(), p.drums ? ", for a drum track" : "");
  return line;
}

// the steps sixteen to a row, a playing step lit with its note (a drum step its drums' count), a
// tie's band across the steps it holds over
inline void drawSteps(lgfx::LovyanGFX& d, mc::ui::Rect r, const mc::brain::Pattern& shown) {
  const int rows = shown.length > 16 ? 2 : 1, gap = 6, w = (r.w - 15 * gap) / 16, h = std::min(120, (r.h - (rows - 1) * 12) / rows);
  const uint16_t lit = shown.drums ? col(mc::ui::theme::category(330)) : col(mc::ui::theme::category(210));
  for (int i = 0; i < shown.length && i < 32; ++i) {
    const int x = r.x + (i % 16) * (w + gap), y = r.y + (i / 16) * (h + 12);
    const mc::brain::SetStep* st = nullptr;
    for (const auto& s : shown.steps)
      if (s.index == i && s.active) st = &s;
    bool held = false;
    for (const auto& s : shown.steps)
      if (s.active && s.tieSteps > 1 && i > s.index && i < s.index + s.tieSteps) held = true;
    const uint16_t fill = st ? lit : held ? col(tones::RAISED) : pal::DIM;
    d.fillRoundRect(x, y, w, h, 6, fill);
    if (held) d.fillRect(x - gap, y + h / 2 - 4, w + gap, 8, col(tones::WHITE_KEY));
    if (st && st->tieSteps > 1) d.fillRect(x + w / 2, y + h / 2 - 4, w - w / 2, 8, col(tones::WHITE_KEY));
    if (i % 4 == 0) d.fillRect(x + 4, y + h - 6, w - 8, 3, st ? pal::BG : pal::TEXT);
    if (!st || !st->noteCount) continue;
    char nb[8];
    if (shown.drums) {
      std::snprintf(nb, sizeof(nb), "%u", st->noteCount);
    } else {
      static constexpr const char* N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      std::snprintf(nb, sizeof(nb), "%s%d", N[st->notes[0] % 12], st->notes[0] / 12 - 1);
    }
    d.setFont(w >= 40 ? &fonts::DejaVu18 : &fonts::DejaVu12);
    d.setTextDatum(top_center);
    d.setTextColor(pal::BG, fill);
    d.drawString(nb, x + w / 2, y + 8);
    if (!shown.drums && st->noteCount > 1) {
      std::snprintf(nb, sizeof(nb), "+%u", st->noteCount - 1u);
      d.setFont(&fonts::DejaVu12);
      d.drawString(nb, x + w / 2, y + 30);
    }
  }
}

// What a sound is of.
inline std::string instrumentOf(const mc::brain::Patch& shown) {
  using mc::brain::PatchFor;
  char b[64];
  const int prog = shown.program(), bank = std::max<int>(0, shown.values[mc::brain::PATCH_BANK]);
  if (shown.what == PatchFor::SamDrums) std::snprintf(b, sizeof(b), "SAM2695 drum kit: %s", mc::gm::drumKitName(shown.program()));
  else if (shown.what == PatchFor::External) std::snprintf(b, sizeof(b), "External gear, program %d, bank %d", prog, bank);
  else if (shown.what == PatchFor::Cells) std::snprintf(b, sizeof(b), "Cells: %s", shown.instrument.empty() ? std::to_string(prog).c_str() : shown.instrument.c_str());
  else if (shown.what == PatchFor::Chip) std::snprintf(b, sizeof(b), "Chip, preset %d", prog);
  else if (bank) std::snprintf(b, sizeof(b), "SAM2695, %03d of bank %d", prog, bank);
  else std::snprintf(b, sizeof(b), "SAM2695, %03d %s", prog, mc::gm::PATCH_NAMES[prog & 127]);
  return b;
}


// Every value but the program, two columns: its name, its number and a bar, from the middle where 64
// leaves the instrument as it is; bright where it does something, quiet where it does not.
inline void drawValues(lgfx::LovyanGFX& d, mc::ui::Rect r, const mc::brain::Patch& shown) {
  using namespace mc::brain;
  static constexpr int ROWS = 7;
  const int gap = 40, w = (r.w - gap) / 2, h = r.h / ROWS;
  int at = 0;
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
    const auto& q = PATCH_PARAMS[i];
    if (i == PATCH_BANK || i == PATCH_PROGRAM || !patchHolds(shown.what, i) || shown.values[i] < 0) continue;
    const int x = r.x + (at / ROWS) * (w + gap), y = r.y + (at % ROWS) * h, v = shown.values[i];
    ++at;
    const bool middle = q.neutral == 64, does = v != (middle ? 64 : 0);
    const uint16_t ink = does ? pal::TEXT : pal::MUTED;
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(ink, pal::SURFACE);
    d.setTextDatum(top_left);
    d.drawString(q.label, x, y);
    char b[8];
    std::snprintf(b, sizeof(b), "%d", v);
    d.setTextDatum(top_right);
    d.drawString(b, x + w, y);
    const int by = y + 27, from = middle ? 64 : 0, a = x + w * std::min(v, from) / 127;
    d.fillRect(x, by, w, 5, pal::DIM);
    if (does) d.fillRect(a, by, std::max(2, w * std::abs(v - from) / 127), 5, pal::AMBER);
  }
}

inline void drawDetails(lgfx::LovyanGFX& d, mc::ui::Rect r, const std::string& name, const Details& what) {
  d.setFont(&fonts::DejaVu24);
  d.setTextDatum(top_left);
  d.setTextColor(pal::TEXT, pal::SURFACE);
  d.drawString(name.c_str(), r.x, r.y);
  d.setFont(&fonts::DejaVu18);
  int y = r.y + 38;
  for (const auto& l : what.lines) {
    const auto bar = l.find('|');
    d.setTextDatum(top_left);
    d.setTextColor(bar != std::string::npos ? pal::TEXT : pal::MUTED, pal::SURFACE);
    d.drawString(l.substr(0, bar).c_str(), r.x, y);
    if (bar != std::string::npos) {
      d.setTextDatum(top_right);
      d.setTextColor(pal::MUTED, pal::SURFACE);
      d.drawString(l.substr(bar + 1).c_str(), r.x + r.w, y);
    }
    y += 30;
  }
  const mc::ui::Rect under{r.x, y + 10, r.w, r.y + r.h - y - 10};
  if (what.steps) drawSteps(d, under, *what.steps);
  if (what.sound) drawValues(d, under, *what.sound);
}

}  // namespace fifth::library
