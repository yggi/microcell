#pragma once
// The scenes of the song playing on the pads (ux::Pads::Scenes), sixteen a page: a tap goes to one, which waits as the
// song's setting says (Func: the other way), lit blinking until it starts. Its '>' layer has the tools a song is made
// with on the top row, and each track's clip on the bottom row.
#include <algorithm>
#include <cstdio>
#include <microcell/color/wheel.h>
#include <microcell/surface/page.h>
#include <microcell/ui/theme.h>
#include "../scene_deck.h"
#include "../surface_core.h"

namespace mc {
namespace brain {

class ScenesPage : public mc::surface::Page {
public:
  using Tool = SceneDeck::Tool;
  static constexpr uint8_t PADS = 16;

  explicit ScenesPage(Core& core) : ctx(core) {}

  void attach(SceneDeck* d) { deck = d; }

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override {
    const auto s = state();
    if (!s.scenes) return ctx.showPopup("Scenes", "No song");
    const int scene = shown(s) * PADS + pad;
    if (scene >= s.scenes) return;
    const bool other = ctx.funcHeld;
    if (other) ctx.funcComboUsed = true;
    deck->go(static_cast<uint8_t>(scene), other);
    char name[17];
    deck->name(static_cast<uint8_t>(scene), name, sizeof(name));
    ctx.showPopup(name, !ctx.seq.isPlaying() ? "Ready" : s.soon != other ? "At next bar" : "After this scene");
    dirty();
  }
  void turn(uint8_t enc, int val, bool isRel) override {
    const auto s = state();
    if (!s.scenes) return ctx.showPopup("Scenes", "No song");
    char v[24];
    switch (enc) {
      case 0: {
        const int bars = Core::turnIdx(s.bars, val, isRel, 1, SceneDeck::BARS_MOST);
        deck->setBars(bars);
        std::snprintf(v, sizeof(v), "%d", bars);
        ctx.showParamBar("Scene Bars", v, bars, 1, SceneDeck::BARS_MOST);
        break;
      }
      case 1: {
        if (!s.times) return ctx.showPopup("Repeat", "Not in the order");
        const int times = Core::turnIdx(s.times, val, isRel, 1, SceneDeck::TIMES_MOST);
        deck->setTimes(times);
        std::snprintf(v, sizeof(v), "%dx", times);
        ctx.showParamBar("Repeat", v, times, 1, SceneDeck::TIMES_MOST);
        break;
      }
      case 2: {
        if (!s.entries) return;
        const int from = s.entry < s.entries ? s.entry : val > 0 ? -1 : s.entries;
        const int to = Core::turnIdx(from, val, isRel, 0, s.entries - 1);
        deck->goEntry(static_cast<uint16_t>(to));
        std::snprintf(v, sizeof(v), "%d/%d", to + 1, s.entries);
        ctx.showParamBar("Order", v, to, 0, std::max(1, s.entries - 1));
        break;
      }
      case 3: nextClip(ctx.activeTrack, val > 0 || !isRel ? 1 : -1); break;
      default: return;
    }
    dirty();
  }
  void render(ux::Rgb* px, uint8_t n, uint32_t nowMs) override {
    const auto s = state();
    const int first = shown(s) * PADS;
    for (int i = 0; i < n && first + i < s.scenes; ++i) {
      const int scene = first + i;
      const ux::Rgb c = colour(scene);
      if (scene == s.now) px[i] = ux::mix(c, ux::WHITE, s.ended ? 0 : 90);
      else if (scene == s.asked) px[i] = blink(nowMs) ? c : ux::OFF;
      else px[i] = ux::scaled(c, scene == s.next ? 60 : 24);
    }
  }
  void values(char out[8][6]) const override {
    const auto s = state();
    if (!s.scenes) return;
    std::snprintf(out[0], 6, "%u", s.bars);
    if (s.times) std::snprintf(out[1], 6, "%ux", s.times);
    if (s.entry < s.entries) std::snprintf(out[2], 6, "%u/%u", (s.entry + 1u) % 1000, s.entries % 1000u);
    const auto c = deck->clip(ctx.activeTrack);
    if (c.of) std::snprintf(out[3], 6, c.which ? "%u/%u" : "OFF", c.which % 100u, c.of % 100u);
  }

