#pragma once
// fifth's face on its screen: a face in cell-universe's DeviceFace shape (mc::ui::Face, read from
// layouts/face.json) laid out on the 1280 x 720 screen, drawn from the brain's snapshot and played by
// touch. Each control is drawn again only when what it shows changed; a change of page draws all.
// Everything is drawn into a back buffer in PSRAM first and only then copied to the screen, a
// rectangle at a time, so a control never shows half drawn (cleared, then filled in).
// A touch becomes a write the brain applies (brain_mode.h); this file only says which.
#include <M5Unified.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <microcell/controls.h>
#include <microcell/ui/face.h>

#include "screen.h"

namespace fifth {

// What the face draws from: the brain's state as the brain task last wrote it.
struct FaceState {
  static constexpr uint16_t MAX_CONTROLS = 256;
  float values[MAX_CONTROLS] = {};  // by control index
  uint8_t track = 0;                // the active track
  char trackLabels[8][8] = {};
  uint32_t steps = 0;               // the active track's steps that play, a bit each
  uint8_t length = 16;
  uint8_t curStep = 0;
  bool playing = false;
  char screen[64] = "";             // the device's screen line
};

// What a touch asks of the brain.
struct FaceAction {
  enum class Kind : uint8_t { None, Set, ToggleStep, SelectTrack } kind = Kind::None;
  uint16_t index = 0;  // a control, a step or a track
  float value = 0;
};

class FaceView {
public:
  FaceView(const mc::ControlTable& t, mc::ui::Face f) : table(t), face(std::move(f)) { choose(face.chosen); }

  void choose(const std::string& id) {
    chosen = id;
    drag = nullptr;
    placed.clear();
    const auto areas = mc::ui::layoutFace(face, bounds, GAP, [](const mc::ui::Cell& c) {
      return c.kind == mc::ui::Cell::Kind::Keys ? c.columns * KEY_W + (c.columns - 1) * GAP : 0;
    });
    for (const auto& a : areas) {
      const mc::ui::Cell* c = face.cell(a.name);
      Area area{a.name, a.r, c, nullptr, {}};
      if (c && c->kind == mc::ui::Cell::Kind::Part) {
        area.panel = face.part(mc::ui::partFor(c->part, chosen));
        if (area.panel) {
          const mc::ui::Rect inner{a.r.x + PAD, a.r.y + TITLE_H, a.r.w - 2 * PAD, a.r.h - TITLE_H - PAD};
          for (const auto& pn : mc::ui::layoutPanel(*area.panel, inner, GAP)) area.nodes.push_back({pn.node, pn.r, ~0u});
        }
      }
      placed.push_back(std::move(area));
    }
    full = true;
  }

  void setBounds(mc::ui::Rect r) {
    bounds = r;
    choose(chosen);
  }

  void draw(const FaceState& s) {
    auto& d = gfx();
    dirty.clear();
    if (full) {
      d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, col(face.look.face));
      dirty.push_back(bounds);
    }
    for (auto& a : placed) {
      if (!a.cell) continue;
      switch (a.cell->kind) {
        case mc::ui::Cell::Kind::Keys: if (full) drawKeys(a); break;
        case mc::ui::Cell::Kind::Screen:
          if (drawScreen(a, s) && !full) dirty.push_back(a.r);
          break;
        case mc::ui::Cell::Kind::Part:
          if (full) drawPanelFrame(a);
          for (auto& n : a.nodes) {
            const uint32_t k = keyOf(n, s);
            if (k == n.drawn && !full) continue;
            n.drawn = k;
            drawNode(n, s);
            if (!full) dirty.push_back(n.r);
          }
          break;
      }
    }
    full = false;
    present();
  }

