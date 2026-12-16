#pragma once
// The Settings screen, from the header: whether the screen follows the controller's pages (the
// Launchkey's encoder bank moved from Sound to Tone turns fifth to its Tone page too), the way to the
// hardware test (a restart, asked first), and what fifth is and sees: its firmware, the controller,
// the computer, the card.
#include <M5Unified.h>
#include <string>
#include <vector>

#include <microcell/ui/face.h>

#include "screen.h"
#include "screens.h"

namespace fifth {

class SettingsView {
public:
  enum class Ask : uint8_t { None, Follow, HardwareTest, Back };

  void setBounds(mc::ui::Rect r) { bounds = r; }
  void show(bool followOn, std::vector<std::string> about) {
    follow = followOn;
    lines = std::move(about);
    dirty = true;
  }
  void redraw() { dirty = true; }

  bool draw(lgfx::LovyanGFX& d) {
    if (!dirty) return false;
    dirty = false;
    d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, pal::BG);
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::TEXT, pal::BG);
    d.drawString("Settings", bounds.x + 24, bounds.y + 38);
    // follow the controller: a switch with its words
    const auto f = followKey();
    d.fillRoundRect(f.x, f.y, f.w, f.h, 12, pal::SURFACE);
    d.fillRoundRect(f.x + f.w - 120, f.y + (f.h - 44) / 2, 96, 44, 22, follow ? pal::GREEN : pal::DIM);
    d.fillCircle(follow ? f.x + f.w - 46 : f.x + f.w - 98, f.y + f.h / 2, 18, pal::TEXT);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    d.drawString("Follow the controller", f.x + 24, f.y + 18);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::SURFACE);
    d.drawString("The Launchkey's encoder bank turns the screen to the same page (Sound, Tone, Steps...)", f.x + 24, f.y + 56);
    ui::key(d, testKey(), "Hardware test");
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::MUTED, pal::BG);
    d.drawString("Restarts fifth into its checks; their header goes back.", testKey().x + testKey().w + 24, testKey().y + testKey().h / 2);
    // what fifth is and sees
    int y = testKey().y + testKey().h + 40;
    d.setTextDatum(top_left);
    for (const auto& l : lines) {
      d.setTextColor(pal::TEXT, pal::BG);
      d.drawString(l.c_str(), bounds.x + 48, y);
      y += 34;
    }
    ui::key(d, backKey(), "Back");
    return true;
  }
  const mc::ui::Rect& area() const { return bounds; }

  Ask tap(int x, int y) {
    if (followKey().contains(x, y)) return Ask::Follow;
    if (testKey().contains(x, y)) return Ask::HardwareTest;
    if (backKey().contains(x, y)) return Ask::Back;
    return Ask::None;
  }

private:
  mc::ui::Rect bounds{0, 0, W, H};
  bool follow = true, dirty = true;
  std::vector<std::string> lines;

  mc::ui::Rect followKey() const { return {bounds.x + 24, bounds.y + 84, bounds.w - 48, 100}; }
  mc::ui::Rect testKey() const { return {bounds.x + 24, bounds.y + 204, 300, 70}; }
  mc::ui::Rect backKey() const { return {bounds.x + bounds.w - 24 - 240, bounds.y + bounds.h - 16 - 64, 240, 64}; }
};

}  // namespace fifth
