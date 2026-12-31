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

  void setBounds(mc::ui::Rect r) {
    bounds = r;
    list.setBounds(r);
  }

  // The presets, then the card's patterns by name; the track the pattern goes to, by its words.
  void show(const std::vector<mc::brain::Pattern>& presets, std::vector<std::string> saved, const std::string& track, bool cardReady,
            const std::string& note) {
    std::vector<std::string> names;
    for (const auto& p : presets) names.push_back(p.name);
    for (auto& n : saved) names.push_back(std::move(n));
    list.show(std::move(names), presets.size(), "preset");
    trackName = track;
    ready = cardReady;
    message = note;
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
  int choice() const { return list.choice(); }
  bool chosenIsPreset() const { return list.chosenIsMarked(); }
  std::string chosenName() const { return list.chosenName(); }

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
    list.draw(d);
    // the chosen pattern's steps
    const auto p = list.detailsArea();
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
    ui::key(d, list.button(0, 3), line, list.choice() >= 0 ? ui::Look::Main : ui::Look::Off);
    std::snprintf(line, sizeof(line), "Save %s as new", trackName.substr(0, trackName.find(' ')).c_str());
    ui::key(d, list.button(1, 3), line, ready ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, list.button(2, 3), "Back");
    return true;
  }
  const mc::ui::Rect& area() const { return bounds; }

  Ask tap(int x, int y) {
    if (ui::hit(list.button(2, 3), x, y)) return Ask::Back;
    if (ui::hit(list.button(0, 3), x, y)) return list.choice() >= 0 && shownOk ? Ask::Load : Ask::None;
    if (ui::hit(list.button(1, 3), x, y)) return ready ? Ask::SaveNew : Ask::None;
    bool asked = false;
    dirty = list.tap(x, y, asked) || dirty;
    if (asked) return Ask::Choose;
    return Ask::None;
  }

private:
  mc::ui::Rect bounds{0, 0, W, H};
  ui::NameList list;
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
};

}  // namespace fifth