  // A touch at (x, y): pressed this frame, held (dragging), or released. Fills `out` when the brain
  // should do something; a page change is the view's own.
  bool touch(int x, int y, bool pressed, bool released, const FaceState& s, FaceAction& out) {
    out = FaceAction{};
    if (released) {
      // the value the finger stopped at, if the last move was held back
      const bool owe = drag && dragOwed;
      drag = nullptr;
      dragOwed = false;
      if (owe) {
        out = {FaceAction::Kind::Set, static_cast<uint16_t>(dragIndex), dragPending};
        return true;
      }
      return false;
    }
    if (pressed) {
      drag = nullptr;
      for (auto& a : placed) {
        if (!a.r.contains(x, y) || !a.cell) continue;
        if (a.cell->kind == mc::ui::Cell::Kind::Keys) return pressKey(a, x, y);
        for (auto& n : a.nodes)
          if (n.r.contains(x, y)) return pressNode(n, x, y, s, out);
      }
      return false;
    }
    if (drag) return dragNode(*drag, x, y, out);
    return false;
  }

  const std::string& page() const { return chosen; }

  // The back buffer for another screen drawn in the face's place (the Sets screen), and the way to
  // show a rectangle of it.
  lgfx::LovyanGFX& surface() { return gfx(); }
  void show(mc::ui::Rect r) {
    dirty.clear();
    dirty.push_back(r);
    present();
  }

private:
  static constexpr int GAP = 8, PAD = 10, TITLE_H = 34, KEY_W = 150;

  struct PlacedNode {
    const mc::ui::Node* node;
    mc::ui::Rect r;
    uint32_t drawn;  // what it showed when last drawn
  };
  struct Area {
    std::string name;
    mc::ui::Rect r;
    const mc::ui::Cell* cell;
    const mc::ui::Panel* panel;
    std::vector<PlacedNode> nodes;
  };

  const mc::ControlTable& table;
  mc::ui::Face face;
  std::string chosen;
  mc::ui::Rect bounds{0, 0, W, H};
  std::vector<Area> placed;
  bool full = true;

  // The back buffer: the whole screen, 16-bit, in PSRAM (1.8 MB); without it (no memory) the face
  // draws straight on the screen as before. The panel is portrait and fifth turns it: M5GFX copies
  // into a turned frame buffer a pixel at a time, a column of the screen per row of the image, which
  // took about 300 ms for a page (Tab5, 2026-12-15). So the buffer is kept as the panel lies (its own
  // size, turned as the panel is turned): what is drawn landscape lands in the panel's order, and a
  // changed rectangle goes to the screen a row of the panel at a time, with the screen unturned
  // while it does. A check at boot proves the two orders agree, else the slow way stays.
  M5Canvas back{&M5.Display};
  bool backTried = false, fast = false;
  int nativeW = 0, nativeH = 0;
  uint8_t turn = 0;  // the panel's own rotation for fifth's (offset included), the buffer's too
  std::vector<mc::ui::Rect> dirty;

  // A landscape rectangle where it lies in the panel's memory (LovyanGFX's own mapping, from
  // Panel_FrameBufferBase::display @ M5GFX 0.3.1).
  mc::ui::Rect toNative(mc::ui::Rect r) const {
    if ((1u << turn) & 0b10010110) r.y = H - (r.y + r.h);
    if (turn & 2) r.x = W - (r.x + r.w);
    if (turn & 1) {
      std::swap(r.x, r.y);
      std::swap(r.w, r.h);
    }
    return r;
  }

  void makeBack() {
    backTried = true;
    back.setColorDepth(16);
    back.setPsram(true);
    auto* panel = M5.Display.getPanel();
    if (panel) {
      const auto& cfg = panel->config();
      const uint8_t rot = M5.Display.getRotation(), off = cfg.offset_rotation;
      turn = static_cast<uint8_t>(((rot + off) & 3) | ((rot & 4) ^ (off & 4)));
      nativeW = cfg.panel_width;
      nativeH = cfg.panel_height;
      if (back.createSprite(nativeW, nativeH)) {
        back.setRotation(turn);
        fast = back.width() == W && back.height() == H && checkOrder();
        if (fast) return;
        back.deleteSprite();
      }
    }
    // the slow way: a landscape buffer, copied through M5GFX's turn
    back.setRotation(0);
    back.createSprite(W, H);
  }