  // ---- what the surface asks
  void turnPage(int dir) {
    const auto s = state();
    page = static_cast<uint8_t>(constrain(static_cast<int>(shown(s)) + dir, 0, pages(s) - 1));
    char v[16];
    std::snprintf(v, sizeof(v), "%d-%d", page * PADS + 1, page * PADS + PADS);
    ctx.showPopup("Scenes", v);
  }
  bool canPage(int dir) const {
    const auto s = state();
    return dir < 0 ? shown(s) > 0 : shown(s) + 1 < pages(s);
  }
  void onTool(uint8_t pad) {
    static constexpr const char* const DONE[8] = {"New Scene", "Empty Scene", "To The Order", "Cut In Two", "Scene", "Scenes Start", "Order", "Order"};
    static constexpr const char* const NOT[8] = {"No more fit", "No more fit", "Not now", "Not in its 1st bar", "", "", "Nothing played", "Nothing played"};
    if (!state().scenes) return ctx.showPopup("Scenes", "No song");
    if (pad >= 8) return nextClip(static_cast<uint8_t>(pad - 8), ctx.funcHeld ? -1 : 1);
    const Tool t = static_cast<Tool>(pad);
    if (!deck->use(t)) return ctx.showPopup(DONE[pad], NOT[pad]);
    const auto s = state();
    char name[17] = "";
    deck->name(s.now, name, sizeof(name));
    const char* said = t == Tool::Hold ? (s.held ? "Stays here" : "Plays on") : t == Tool::Soon ? (s.soon ? "At next bar" : "After this scene")
                     : t == Tool::Keep ? "As played" : t == Tool::Leave ? "As it was" : name;
    if (t == Tool::New || t == Tool::Empty || t == Tool::Cut) page = s.now / PADS;
    ctx.showPopup(DONE[pad], said);
    dirty();
  }
  void renderTools(ux::Rgb* px, uint32_t nowMs) {
    const auto s = state();
    if (!s.scenes) return;
    px[0] = {0x00, 0x50, 0x10};
    px[1] = {0x00, 0x20, 0x08};
    px[2] = {0x00, 0x30, 0x60};
    if (s.canCut) px[3] = ux::AMBER;
    px[4] = s.held ? ux::YELLOW : ux::dimmed(ux::YELLOW);
    px[5] = s.soon ? ux::Rgb{0x00, 0x60, 0x7F} : ux::dimmed({0x00, 0x60, 0x7F});
    if (s.offered && blink(nowMs)) px[6] = {0x00, 0x70, 0x10}, px[7] = ux::RED;
    for (uint8_t t = 0; t < 8; ++t) {
      const auto c = deck->clip(t);
      if (!c.of) continue;
      px[8 + t] = c.joins && blink(nowMs) ? ux::OFF : c.which ? ctx.trackColor(t) : ux::dimmed(ctx.trackColor(t));
    }
  }
  // A number that is another once the pads or the display would be
  uint32_t look(uint32_t nowMs) const {
    const auto s = state();
    uint32_t h = 2166136261u;
    auto put = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    for (uint32_t v : {uint32_t(s.scenes), uint32_t(s.now), uint32_t(s.asked), uint32_t(s.next), uint32_t(s.bar), uint32_t(s.bars), uint32_t(s.time),
                       uint32_t(s.times), uint32_t(s.held), uint32_t(s.soon), uint32_t(s.canCut), uint32_t(s.ended), uint32_t(s.offered)})
      put(v);
    bool waits = s.asked != SceneDeck::NONE || s.offered;
    if (deck && ctx.contextHeld)
      for (uint8_t t = 0; t < 8; ++t) {
        const auto c = deck->clip(t);
        put(c.which), put(c.of), put(c.joins);
        waits = waits || c.joins;
      }
    if (waits) put(blink(nowMs) ? 1 : 2);
    return h;
  }
  void lines(char* one, size_t n1, char* two, size_t n2) const {
    const auto s = state();
    if (!s.scenes) return void(std::snprintf(one, n1, "No song")), void(std::snprintf(two, n2, " "));
    char name[17];
    deck->name(s.now, name, sizeof(name));
    std::snprintf(one, n1, "%s %u/%u", name, s.bar + 1u, s.bars);
    if (s.ended) return void(std::snprintf(two, n2, "Song over"));
    if (s.next == SceneDeck::NONE) return void(std::snprintf(two, n2, "Then: end"));
    if (s.next == s.now) return void(std::snprintf(two, n2, s.held || !s.times ? "Comes round" : "Then: again"));
    deck->name(s.next, name, sizeof(name));
    std::snprintf(two, n2, "Then: %s", name);
  }

private:
  Core& ctx;
  SceneDeck* deck = nullptr;
  uint8_t page = 0;

  SceneDeck::State state() const { return deck ? deck->state() : SceneDeck::State{}; }
  static int pages(const SceneDeck::State& s) { return std::max(1, (s.scenes + PADS - 1) / PADS); }
  uint8_t shown(const SceneDeck::State& s) const { return static_cast<uint8_t>(std::min<int>(page, pages(s) - 1)); }
  static bool blink(uint32_t nowMs) { return (nowMs >> 8) & 1; }
  void dirty() { ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true; }

  void nextClip(uint8_t track, int by) {
    if (ctx.funcHeld) ctx.funcComboUsed = true;
    char title[24], v[16];
    std::snprintf(title, sizeof(title), "T%d %s", track + 1, ctx.seq.track(track).label);
    if (!deck->switchClip(track, by)) return ctx.showPopup(title, "No clips");
    const auto c = deck->clip(track);
    if (c.which) std::snprintf(v, sizeof(v), "Clip %u/%u", c.which, c.of);
    else std::snprintf(v, sizeof(v), "Clip off");
    ctx.showPopup(title, v);
    dirty();
  }
  // The colour the screen gives a scene (eight of them, in turn), as full as a pad needs it
  static ux::Rgb colour(int scene) {
    const uint32_t c = mc::ui::theme::category(mc::color::angleOf(static_cast<float>(scene % 8), 8) + 210);
    const int r = c >> 16 & 0xFF, g = c >> 8 & 0xFF, b = c & 0xFF, lo = std::min({r, g, b}) * 3 / 4, hi = std::max({r, g, b, lo + 1});
    auto one = [&](int v) { return static_cast<uint8_t>((v - lo) * 127 / (hi - lo)); };
    return {one(r), one(g), one(b)};
  }
};

}  // namespace brain
}  // namespace mc
