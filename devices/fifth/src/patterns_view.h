#pragma once
// The Patterns screen, opened from the Steps page: the patterns fifth brings (four on the floor, a
// bassline, a chord pad, an arpeggio, a melody) and those saved on the card, a tap choosing one and
// showing its steps on the right. Load puts the chosen pattern into the active track (its steps, length
// and rate; its sound stays), Save as new keeps the active track's pattern under a name typed on the
// screen. brain_mode.h asks before anything is replaced.
#include <M5Unified.h>
#include <cstdio>
#include <string>
#include <vector>

#include <microcell/brain/pattern.h>
#include <microcell/ui/face.h>

#include "screen.h"
#include "screens.h"

namespace fifth {

class PatternsView {
public:
  enum class Ask : uint8_t { None, Choose, Load, SaveNew, Back };

  void setBounds(mc::ui::Rect r) { bounds = r; }

  // The presets, then the card's patterns by name; the track the pattern goes to, by its words.
  void show(const std::vector<mc::brain::Pattern>& presets, std::vector<std::string> saved, const std::string& track, bool cardReady,
            const std::string& note) {
    names.clear();
    for (const auto& p : presets) names.push_back(p.name);
    presetCount = presets.size();
    for (auto& n : saved) names.push_back(std::move(n));
    trackName = track;
    ready = cardReady;
    message = note;
    if (chosen >= static_cast<int>(names.size())) chosen = 0;
    if (page * PER_PAGE >= names.size()) page = 0;
    dirty = true;
  }
  void say(const std::string& note) {
    message = note;
    dirty = true;
  }
  void preview(const mc::brain::Pattern& p, bool ok) {
    shown = p;
    shownOk = ok;
    dirty = true;
  }
  void redraw() { dirty = true; }
  int choice() const { return chosen; }
  bool chosenIsPreset() const { return chosen >= 0 && static_cast<size_t>(chosen) < presetCount; }
  std::string chosenName() const { return chosen >= 0 && chosen < static_cast<int>(names.size()) ? names[chosen] : std::string(); }

  bool draw(lgfx::LovyanGFX& d) {
    if (!dirty) return false;
    dirty = false;
    d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, pal::BG);
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::TEXT, pal::BG);
    d.drawString("Patterns", bounds.x + 24, bounds.y + 38);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::BG);
    d.drawString(message.c_str(), bounds.x + 260, bounds.y + 40);
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const size_t i = page * PER_PAGE + row;
      if (i >= names.size()) break;
      const auto r = cell(row);
      const bool on = static_cast<int>(i) == chosen;
      const uint16_t fill = on ? pal::AMBER : pal::SURFACE;
      d.fillRoundRect(r.x, r.y, r.w, r.h, 10, fill);
      if (!on) d.drawRoundRect(r.x, r.y, r.w, r.h, 10, pal::BORDER);
      d.setFont(&fonts::DejaVu24);
      d.setTextDatum(middle_left);
      d.setTextColor(on ? pal::BG : pal::TEXT, fill);
      d.drawString(names[i].c_str(), r.x + 18, r.y + r.h / 2);
      if (i < presetCount) {
        d.setFont(&fonts::DejaVu18);
        d.setTextDatum(middle_right);
        d.setTextColor(on ? pal::BG : pal::MUTED, fill);
        d.drawString("preset", r.x + r.w - 16, r.y + r.h / 2);
      }
    }
    if (names.size() > PER_PAGE) ui::key(d, pageKey(), "More");
    // the chosen pattern's steps
    const auto p = detailsArea();
    d.fillRoundRect(p.x, p.y, p.w, p.h, 12, pal::SURFACE);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    d.drawString(chosenName().c_str(), p.x + 20, p.y + 16);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::SURFACE);
    static constexpr const char* RATES[6] = {"1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T"};
    char line[96];
    if (shownOk) {
      std::snprintf(line, sizeof(line), "%u steps at %s, %d play%s", shown.length, RATES[shown.rate % 6], shown.playing(),
                    shown.drums ? ", for a drum track" : "");
      d.drawString(line, p.x + 20, p.y + 54);
      drawSteps(d, {p.x + 20, p.y + 96, p.w - 40, p.h - 116});
    } else {
      d.drawString("Not readable", p.x + 20, p.y + 54);
    }
    std::snprintf(line, sizeof(line), "Load into %s", trackName.c_str());
    ui::key(d, button(0), line, chosen >= 0 ? ui::Look::Main : ui::Look::Off);
    std::snprintf(line, sizeof(line), "Save %s as new", trackName.substr(0, trackName.find(' ')).c_str());
    ui::key(d, button(1), line, ready ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, button(2), "Back");
    return true;
  }
  const mc::ui::Rect& area() const { return bounds; }

  Ask tap(int x, int y) {
    if (button(2).contains(x, y)) return Ask::Back;
    if (button(0).contains(x, y)) return chosen >= 0 && shownOk ? Ask::Load : Ask::None;
    if (button(1).contains(x, y)) return ready ? Ask::SaveNew : Ask::None;
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const size_t i = page * PER_PAGE + row;
      if (i >= names.size()) break;
      if (cell(row).contains(x, y)) {
        chosen = static_cast<int>(i);
        dirty = true;
        return Ask::Choose;
      }
    }
    if (names.size() > PER_PAGE && pageKey().contains(x, y)) {
      page = (page + 1) * PER_PAGE < names.size() ? page + 1 : 0;
      dirty = true;
    }
    return Ask::None;
  }

private:
  static constexpr size_t PER_PAGE = 8;
  static constexpr int LIST_W = 420, TOP = 84;
  mc::ui::Rect bounds{0, 0, W, H};
  std::vector<std::string> names;
  size_t presetCount = 0, page = 0;
  int chosen = 0;
  std::string trackName, message;
  bool ready = false, dirty = true, shownOk = false;
  mc::brain::Pattern shown;

  // the steps sixteen to a row, a playing step lit with its note (a drum step its drums' count), a
  // tie's band across the steps it holds over
  void drawSteps(lgfx::LovyanGFX& d, mc::ui::Rect r) const {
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
  mc::ui::Rect cell(size_t row) const {
    const int gap = 10, h = (bounds.h - TOP - 16 - 70 - static_cast<int>(PER_PAGE) * gap) / static_cast<int>(PER_PAGE);
    return {bounds.x + 24, bounds.y + TOP + static_cast<int>(row) * (h + gap), LIST_W, h};
  }
  mc::ui::Rect pageKey() const { return {bounds.x + 24, bounds.y + bounds.h - 16 - 64, LIST_W, 64}; }
  mc::ui::Rect detailsArea() const {
    const int x = bounds.x + 24 + LIST_W + 24;
    return {x, bounds.y + TOP, bounds.x + bounds.w - 24 - x, bounds.h - TOP - 16 - 64 - 14};
  }
  mc::ui::Rect button(uint8_t b) const {
    const auto p = detailsArea();
    const int gap = 12, w = (p.w - 2 * gap) / 3;
    return {p.x + b * (w + gap), bounds.y + bounds.h - 16 - 64, w, 64};
  }
};

}  // namespace fifth