  // Two pixels drawn landscape are where toNative says they are.
  bool checkOrder() {
    back.fillScreen(0);
    const auto* buf = static_cast<const uint16_t*>(back.getBuffer());
    for (const auto& p : {mc::ui::Rect{37, 11, 1, 1}, mc::ui::Rect{W - 5, H - 300, 1, 1}}) {
      back.drawPixel(p.x, p.y, 0xFFFF);
      const auto n = toNative(p);
      if (n.x < 0 || n.y < 0 || n.x >= nativeW || n.y >= nativeH || buf[n.y * nativeW + n.x] != 0xFFFF) return false;
      back.drawPixel(p.x, p.y, 0);
    }
    return true;
  }

  lgfx::LovyanGFX& gfx() {
    if (!backTried) makeBack();
    if (back.getBuffer()) return back;
    return M5.Display;
  }

  // Copies what changed from the back buffer to the screen.
  void present() {
    if (!back.getBuffer()) return;
    auto& d = M5.Display;
    d.startWrite();
    if (fast) {
      const uint8_t rot = d.getRotation();
      d.setRotation(0);  // the panel as it lies: each row a plain copy into the frame buffer
      const auto* buf = static_cast<const lgfx::swap565_t*>(back.getBuffer());
      for (const auto& r : dirty) {
        const auto n = toNative(r);
        for (int y = n.y; y < n.y + n.h; ++y) d.pushImage(n.x, y, n.w, 1, buf + y * nativeW + n.x);
      }
      d.setRotation(rot);
    } else {
      for (const auto& r : dirty) {
        d.setClipRect(r.x, r.y, r.w, r.h);
        back.pushSprite(&d, 0, 0);
      }
      d.clearClipRect();
    }
    d.endWrite();
  }

  // A knob's drag sends a value only when it changes, and at most every DRAG_MS, so the brain (and the
  // gear the brain sends it to over 31250 baud) is not flooded: a flood held up the clock (Tab5,
  // 2026-12-15). The value held back last goes out on release.
  static constexpr uint32_t DRAG_MS = 20;
  PlacedNode* drag = nullptr;
  int dragY0 = 0, dragX0 = 0;
  float dragV0 = 0;
  int dragIndex = -1;
  float dragSent = 0, dragPending = 0;
  uint32_t dragSentMs = 0;
  bool dragOwed = false;

  int indexOf(const mc::ui::Node& n, char axis = 0) const {
    for (const auto& b : n.bind)
      if (!axis || b.axis == axis) return table.indexOfNrpn(b.nrpn);
    return -1;
  }
  float norm(int i, const FaceState& s) const {
    if (i < 0) return 0;
    const auto& c = table.at(static_cast<uint16_t>(i));
    return c.hi > c.lo ? (s.values[i] - c.lo) / (c.hi - c.lo) : 0;
  }

  static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

  uint32_t keyOf(const PlacedNode& n, const FaceState& s) const {
    uint32_t h = 2166136261u;
    switch (n.node->type) {
      case mc::ui::NodeType::Steps:
        h = mix(mix(mix(h, s.steps), s.length), s.playing ? s.curStep : 0xFF);
        break;
      case mc::ui::NodeType::Tracks:
        h = mix(h, s.track);
        for (const auto& l : s.trackLabels) h = mix(h, static_cast<uint32_t>(l[0]) | l[1] << 8 | l[2] << 16);
        break;
      default:
        for (const auto& b : n.node->bind) {
          const int i = table.indexOfNrpn(b.nrpn);
          float v = i >= 0 ? s.values[i] : 0;
          uint32_t bits;
          std::memcpy(&bits, &v, 4);
          h = mix(h, bits);
        }
    }
    return h;
  }

  // ---- drawing

