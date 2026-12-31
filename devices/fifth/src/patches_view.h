#pragma once
// The Patches screen, opened from the Sound page: the default of the SAM2695's instrument the active
// track plays (external gear has none), then the patches saved on the card for what plays the track, a
// tap choosing one and showing its values on the right. Load gives it to the track and stays, so the
// next can be tried; Put back gives the sound the track had when the screen was opened; Save as new
// keeps the track's sound under a name typed on the screen. brain_mode.h does each.
#include <M5Unified.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <microcell/brain/patch.h>
#include <microcell/ui/face.h>

#include "screen.h"
#include "screens.h"

namespace fifth {

class PatchesView {
public:
  enum class Ask : uint8_t { None, Choose, Load, PutBack, SaveNew, Back };

  void setBounds(mc::ui::Rect r) {
    bounds = r;
    list.setBounds(r);
  }

  // The built-in the track plays (empty for none), the card's patches, the track by its words.
  void show(const std::string& builtin, std::vector<std::string> saved, const std::string& track, bool cardReady, const std::string& note) {
    if (!builtin.empty()) saved.insert(saved.begin(), builtin);
    list.show(std::move(saved), builtin.empty() ? 0 : 1, "default");
    trackName = track;
    ready = cardReady;
    message = note;
    dirty = true;
  }
  void say(const std::string& note) {
    message = note;
    dirty = true;
  }
  const std::string& note() const { return message; }
  void preview(const mc::brain::Patch& p, bool ok) {
    shown = p;
    shownOk = ok;
    dirty = true;
  }
  void canPutBack(bool can) {
    putBack = can;
    dirty = true;
  }
  void choose(const std::string& name) { list.choose(name); }
  void redraw() { dirty = true; }
  int choice() const { return list.choice(); }
  bool chosenIsDefault() const { return list.chosenIsMarked(); }
  std::string chosenName() const { return list.chosenName(); }

  bool draw(lgfx::LovyanGFX& d) {
    if (!dirty) return false;
    dirty = false;
    d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, pal::BG);
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::TEXT, pal::BG);
    d.drawString("Patches", bounds.x + 24, bounds.y + 38);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::BG);
    d.drawString(message.c_str(), bounds.x + 260, bounds.y + 40);
    list.draw(d);
    const auto p = list.detailsArea();
    d.fillRoundRect(p.x, p.y, p.w, p.h, 12, pal::SURFACE);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    d.drawString(list.choice() < 0 ? "No patch saved for external gear yet" : chosenName().c_str(), p.x + 20, p.y + 16);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::SURFACE);
    if (shownOk) {
      d.drawString(instrument().c_str(), p.x + 20, p.y + 54);
      drawValues(d, {p.x + 20, p.y + 96, p.w - 40, p.h - 112});
    } else if (list.choice() >= 0) {
      d.drawString("Not readable", p.x + 20, p.y + 54);
    }
    const std::string t = trackName.substr(0, trackName.find(' '));
    ui::key(d, list.button(0, 4), ("Load into " + t).c_str(), shownOk ? ui::Look::Main : ui::Look::Off);
    ui::key(d, list.button(1, 4), "Put back", putBack ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, list.button(2, 4), ("Save " + t + " as").c_str(), ready ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, list.button(3, 4), "Back");
    return true;
  }
  const mc::ui::Rect& area() const { return bounds; }

  Ask tap(int x, int y) {
    if (ui::hit(list.button(3, 4), x, y)) return Ask::Back;
    if (ui::hit(list.button(0, 4), x, y)) return shownOk ? Ask::Load : Ask::None;
    if (ui::hit(list.button(1, 4), x, y)) return putBack ? Ask::PutBack : Ask::None;
    if (ui::hit(list.button(2, 4), x, y)) return ready ? Ask::SaveNew : Ask::None;
    bool asked = false;
    dirty = list.tap(x, y, asked) || dirty;
    return asked ? Ask::Choose : Ask::None;
  }

private:
  mc::ui::Rect bounds{0, 0, W, H};
  ui::NameList list;
  std::string trackName, message;
  bool ready = false, dirty = true, shownOk = false, putBack = false;
  mc::brain::Patch shown;

  std::string instrument() const {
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
  void drawValues(lgfx::LovyanGFX& d, mc::ui::Rect r) const {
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
};

}  // namespace fifth
