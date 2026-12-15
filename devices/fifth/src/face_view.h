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
#include <microcell/gear/gm.h>
#include <microcell/brain/ux/surface_map.h>

#include "screen.h"

namespace fifth {

// What the face draws from: the brain's state as the brain task last wrote it.
struct TrackView {
  char label[8] = "";
  char patch[16] = "";   // its program's name on its gear (a GM name, a drum kit), else its label
  uint8_t route = 0;     // mc::brain::routes: 0 SAM, 1 L6M, 2 EXT, 3 A+C
  uint8_t channel = 1, program = 0, bank = 0;
  bool muted = false;    // muted as it sounds (a solo elsewhere mutes it)
  bool solo = false;
  uint8_t activity = 0;  // its notes sounding, 0 none to 127
};

struct FaceState {
  static constexpr uint16_t MAX_CONTROLS = 320;
  float values[MAX_CONTROLS] = {};  // by control index
  uint8_t track = 0;                // the active track
  TrackView tracks[8];
  uint32_t steps = 0;               // the active track's steps that play, a bit each
  uint8_t length = 16;
  uint8_t curStep = 0;
  bool playing = false, recording = false;
  uint16_t bpm = 120;
  bool beat = false;                // the first sixth of each quarter note while playing
  uint8_t ports = 0;                // MIDI just now, a bit each: controller, Bus A, Bus B, Bus C
  uint8_t fxOn = 0, fxTargets = 0xFF;  // the performance effects on, and the tracks they reach
  bool cellsLoaded = false, cellsMuted = false;
  char cellsName[16] = "";
  char transpose[8] = "";
  bool transposeArmed = false;
  char lastLabel[24] = "", lastValue[24] = "";  // what was changed last, as the controller's screen says it
  bool controller = false;
};

// What a touch asks of the brain.
struct FaceAction {
  // Set: a control to a value. ToggleStep, SelectTrack: by index. Pad: a pad of a bank's page
  // (index = bank << 8 | pad, value 1 pressed, 0 released), as the Launchkey's. Key: a key of the
  // keybed (index the note, value its velocity, 0 released), as the Launchkey's keys.
  enum class Kind : uint8_t { None, Set, ToggleStep, SelectTrack, Pad, Key } kind = Kind::None;
  uint16_t index = 0;
  float value = 0;
};

class FaceView {
public:
  FaceView(const mc::ControlTable& t, mc::ui::Face f) : table(t), face(std::move(f)) { choose(face.chosen); }