  void drawKeys(const Area& a) {
    auto& d = gfx();
    const int n = static_cast<int>(a.cell->keys.size());
    if (!n) return;
    const int cols = a.cell->columns ? a.cell->columns : 1, rows = (n + cols - 1) / cols;
    const int kh = std::min(a.cell->tall ? 160 : 80, (a.r.h - GAP * (rows - 1)) / rows);
    const int kw = (a.r.w - GAP * (cols - 1)) / cols;
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(middle_center);
    for (int i = 0; i < n; ++i) {
      const auto& k = a.cell->keys[i];
      const int x = a.r.x + (i % cols) * (kw + GAP), y = a.r.y + (i / cols) * (kh + GAP);
      const bool on = !k.choice.empty() && k.choice == chosen;
      const uint16_t fill = on ? col(face.look.accent) : col(face.look.key);
      d.fillRoundRect(x, y, kw, kh, 10, fill);
      d.setTextColor(on ? col(face.look.face) : col(face.look.ink), fill);
      d.drawString(keyLabel(k).c_str(), x + kw / 2, y + kh / 2);
    }
  }

  std::string keyLabel(const mc::ui::FaceKey& k) const {
    if (k.choice.empty()) return k.label;
    for (const auto& c : face.choices)
      if (c.id == k.choice) return c.label;
    return k.choice;
  }

  bool drawScreen(const Area& a, const FaceState& s) {
    static char last[64] = "\x01";
    if (!full && std::strcmp(last, s.screen) == 0) return false;
    std::snprintf(last, sizeof(last), "%s", s.screen);
    auto& d = gfx();
    d.fillRoundRect(a.r.x, a.r.y, a.r.w, a.r.h, 10, col(0x000000));
    d.drawRoundRect(a.r.x, a.r.y, a.r.w, a.r.h, 10, col(face.look.line));
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(col(face.look.accent), col(0x000000));
    d.drawString(s.screen, a.r.x + 24, a.r.y + a.r.h / 2);
    return true;
  }

  void drawPanelFrame(const Area& a) {
    auto& d = gfx();
    d.drawRoundRect(a.r.x, a.r.y, a.r.w, a.r.h, 10, col(face.look.line));
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(top_left);
    d.setTextColor(col(face.look.ink), col(face.look.face));
    if (a.panel) d.drawString(a.panel->name.c_str(), a.r.x + PAD, a.r.y + 8);
  }

  void drawNode(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const uint16_t bg = col(face.look.key), ink = col(face.look.ink), acc = col(face.look.accent);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(ink, bg);
    switch (n.node->type) {
      case mc::ui::NodeType::Knob: {
        const int i = indexOf(*n.node);
        const float v = norm(i, s);
        char val[24];
        if (i < 0) std::snprintf(val, sizeof(val), "-");
        else {
          // an Enum shows its option's label (value lo + k), anything else the number
          const auto& c = table.at(static_cast<uint16_t>(i));
          const int iv = static_cast<int>(std::lround(s.values[i]));
          const int k = iv - static_cast<int>(c.lo);
          if (c.type == mc::CtlType::Enum && c.options && k >= 0 && k < c.optionCount) std::snprintf(val, sizeof(val), "%s", c.options[k]);
          else std::snprintf(val, sizeof(val), "%d", iv);
        }
        if (r.h < 100) {
          // too short for a dial: the label left, the value right, a bar along the bottom
          d.setTextDatum(middle_left);
          d.drawString(n.node->label.c_str(), r.x + 10, r.y + (r.h - 8) / 2);
          d.setTextDatum(middle_right);
          d.drawString(val, r.x + r.w - 10, r.y + (r.h - 8) / 2);
          const int bw = r.w - 20;
          d.fillRect(r.x + 10, r.y + r.h - 12, bw, 4, col(face.look.line));
          if (bw * v >= 1) d.fillRect(r.x + 10, r.y + r.h - 12, static_cast<int>(bw * v), 4, acc);
          break;
        }
        const int cx = r.x + r.w / 2, cy = r.y + r.h / 2 - 6, rad = std::max(8, std::min(r.w, r.h - 40) / 2 - 6);
        // a 270° arc from 7:30 to 4:30, filled as far as the value
        d.fillArc(cx, cy, rad, rad - 8, 135, 405, col(face.look.line));
        if (v > 0) d.fillArc(cx, cy, rad, rad - 8, 135, 135 + 270 * v, acc);
        d.setTextDatum(middle_center);
        if (d.textWidth(val) > 2 * (rad - 10)) {
          // a word too wide for the dial goes under it, above the label
          d.drawString(val, cx, cy + rad - 4);
        } else {
          d.drawString(val, cx, cy);
        }
        d.setTextDatum(bottom_center);
        d.drawString(n.node->label.c_str(), cx, r.y + r.h - 6);
        break;
      }
      case mc::ui::NodeType::Switch: {
        const bool on = norm(indexOf(*n.node), s) >= 0.5f;
        if (on) d.fillRoundRect(r.x, r.y, r.w, r.h, 8, acc);
        d.setTextColor(on ? col(face.look.face) : ink, on ? acc : bg);
        d.setTextDatum(middle_center);
        d.drawString(n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2);
        break;
      }
      case mc::ui::NodeType::Xy: {
        const float x = norm(indexOf(*n.node, 'x'), s), y = norm(indexOf(*n.node, 'y'), s);
        d.drawRect(r.x + 6, r.y + 6, r.w - 12, r.h - 12, col(face.look.line));
        d.fillCircle(r.x + 6 + static_cast<int>(x * (r.w - 12)), r.y + r.h - 6 - static_cast<int>(y * (r.h - 12)), 14, acc);
        break;
      }
      case mc::ui::NodeType::Tracks: {
        const int w = (r.w - 7 * 6) / 8;
        d.setTextDatum(middle_center);
        for (int t = 0; t < 8; ++t) {
          const int x = r.x + t * (w + 6);
          const bool on = t == s.track;
          d.fillRoundRect(x, r.y, w, r.h, 8, on ? acc : col(face.look.line));
          d.setTextColor(on ? col(face.look.face) : ink, on ? acc : col(face.look.line));
          d.drawString(s.trackLabels[t], x + w / 2, r.y + r.h / 2);
        }
        break;
      }
      case mc::ui::NodeType::Steps: {
        const int per = 16, rows = s.length > 16 ? 2 : 1;
        const int w = (r.w - (per - 1) * 6) / per, h = (r.h - (rows - 1) * 8) / rows;
        for (int i = 0; i < s.length && i < 32; ++i) {
          const int x = r.x + (i % per) * (w + 6), y = r.y + (i / per) * (h + 8);
          const bool on = (s.steps >> i) & 1u, here = s.playing && i == s.curStep;
          uint16_t fill = on ? acc : col(face.look.line);
          if (here) fill = on ? col(0xFFFFFF) : col(0x8A93A0);
          d.fillRoundRect(x, y, w, h, 6, fill);
          if (i % 4 == 0) d.fillRect(x, y + h - 4, w, 4, col(face.look.ink));
        }
        break;
      }
      default:
        d.setTextDatum(middle_center);
        d.setTextColor(col(0x8A93A0), bg);
        d.drawString(n.node->label.empty() ? n.node->id.c_str() : n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2);
        break;
    }
  }

  // ---- touch

  bool pressKey(const Area& a, int x, int y) {
    const int n = static_cast<int>(a.cell->keys.size());
    if (!n) return false;
    const int cols = a.cell->columns ? a.cell->columns : 1, rows = (n + cols - 1) / cols;
    const int kh = std::min(a.cell->tall ? 160 : 80, (a.r.h - GAP * (rows - 1)) / rows);
    const int kw = (a.r.w - GAP * (cols - 1)) / cols;
    const int i = ((y - a.r.y) / (kh + GAP)) * cols + (x - a.r.x) / (kw + GAP);
    if (i < 0 || i >= n) return false;
    const auto& k = a.cell->keys[i];
    if (!k.choice.empty() && k.choice != chosen) choose(k.choice);
    return false;
  }