  void choose(const std::string& id) {
    chosen = id;
    drag = nullptr;
    held = nullptr;
    placed.clear();
    const auto areas = mc::ui::layoutFace(face, bounds, GAP, [](const mc::ui::Cell& c) {
      return c.kind == mc::ui::Cell::Kind::Keys ? c.columns * KEY_W + (c.columns - 1) * GAP : 0;
    });
    for (const auto& a : areas) {
      const mc::ui::Cell* c = face.cell(a.name);
      Area area{a.name, a.r, c, nullptr, {}, ~0u};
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
        case mc::ui::Cell::Kind::Screen: {
          const uint32_t k = screenKey(s);
          if (k == a.drawn && !full) break;
          a.drawn = k;
          drawScreen(a, s);
          if (!full) dirty.push_back(a.r);
          break;
        }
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
      // a key, a pad or a button let go
      if (held) {
        held = nullptr;
        heldNote = -1;
        out = heldRelease;
        return out.kind != FaceAction::Kind::None;
      }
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
      held = nullptr;
      for (auto& a : placed) {
        if (!a.r.contains(x, y) || !a.cell) continue;
        if (a.cell->kind == mc::ui::Cell::Kind::Keys) return pressKey(a, x, y);
        for (auto& n : a.nodes)
          if (n.r.contains(x, y)) return pressNode(n, x, y, s, out);
      }
      return false;
    }
    if (held && held->node->type == mc::ui::NodeType::Keyboard) return slideKey(*held, x, y, out);
    if (drag) return dragNode(*drag, x, y, s, out);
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
  // no panel titles: the page's key names it
  static constexpr int GAP = 8, PAD = 10, TITLE_H = PAD, KEY_W = 150;
  // a track's block of controls (mc::brain::TRACK_NRPN_STRIDE): a binding that follows the active
  // track is track 1's number plus this times the track
  static constexpr uint16_t TRACK_STRIDE = 0x20;
  static constexpr uint32_t ROUTE_COLOURS[4] = {0x00C8F0, 0xD050F0, 0xF5A524, 0x2EC27E};  // SAM, L6M, EXT, A+C
  static constexpr const char* ROUTE_SHORT[4] = {"SAM", "L6M", "EXT", "A+C"};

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
    uint32_t drawn;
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

  // A drag sends a value only when it changes, and at most every DRAG_MS, so the brain (and the gear
  // the brain sends it to over 31250 baud) is not flooded: a flood held up the clock (Tab5,
  // 2026-12-15). The value held back last goes out on release.
  static constexpr uint32_t DRAG_MS = 20;
  PlacedNode* drag = nullptr;
  int dragY0 = 0, dragX0 = 0;
  float dragV0 = 0;
  int dragIndex = -1;
  float dragSent = 0, dragPending = 0;
  uint32_t dragSentMs = 0;
  bool dragOwed = false;
  // a key, a pad or a button held down, and what letting go of it sends
  PlacedNode* held = nullptr;
  FaceAction heldRelease;
  int heldNote = -1;

  // ---- what a control is bound to

  static bool isSam(uint8_t route) { return route == 0 || route == 3; }
  static bool isKit(const TrackView& t) { return isSam(t.route) && t.channel == 10; }

  bool follows(const mc::ui::Node& n) const {
    for (const auto& b : n.bind)
      if (b.follow) return true;
    return false;
  }
  int indexOf(const mc::ui::Node& n, const FaceState& s, char axis = 0) const {
    for (const auto& b : n.bind)
      if (!axis || b.axis == axis) return table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + (b.follow ? s.track * TRACK_STRIDE : 0)));
    return -1;
  }
  // The control `delta` NRPNs on from the node's (its track's bank beside its program).
  int indexBeside(const mc::ui::Node& n, const FaceState& s, int delta) const {
    if (n.bind.empty()) return -1;
    const auto& b = n.bind[0];
    return table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + delta + (b.follow ? s.track * TRACK_STRIDE : 0)));
  }
  float norm(int i, const FaceState& s) const {
    if (i < 0) return 0;
    const auto& c = table.at(static_cast<uint16_t>(i));
    return c.hi > c.lo ? (s.values[i] - c.lo) / (c.hi - c.lo) : 0;
  }
  void valueText(int i, const FaceState& s, char* out, size_t n) const {
    if (i < 0) {
      std::snprintf(out, n, "-");
      return;
    }
    // an Enum shows its option's label (value lo + k), anything else the number and its unit
    const auto& c = table.at(static_cast<uint16_t>(i));
    const int iv = static_cast<int>(std::lround(s.values[i]));
    const int k = iv - static_cast<int>(c.lo);
    if (c.type == mc::CtlType::Enum && c.options && k >= 0 && k < c.optionCount) std::snprintf(out, n, "%s", c.options[k]);
    else if (c.unit && c.unit[0] == '%') std::snprintf(out, n, c.lo < 0 ? "%+d%%" : "%d%%", iv);
    else if (endsWith(c.id, ".glide") && iv == 0) std::snprintf(out, n, "Off");
    else if (endsWith(c.id, "pan") && c.hi == 127) {
      // a pan as the companion says it: C, L n or R n
      if (iv == 64) std::snprintf(out, n, "C");
      else std::snprintf(out, n, "%c%d", iv < 64 ? 'L' : 'R', iv < 64 ? 64 - iv : iv - 64);
    }
    else std::snprintf(out, n, "%d", iv);
  }

  static bool endsWith(const char* s, const char* tail) {
    const size_t a = std::strlen(s), b = std::strlen(tail);
    return a >= b && std::strcmp(s + a - b, tail) == 0;
  }
  static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
  static uint32_t mixText(uint32_t h, const char* t) {
    for (; *t; ++t) h = mix(h, static_cast<uint8_t>(*t));
    return h;
  }
  static uint32_t mixValue(uint32_t h, float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    return mix(h, bits);
  }

  uint32_t keyOf(const PlacedNode& n, const FaceState& s) const {
    uint32_t h = 2166136261u;
    switch (n.node->type) {
      case mc::ui::NodeType::Steps:
        h = mix(mix(mix(mix(h, s.steps), s.length), s.playing ? s.curStep : 0xFF), s.track);
        break;
      case mc::ui::NodeType::Tracks:
        h = mix(h, s.track);
        for (const auto& t : s.tracks) {
          h = mixText(mixText(h, t.label), t.patch);
          h = mix(mix(mix(h, t.route), t.muted | t.solo << 1), t.activity >> 5);
        }
        break;
      case mc::ui::NodeType::Program: {
        const auto& t = s.tracks[s.track];
        h = mix(mix(mix(mix(mix(h, s.track), t.route), t.channel), t.program), t.bank);
        break;
      }
      case mc::ui::NodeType::Perform:
        h = mix(mix(h, s.fxOn), s.fxTargets);
        break;
      case mc::ui::NodeType::Keyboard:
        h = mix(mix(h, static_cast<uint32_t>(heldNote + 1)), held == &n);
        break;
      case mc::ui::NodeType::Button:
        h = mix(h, held == &n);
        // fall through: and its control's value
      default:
        if (follows(*n.node)) h = mix(h, s.track);
        for (const auto& b : n.node->bind) {
          const int i = table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + (b.follow ? s.track * TRACK_STRIDE : 0)));
          h = mixValue(h, i >= 0 ? s.values[i] : 0);
        }
        if (n.node->type == mc::ui::NodeType::Fader || n.node->type == mc::ui::NodeType::Switch) {
          // a track's fader or mute shows whether it sounds
          const int t = trackOf(*n.node);
          if (t >= 0) h = mix(h, s.tracks[t].muted);
        }
    }
    return h;
  }

  // The track a control belongs to (0-7), from its bound NRPN; -1 for any other.
  int trackOf(const mc::ui::Node& n) const {
    if (n.bind.empty() || n.bind[0].follow) return -1;
    const uint16_t nr = n.bind[0].nrpn;
    if (nr < 0x100 || nr >= 0x100 + 8 * TRACK_STRIDE) return -1;
    return (nr - 0x100) / TRACK_STRIDE;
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

  uint32_t screenKey(const FaceState& s) const {
    uint32_t h = 2166136261u;
    h = mix(mix(mix(mix(h, s.playing | s.recording << 1 | s.beat << 2), s.bpm), s.ports), s.track);
    h = mix(mix(h, s.cellsLoaded | s.cellsMuted << 1 | s.transposeArmed << 2 | s.controller << 3), s.tracks[s.track].route);
    h = mixText(mixText(mixText(mixText(mixText(h, s.tracks[s.track].label), s.tracks[s.track].patch), s.transpose), s.lastLabel), s.lastValue);
    return mixText(h, s.cellsName);
  }

  // The device's screen, as the AtomS3R's: the transport and tempo with the beat, MIDI on each port
  // (U the controller, A B C the buses), the Cells loop, the active track and its sound, the
  // transposition, and the value changed last.
  void drawScreen(const Area& a, const FaceState& s) {
    auto& d = gfx();
    const auto& r = a.r;
    const uint16_t bg = col(0x000000), line = col(face.look.line), ink = col(face.look.ink), muted = col(0x8A93A0);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 10, bg);
    d.drawRoundRect(r.x, r.y, r.w, r.h, 10, line);
    const int top = r.y + 10, mid = r.y + r.h / 2;
    int x = r.x + 18;
    // transport: a dot recording, a triangle playing, a square stopped
    if (s.recording) d.fillCircle(x + 12, mid, 12, col(0xE5484D));
    else if (s.playing) d.fillTriangle(x, mid - 14, x, mid + 14, x + 24, mid, col(0x2EC27E));
    else d.fillRect(x + 1, mid - 11, 22, 22, muted);
    x += 40;
    char buf[48];
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(ink, bg);
    std::snprintf(buf, sizeof(buf), "%u", s.bpm);
    d.drawString(buf, x, mid);
    x += d.textWidth("888") + 8;
    d.fillCircle(x + 8, mid, 8, s.beat ? col(face.look.accent) : col(0x3A3F48));
    x += 34;
    // the ports
    static constexpr const char* PORTS[4] = {"U", "A", "B", "C"};
    static constexpr uint32_t PORT_COLOURS[4] = {0x2EC27E, 0x00C8F0, 0xD050F0, 0xF5A524};
    d.setFont(&fonts::DejaVu18);
    for (int i = 0; i < 4; ++i) {
      const bool on = (s.ports >> i) & 1u;
      const uint16_t c = on ? col(PORT_COLOURS[i]) : col(0x3A3F48);
      d.setTextDatum(middle_center);
      d.setTextColor(c, bg);
      d.drawString(PORTS[i], x + 9, mid - 8);
      d.fillRect(x, mid + 8, 18, 5, c);
      x += 26;
    }
    x += 10;
    // the Cells loop, when a piece is loaded
    if (s.cellsLoaded) {
      const uint16_t c = s.cellsMuted ? col(0xE5484D) : col(0x9B7BFF);
      d.fillRoundRect(x, mid - 14, 28, 28, 6, c);
      d.setTextDatum(middle_center);
      d.setTextColor(bg, c);
      d.drawString("C", x + 14, mid);
      x += 38;
    }
    // the active track: its route's colour, its name and its sound
    const auto& t = s.tracks[s.track];
    const uint16_t rc = col(ROUTE_COLOURS[t.route & 3]);
    d.fillRoundRect(x, top, 6, r.h - 20, 3, rc);
    x += 16;
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(rc, bg);
    std::snprintf(buf, sizeof(buf), "T%u %s", s.track + 1, t.label);
    d.drawString(buf, x, top);
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(bottom_left);
    d.setTextColor(ink, bg);
    if (isSam(t.route) && !isKit(t)) std::snprintf(buf, sizeof(buf), "%03u %s", t.program, t.patch);
    else if (isKit(t)) std::snprintf(buf, sizeof(buf), "%s", t.patch);
    else std::snprintf(buf, sizeof(buf), "%s ch %u  prog %u", ROUTE_SHORT[t.route & 3], t.channel, t.program);
    d.drawString(buf, x, r.y + r.h - 10);
    // the transposition, lit while the keys are set to transpose
    const int tx = r.x + r.w - 300;
    if (s.transpose[0]) {
      const uint16_t tc = s.transposeArmed ? col(0xD050F0) : col(0x22242A);
      d.fillRoundRect(tx, mid - 16, 76, 32, 8, tc);
      d.setTextDatum(middle_center);
      d.setTextColor(ink, tc);
      d.drawString(s.transpose, tx + 38, mid);
    }
    // the last value changed
    d.setTextDatum(top_right);
    d.setTextColor(muted, bg);
    d.drawString(s.lastLabel, r.x + r.w - 16, top);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(bottom_right);
    d.setTextColor(col(face.look.accent), bg);
    d.drawString(s.lastValue, r.x + r.w - 16, r.y + r.h - 8);
  }

  void drawPanelFrame(const Area& a) { gfx().drawRoundRect(a.r.x, a.r.y, a.r.w, a.r.h, 10, col(face.look.line)); }

  void drawNode(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const uint16_t bg = col(face.look.key), ink = col(face.look.ink), acc = col(face.look.accent);
    // the composite ones draw their own background
    switch (n.node->type) {
      case mc::ui::NodeType::Tracks: return drawTracks(r, s);
      case mc::ui::NodeType::Steps: return drawSteps(r, s);
      case mc::ui::NodeType::Program: return drawProgram(n, s);
      case mc::ui::NodeType::Perform: return drawPerform(r, s);
      case mc::ui::NodeType::Keyboard: return drawKeyboard(n);
      default: break;
    }
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(ink, bg);
    switch (n.node->type) {
      case mc::ui::NodeType::Knob: {
        const int i = indexOf(*n.node, s);
        const float v = norm(i, s);
        char val[24];
        valueText(i, s, val, sizeof(val));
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
        if (d.textWidth(val) > 2 * (rad - 10)) d.drawString(val, cx, cy + rad - 4);  // a word too wide goes under it
        else d.drawString(val, cx, cy);
        d.setTextDatum(bottom_center);
        d.drawString(n.node->label.c_str(), cx, r.y + r.h - 6);
        break;
      }
      case mc::ui::NodeType::Fader: {
        const int i = indexOf(*n.node, s);
        const float v = norm(i, s);
        const int t = trackOf(*n.node);
        const bool silent = t >= 0 && s.tracks[t].muted;
        const uint16_t fill = silent ? col(0xE5484D) : t >= 0 ? col(ROUTE_COLOURS[s.tracks[t].route & 3]) : acc;
        char val[24];
        valueText(i, s, val, sizeof(val));
        const mc::ui::Rect tr = faderTrack(r);
        d.fillRoundRect(tr.x, tr.y, tr.w, tr.h, 6, col(face.look.line));
        const int fh = static_cast<int>(tr.h * v);
        if (fh > 0) d.fillRoundRect(tr.x, tr.y + tr.h - fh, tr.w, fh, 6, fill);
        // the cap where the value is
        d.fillRoundRect(r.x + 8, tr.y + tr.h - fh - 5, r.w - 16, 10, 4, ink);
        d.setTextDatum(top_center);
        d.drawString(val, r.x + r.w / 2, r.y + 6);
        d.setTextDatum(bottom_center);
        d.drawString(n.node->label.c_str(), r.x + r.w / 2, r.y + r.h - 6);
        break;
      }
      case mc::ui::NodeType::Switch:
      case mc::ui::NodeType::Button: {
        const int i = indexOf(*n.node, s);
        const bool on = n.node->type == mc::ui::NodeType::Button ? held == &n : norm(i, s) >= 0.5f;
        // a track's mute and solo light in their own colours
        const bool mute = n.node->label == "Mute", solo = n.node->label == "Solo";
        const uint16_t lit = mute ? col(0xE5484D) : solo ? col(0xF5C524) : acc;
        if (on) d.fillRoundRect(r.x, r.y, r.w, r.h, 8, lit);
        d.setTextColor(on ? col(face.look.face) : ink, on ? lit : bg);
        d.setTextDatum(middle_center);
        d.drawString(n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2);
        // a track muted by another's solo: an outline
        const int t = trackOf(*n.node);
        if (mute && !on && t >= 0 && s.tracks[t].muted) d.drawRoundRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 7, col(0xE5484D));
        break;
      }
      case mc::ui::NodeType::Xy: {
        const float x = norm(indexOf(*n.node, s, 'x'), s), y = norm(indexOf(*n.node, s, 'y'), s);
        d.drawRect(r.x + 6, r.y + 6, r.w - 12, r.h - 12, col(face.look.line));
        d.fillCircle(r.x + 6 + static_cast<int>(x * (r.w - 12)), r.y + r.h - 6 - static_cast<int>(y * (r.h - 12)), 14, acc);
        break;
      }
      default:
        d.setTextDatum(middle_center);
        d.setTextColor(col(0x8A93A0), bg);
        d.drawString(n.node->label.empty() ? n.node->id.c_str() : n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2);
        break;
    }
  }

  static mc::ui::Rect faderTrack(const mc::ui::Rect& r) {
    const int w = std::min(28, r.w / 3);
    return {r.x + (r.w - w) / 2, r.y + 34, w, r.h - 34 - 32};
  }

  // A key per track: its name, its sound, its route's colour along the bottom, lit while its notes
  // sound, the active one in the accent; muted ones dimmed, solo ones marked.
  void drawTracks(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    const int w = (r.w - 7 * 6) / 8;
    for (int t = 0; t < 8; ++t) {
      const auto& tv = s.tracks[t];
      const int x = r.x + t * (w + 6);
      const bool on = t == s.track;
      const uint32_t base = on ? face.look.accent : face.look.key;
      const uint16_t fill = tv.activity > 16 && !on ? col(blend(face.look.key, ROUTE_COLOURS[tv.route & 3], tv.activity)) : col(base);
      d.fillRoundRect(x, r.y, w, r.h, 8, fill);
      const uint16_t ink = on ? col(face.look.face) : tv.muted ? col(0x8A93A0) : col(face.look.ink);
      d.setTextColor(ink, fill);
      d.setFont(&fonts::DejaVu18);
      d.setTextDatum(top_center);
      d.drawString(tv.label, x + w / 2, r.y + 8);
      if (r.h >= 70) {
        d.setFont(&fonts::DejaVu12);
        d.setTextDatum(middle_center);
        d.drawString(tv.patch, x + w / 2, r.y + r.h / 2 + 6);
      }
      d.fillRoundRect(x + 6, r.y + r.h - 10, w - 12, 5, 2, col(ROUTE_COLOURS[tv.route & 3]));
      if (tv.muted) d.drawRoundRect(x, r.y, w, r.h, 8, col(0xE5484D));
      if (tv.solo) d.fillCircle(x + w - 12, r.y + 12, 5, col(0xF5C524));
    }
  }

  static uint32_t blend(uint32_t a, uint32_t b, uint8_t amount) {
    const uint32_t k = amount > 127 ? 127 : amount;
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
      const uint32_t ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
      out |= ((ca * (127 - k) + cb * k) / 127) << sh;
    }
    return out;
  }

  void drawSteps(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    const int per = 16, rows = s.length > 16 ? 2 : 1;
    const int w = (r.w - (per - 1) * 6) / per, h = (r.h - (rows - 1) * 8) / rows;
    const uint16_t acc = col(ROUTE_COLOURS[s.tracks[s.track].route & 3]);
    for (int i = 0; i < s.length && i < 32; ++i) {
      const int x = r.x + (i % per) * (w + 6), y = r.y + (i / per) * (h + 8);
      const bool on = (s.steps >> i) & 1u, here = s.playing && i == s.curStep;
      uint16_t fill = on ? acc : col(face.look.key);
      if (here) fill = on ? col(0xFFFFFF) : col(0x8A93A0);
      d.fillRoundRect(x, y, w, h, 6, fill);
      if (i % 4 == 0) d.fillRect(x + 4, y + h - 6, w - 8, 3, col(face.look.ink));
    }
  }

  // ---- the program: GM families and their patches, the SAM2695's drum kits, or an external
  // instrument's program and bank by number

  enum class ProgramMode : uint8_t { Gm, Kits, Numbers };
  static ProgramMode programMode(const TrackView& t) {
    return isKit(t) ? ProgramMode::Kits : isSam(t.route) ? ProgramMode::Gm : ProgramMode::Numbers;
  }
  static constexpr int PROGRAM_HEAD = 48;
  // GM: the sixteen families four by four on the left, the family's eight patches two by four on the right
  static mc::ui::Rect familyCell(const mc::ui::Rect& r, int f) {
    const int top = r.y + PROGRAM_HEAD, h = (r.h - PROGRAM_HEAD - 3 * 6) / 4, w = (r.w * 13 / 25 - 3 * 6) / 4;
    return {r.x + (f % 4) * (w + 6), top + (f / 4) * (h + 6), w, h};
  }
  static mc::ui::Rect patchCell(const mc::ui::Rect& r, int p) {
    const int top = r.y + PROGRAM_HEAD, h = (r.h - PROGRAM_HEAD - 3 * 6) / 4, x = r.x + r.w * 13 / 25 + 14, w = (r.x + r.w - x - 6) / 2;
    return {x + (p / 4) * (w + 6), top + (p % 4) * (h + 6), w, h};
  }
  static mc::ui::Rect kitCell(const mc::ui::Rect& r, int k) {
    const int n = static_cast<int>(mc::gm::DRUM_KIT_COUNT), top = r.y + PROGRAM_HEAD, h = std::min(70, (r.h - PROGRAM_HEAD - (n - 1) * 6) / n);
    return {r.x, top + k * (h + 6), r.w, h};
  }
  // numbers: program and bank, each with -10 -1 +1 +10
  static mc::ui::Rect stepCell(const mc::ui::Rect& r, int row, int k) {
    const int top = r.y + PROGRAM_HEAD + 20 + row * 120, w = (r.w - 3 * 8) / 4;
    return {r.x + k * (w + 8), top + 40, w, 64};
  }
  static constexpr int STEP_BY[4] = {-10, -1, 1, 10};

  void drawProgram(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const auto& t = s.tracks[s.track];
    const uint16_t bg = col(face.look.face), key = col(face.look.key), ink = col(face.look.ink), acc = col(face.look.accent);
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    char buf[40];
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(middle_left);
    d.setTextColor(ink, bg);
    const auto mode = programMode(t);
    if (mode == ProgramMode::Gm) std::snprintf(buf, sizeof(buf), "%03u  %s", t.program, mc::gm::PATCH_NAMES[t.program & 127]);
    else if (mode == ProgramMode::Kits) std::snprintf(buf, sizeof(buf), "Drum kit: %s", mc::gm::drumKitName(t.program));
    else std::snprintf(buf, sizeof(buf), "%s  ch %u", ROUTE_SHORT[t.route & 3], t.channel);
    d.drawString(buf, r.x + 4, r.y + PROGRAM_HEAD / 2 - 4);
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(middle_center);
    if (mode == ProgramMode::Gm) {
      const int fam = (t.program & 127) / 8;
      for (int f = 0; f < 16; ++f) {
        const auto c = familyCell(r, f);
        const bool on = f == fam;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        d.drawString(mc::gm::FAMILY_NAMES[f], c.x + c.w / 2, c.y + c.h / 2);
      }
      for (int p = 0; p < 8; ++p) {
        const auto c = patchCell(r, p);
        const int prog = fam * 8 + p;
        const bool on = prog == t.program;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        d.setTextDatum(middle_left);
        std::snprintf(buf, sizeof(buf), "%03d  %s", prog, mc::gm::PATCH_NAMES[prog]);
        d.drawString(buf, c.x + 12, c.y + c.h / 2);
      }
    } else if (mode == ProgramMode::Kits) {
      for (int k = 0; k < static_cast<int>(mc::gm::DRUM_KIT_COUNT); ++k) {
        const auto c = kitCell(r, k);
        const bool on = mc::gm::DRUM_KITS[k] == t.program;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        d.drawString(mc::gm::drumKitName(mc::gm::DRUM_KITS[k]), c.x + c.w / 2, c.y + c.h / 2);
      }
    } else {
      const uint8_t vals[2] = {t.program, t.bank};
      const char* names[2] = {"Program", "Bank"};
      for (int row = 0; row < 2; ++row) {
        d.setFont(&fonts::DejaVu24);
        d.setTextDatum(top_left);
        d.setTextColor(ink, bg);
        std::snprintf(buf, sizeof(buf), "%s  %u", names[row], vals[row]);
        d.drawString(buf, r.x + 4, r.y + PROGRAM_HEAD + 20 + row * 120);
        d.setFont(&fonts::DejaVu18);
        d.setTextDatum(middle_center);
        for (int k = 0; k < 4; ++k) {
          const auto c = stepCell(r, row, k);
          d.fillRoundRect(c.x, c.y, c.w, c.h, 6, key);
          d.setTextColor(ink, key);
          std::snprintf(buf, sizeof(buf), "%+d", STEP_BY[k]);
          d.drawString(buf, c.x + c.w / 2, c.y + c.h / 2);
        }
      }
    }
  }

  // ---- the performance effects: the tracks they reach on top, the effects below (a tap latches,
  // holding plays it while held), as the FX bank's pads

  static mc::ui::Rect performCell(const mc::ui::Rect& r, int pad) {
    const int w = (r.w - 7 * 6) / 8, h = (r.h - 30 - 12) / 2;
    return {r.x + (pad % 8) * (w + 6), r.y + 30 + (pad / 8) * (h + 12), w, h};
  }

  void drawPerform(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    const uint16_t bg = col(face.look.face), key = col(face.look.key), ink = col(face.look.ink);
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(top_left);
    d.setTextColor(col(0x8A93A0), bg);
    d.drawString("Reaches   (tap a track)          Effects   (tap latches, hold plays while held)", r.x, r.y + 2);
    d.setTextDatum(middle_center);
    static constexpr uint32_t FX_COLOURS[8] = {0x9B7BFF, 0x00C8F0, 0x3060FF, 0x2EC27E, 0xF5A524, 0xF58A24, 0xF56A24, 0xE5484D};
    char buf[8];
    for (int p = 0; p < 16; ++p) {
      const auto c = performCell(r, p);
      const bool on = p < 8 ? ((s.fxTargets >> p) & 1u) : ((s.fxOn >> (p - 8)) & 1u);
      const uint16_t lit = p < 8 ? col(ROUTE_COLOURS[s.tracks[p].route & 3]) : col(FX_COLOURS[p - 8]);
      d.fillRoundRect(c.x, c.y, c.w, c.h, 8, on ? lit : key);
      d.setTextColor(on ? bg : ink, on ? lit : key);
      if (p < 8) {
        std::snprintf(buf, sizeof(buf), "T%d", p + 1);
        d.drawString(buf, c.x + c.w / 2, c.y + c.h / 2);
      } else {
        d.drawString(mc::brain::ux::pad::FX_NAMES[p - 8], c.x + c.w / 2, c.y + c.h / 2);
      }
    }
  }

  // ---- a keyboard that plays as the Launchkey's keys: on the active track, transposing or
  // recording as they do

  static bool isBlack(int note) {
    const int k = note % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
  }
  int whiteCount(const mc::ui::Node& n) const {
    int c = 0;
    for (int k = n.low; k <= n.high; ++k) c += !isBlack(k);
    return c;
  }
  // The note under (x, y): a black key over its white neighbours in its top three fifths.
  int noteAt(const PlacedNode& n, int x, int y) const {
    const auto& r = n.r;
    const int whites = whiteCount(*n.node);
    if (!whites) return -1;
    const float ww = static_cast<float>(r.w) / whites;
    const int wi = static_cast<int>((x - r.x) / ww);
    int note = n.node->low, seen = -1;
    for (; note <= n.node->high; ++note)
      if (!isBlack(note) && ++seen == wi) break;
    if (note > n.node->high) return -1;
    if (y < r.y + r.h * 3 / 5) {
      const float within = (x - r.x) / ww - wi;
      if (within < 0.3f && note - 1 >= n.node->low && isBlack(note - 1)) return note - 1;
      if (within > 0.7f && note + 1 <= n.node->high && isBlack(note + 1)) return note + 1;
    }
    return note;
  }

  void drawKeyboard(const PlacedNode& n) {
    auto& d = gfx();
    const auto& r = n.r;
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    const int whites = whiteCount(*n.node);
    if (!whites) return;
    const float ww = static_cast<float>(r.w) / whites;
    const uint16_t acc = col(face.look.accent);
    int wi = 0;
    for (int k = n.node->low; k <= n.node->high; ++k) {
      if (isBlack(k)) continue;
      const int x = r.x + static_cast<int>(wi * ww);
      d.fillRoundRect(x + 1, r.y, static_cast<int>(ww) - 2, r.h, 6, k == heldNote ? acc : col(0xE8E9EE));
      if (k % 12 == 0) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "C%d", k / 12 - 1);
        d.setFont(&fonts::DejaVu12);
        d.setTextDatum(bottom_center);
        d.setTextColor(col(0x3A3D44), col(0xE8E9EE));
        d.drawString(buf, x + static_cast<int>(ww / 2), r.y + r.h - 6);
      }
      ++wi;
    }
    wi = 0;
    for (int k = n.node->low; k <= n.node->high; ++k) {
      if (isBlack(k)) {
        const int x = r.x + static_cast<int>(wi * ww - ww * 0.3f);
        d.fillRoundRect(x, r.y, static_cast<int>(ww * 0.6f), r.h * 3 / 5, 4, k == heldNote ? acc : col(0x17181C));
      } else {
        ++wi;
      }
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

  void startDrag(PlacedNode& n, int i, int x, int y, const FaceState& s) {
    drag = &n;
    dragX0 = x;
    dragY0 = y;
    dragV0 = s.values[i];
    dragIndex = i;
    dragSent = dragV0;
    dragOwed = false;
  }

  bool pressNode(PlacedNode& n, int x, int y, const FaceState& s, FaceAction& out) {
    const auto& r = n.r;
    switch (n.node->type) {
      case mc::ui::NodeType::Switch: {
        const int i = indexOf(*n.node, s);
        if (i < 0) return false;
        const auto& c = table.at(static_cast<uint16_t>(i));
        out = {FaceAction::Kind::Set, static_cast<uint16_t>(i), norm(i, s) >= 0.5f ? c.lo : c.hi};
        return true;
      }
      case mc::ui::NodeType::Button: {
        // pressed: the control at its top; let go: back at its bottom (a trigger fires once)
        const int i = indexOf(*n.node, s);
        if (i < 0) return false;
        const auto& c = table.at(static_cast<uint16_t>(i));
        held = &n;
        heldRelease = c.type == mc::CtlType::Trigger ? FaceAction{} : FaceAction{FaceAction::Kind::Set, static_cast<uint16_t>(i), c.lo};
        out = {FaceAction::Kind::Set, static_cast<uint16_t>(i), c.hi};
        return true;
      }
      case mc::ui::NodeType::Knob: {
        const int i = indexOf(*n.node, s);
        if (i >= 0) startDrag(n, i, x, y, s);
        return false;
      }
      case mc::ui::NodeType::Fader: {
        const int i = indexOf(*n.node, s);
        if (i < 0) return false;
        startDrag(n, i, x, y, s);
        return dragNode(n, x, y, s, out);  // absolute: it jumps to the finger
      }
      case mc::ui::NodeType::Xy:
        drag = &n;
        return dragNode(n, x, y, s, out);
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
      case mc::ui::NodeType::Program: return pressProgram(n, x, y, s, out);
      case mc::ui::NodeType::Perform: {
        for (int p = 0; p < 16; ++p) {
          if (!performCell(r, p).contains(x, y)) continue;
          const uint16_t pad = static_cast<uint16_t>(static_cast<uint8_t>(mc::brain::ux::Bank::FxMaster) << 8 | p);
          held = &n;
          heldRelease = {FaceAction::Kind::Pad, pad, 0};
          out = {FaceAction::Kind::Pad, pad, 1};
          return true;
        }
        return false;
      }
      case mc::ui::NodeType::Keyboard: {
        const int note = noteAt(n, x, y);
        if (note < 0) return false;
        held = &n;
        heldNote = note;
        heldRelease = {FaceAction::Kind::Key, static_cast<uint16_t>(note), 0};
        // harder towards the front of the key
        const int vel = std::min(127, std::max(40, 40 + 87 * (y - r.y) / std::max(1, r.h)));
        out = {FaceAction::Kind::Key, static_cast<uint16_t>(note), static_cast<float>(vel)};
        return true;
      }
      default: return false;
    }
  }

  // A finger sliding over the keyboard: the key it leaves let go, the one it reaches played. The
  // release of the first comes now, the next key on the following move.
  bool slideKey(PlacedNode& n, int x, int y, FaceAction& out) {
    if (!n.r.contains(x, y)) return false;
    const int note = noteAt(n, x, y);
    if (note < 0) return false;
    if (heldRelease.kind == FaceAction::Kind::None) {
      // the last key was let go: this one sounds
      heldNote = note;
      heldRelease = {FaceAction::Kind::Key, static_cast<uint16_t>(note), 0};
      out = {FaceAction::Kind::Key, static_cast<uint16_t>(note), 90};
      return true;
    }
    if (note == heldNote) return false;
    out = heldRelease;
    heldRelease = FaceAction{};
    return true;
  }

  bool pressProgram(PlacedNode& n, int x, int y, const FaceState& s, FaceAction& out) {
    const auto& r = n.r;
    const auto& t = s.tracks[s.track];
    const int prog = indexOf(*n.node, s);
    if (prog < 0) return false;
    auto setTo = [&](int index, int v) {
      const auto& c = table.at(static_cast<uint16_t>(index));
      out = {FaceAction::Kind::Set, static_cast<uint16_t>(index), static_cast<float>(std::min<int>(c.hi, std::max<int>(c.lo, v)))};
      return true;
    };
    switch (programMode(t)) {
      case ProgramMode::Gm:
        for (int f = 0; f < 16; ++f)
          if (familyCell(r, f).contains(x, y)) return setTo(prog, f * 8);  // a family's first, as the Family encoder
        for (int p = 0; p < 8; ++p)
          if (patchCell(r, p).contains(x, y)) return setTo(prog, (t.program & 127) / 8 * 8 + p);
        return false;
      case ProgramMode::Kits:
        for (int k = 0; k < static_cast<int>(mc::gm::DRUM_KIT_COUNT); ++k)
          if (kitCell(r, k).contains(x, y)) return setTo(prog, mc::gm::DRUM_KITS[k]);
        return false;
      case ProgramMode::Numbers:
        for (int row = 0; row < 2; ++row)
          for (int k = 0; k < 4; ++k)
            if (stepCell(r, row, k).contains(x, y)) {
              const int index = row == 0 ? prog : indexBeside(*n.node, s, 1);  // the bank is beside the program
              if (index < 0) return false;
              return setTo(index, (row == 0 ? t.program : t.bank) + STEP_BY[k]);
            }
        return false;
    }
    return false;
  }

  // Sends the value a drag reached, no more often than DRAG_MS.
  bool sendDrag(float v, FaceAction& out) {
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
    out = {FaceAction::Kind::Set, static_cast<uint16_t>(dragIndex), v};
    return true;
  }

  // A knob follows the finger up and down, relative to where it was: a full sweep is 300 px. A fader
  // is where the finger is along its track.
  bool dragNode(PlacedNode& n, int x, int y, const FaceState& s, FaceAction& out) {
    (void)s;
    if (n.node->type == mc::ui::NodeType::Knob || n.node->type == mc::ui::NodeType::Fader) {
      if (dragIndex < 0) return false;
      const auto& c = table.at(static_cast<uint16_t>(dragIndex));
      float v;
      if (n.node->type == mc::ui::NodeType::Knob) {
        v = dragV0 + (dragY0 - y) * (c.hi - c.lo) / 300.0f;
      } else {
        const auto tr = faderTrack(n.r);
        v = c.lo + (c.hi - c.lo) * (tr.y + tr.h - y) / static_cast<float>(std::max(1, tr.h));
      }
      v = mc::clampControl(c, v);
      if (c.type != mc::CtlType::Float) v = std::round(v);
      (void)x;
      return sendDrag(v, out);
    }
    if (n.node->type == mc::ui::NodeType::Xy) {
      // both axes, absolute: one write a call, x then y on the next move
      const auto& r = n.r;
      const float fx = std::min(1.0f, std::max(0.0f, (x - r.x - 6) / float(r.w - 12)));
      const float fy = std::min(1.0f, std::max(0.0f, (r.y + r.h - 6 - y) / float(r.h - 12)));
      static bool yNext = false;
      yNext = !yNext;
      const int i = indexOf(*n.node, s, yNext ? 'y' : 'x');
      if (i < 0) return false;
      const auto& c = table.at(static_cast<uint16_t>(i));
      out = {FaceAction::Kind::Set, static_cast<uint16_t>(i), c.lo + (yNext ? fy : fx) * (c.hi - c.lo)};
      return true;
    }
    return false;
  }
};

}  // namespace fifth