  bool pressNode(PlacedNode& n, int x, int y, const FaceState& s, FaceAction& out) {
    const auto& r = n.r;
    switch (n.node->type) {
      case mc::ui::NodeType::Switch: {
        const int i = indexOf(*n.node);
        if (i < 0) return false;
        const auto& c = table.at(static_cast<uint16_t>(i));
        out = {FaceAction::Kind::Set, static_cast<uint16_t>(i), norm(i, s) >= 0.5f ? c.lo : c.hi};
        return true;
      }
      case mc::ui::NodeType::Knob: {
        const int i = indexOf(*n.node);
        if (i < 0) return false;
        drag = &n;
        dragX0 = x;
        dragY0 = y;
        dragV0 = s.values[i];
        dragIndex = i;
        dragSent = dragV0;
        dragOwed = false;
        return false;
      }
      case mc::ui::NodeType::Xy:
        drag = &n;
        return dragNode(n, x, y, out);
      case mc::ui::NodeType::Tracks: {
        const int w = (r.w - 7 * 6) / 8;
        const int t = (x - r.x) / (w + 6);
        if (t < 0 || t > 7) return false;
        out = {FaceAction::Kind::SelectTrack, static_cast<uint16_t>(t), 0};
        return true;
      }
      case mc::ui::NodeType::Steps: {
        const int per = 16, rows = s.length > 16 ? 2 : 1;
        const int w = (r.w - (per - 1) * 6) / per, h = (r.h - (rows - 1) * 8) / rows;
        const int i = ((y - r.y) / (h + 8)) * per + (x - r.x) / (w + 6);
        if (i < 0 || i >= s.length) return false;
        out = {FaceAction::Kind::ToggleStep, static_cast<uint16_t>(i), 0};
        return true;
      }
      default: return false;
    }
  }

  // A knob follows the finger up and down, relative to where it was: a full sweep is 300 px.
  bool dragNode(PlacedNode& n, int x, int y, FaceAction& out) {
    if (n.node->type == mc::ui::NodeType::Knob) {
      const int i = indexOf(*n.node);
      if (i < 0) return false;
      const auto& c = table.at(static_cast<uint16_t>(i));
      float v = dragV0 + (dragY0 - y) * (c.hi - c.lo) / 300.0f;
      v = mc::clampControl(c, v);
      if (c.type != mc::CtlType::Float) v = std::round(v);
      (void)x;
      if (v == dragSent) {
        dragOwed = false;
        return false;
      }
      const uint32_t now = millis();
      if (now - dragSentMs < DRAG_MS) {
        dragPending = v;
        dragOwed = true;
        return false;
      }
      dragSent = v;
      dragSentMs = now;
      dragOwed = false;
      out = {FaceAction::Kind::Set, static_cast<uint16_t>(i), v};
      return true;
    }
    if (n.node->type == mc::ui::NodeType::Xy) {
      // both axes, absolute: one write a call, x then y on the next move
      const auto& r = n.r;
      const float fx = std::min(1.0f, std::max(0.0f, (x - r.x - 6) / float(r.w - 12)));
      const float fy = std::min(1.0f, std::max(0.0f, (r.y + r.h - 6 - y) / float(r.h - 12)));
      static bool yNext = false;
      yNext = !yNext;
      const int i = indexOf(*n.node, yNext ? 'y' : 'x');
      if (i < 0) return false;
      const auto& c = table.at(static_cast<uint16_t>(i));
      out = {FaceAction::Kind::Set, static_cast<uint16_t>(i), c.lo + (yNext ? fy : fx) * (c.hi - c.lo)};
      return true;
    }
    return false;
  }
};

}  // namespace fifth
