#pragma once
// fifth's face on its screen: a face in cell-universe's DeviceFace shape (mc::ui::Face, read from
// layouts/face.json) laid out on the 1280 x 720 screen, drawn from the brain's snapshot and played by
// touch. Each control is drawn again only when what it shows changed; a change of page draws all.
// Everything is drawn into a back buffer in PSRAM first and only then copied to the screen, a
// rectangle at a time, so a control never shows half drawn (cleared, then filled in).
// A touch becomes a write the brain applies (brain_mode.h); this file only says which.
#include <M5Unified.h>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <microcell/controls.h>
#include <microcell/ui/curves.h>
#include <microcell/ui/face.h>
#include <microcell/ui/finger.h>
#include <microcell/ui/gesture.h>
#include <microcell/ui/hues.h>
#include <microcell/ui/magnify.h>
#include <microcell/ui/slide.h>
#include <microcell/ui/text.h>
#include <microcell/gear/gm.h>
#include <microcell/chip/presets.h>
#include <microcell/keys/columns.h>
#include <microcell/brain/song_view.h>
#include <microcell/brain/touch_rows.h>
#include <microcell/brain/ux/colors.h>
#include <microcell/brain/ux/surface_map.h>

#include "screen.h"
#include "face_names.h"
#include "cells/families.h"

namespace fifth {


// What the face draws from: the brain's state as the brain task last wrote it.
struct TrackView {
  char label[8] = "";
  char patch[16] = "";   // its program's name on its gear (a GM name, a drum kit), else its label
  uint8_t route = 0;     // mc::brain::routes: 0 SAM, 1 L6M, 2 EXT, 3 A+C, 4 D, 5 CEL, 6 CHP
  uint8_t channel = 1, program = 0, bank = 0;
  bool muted = false;    // muted as it sounds (a solo elsewhere mutes it)
  bool solo = false;
  uint8_t activity = 0;  // its notes sounding, 0 none to 127
  bool hasSteps = false;  // steps that play
  bool hasLanes = false;  // Euclidean lanes that play
};

// A step of the active track as the steps show it.
struct StepView {
  enum : uint8_t { ACTIVE = 1, LOCKS = 2, TIE = 4, LANE = 8, GHOST = 16 };
  uint8_t flags = 0;  // on; with locks; inside a tie; the chosen drum lane plays on it; other notes do
  uint8_t vel = 100;
  uint8_t note = 0xFF;  // the lowest note it plays (its pitch offset added), 0xFF none
  uint8_t notes = 0;    // how many it plays (or keeps, off)
  uint8_t gate = 75;    // percent, 100 legato
  uint8_t tie = 1;      // steps it holds over
  // the notes it sounds, low to high (its pitch offset added), as many as fit; a step that is off keeps
  // its notes, shown grey
  static constexpr uint8_t CHORD_MAX = 8;
  uint8_t chord = 0;
  uint8_t chordNotes[CHORD_MAX] = {};
  bool sounds(int n) const {
    for (uint8_t i = 0; i < chord; ++i)
      if (chordNotes[i] == n) return true;
    return false;
  }
};

// A Euclidean lane of the active track.
struct LaneView {
  char name[12] = "";
  uint8_t pulses = 0, len = 16;
  bool live = false, muted = false;
};


struct FaceState {
  static constexpr uint16_t MAX_CONTROLS = 416;
  float values[MAX_CONTROLS] = {};  // by control index
  uint8_t track = 0;                // the active track
  TrackView tracks[8];
  uint32_t steps = 0;               // the active track's steps that play, a bit each
  uint8_t length = 16;
  uint8_t curStep = 0;
  bool playing = false, recording = false;
  uint16_t bpm = 120;
  bool beat = false;                // the first sixth of each quarter note while playing
  uint8_t ports = 0;                // MIDI just now, a bit each: controller, Bus A, Bus B, Bus C, Bus D
  uint8_t fxOn = 0, fxTargets = 0xFF;  // the performance effects on, and the tracks they reach
  bool cellsLoaded = false, cellsMuted = false;
  char cellsName[16] = "";
  char knobNames[8][16] = {};  // the active track's instrument's knobs (the Cells route's), "" past its last
  // What a Cells track picks from: the built-in instruments' names (cells/instruments.h), the card's slots, programs
  // 64 to 127, by name ("" an empty one), with a number that changes when they do
  const char* const* cellsNames = nullptr;
  uint8_t cellsCount = 0;
  char cardNames[cells::CARD_SLOTS][16] = {};
  uint32_t cardStamp = 0;
  char transpose[8] = "";
  bool transposeArmed = false;
  char lastLabel[24] = "", lastValue[24] = "";  // what was changed last, as the controller's screen says it
  bool controller = false;
  // the steps in detail, the drum lanes, the step chosen for editing (0xFF none) and its note: held by
  // a finger (the keys toggle its notes), else its details showing, stepLeft tenths of their time left
  StepView stepViews[32];
  bool drums = false;
  uint8_t drumLane = 8;
  uint8_t step = 0xFF;
  bool stepHeld = false;
  uint8_t stepLeft = 0;
  char stepNote[24] = "";
  char enc[ENC_BANKS][8][6] = {};
  // the Euclidean lanes: the chosen one's steps, its hits and manual flips, its length and playhead
  LaneView lanes[16];
  uint8_t laneCount = 8, lane = 0, laneLen = 16, lanePos = 0;
  uint32_t laneHits = 0, laneFlips = 0;
  // the Cells piece: its bars, the one playing, a loop window held
  uint32_t cellsBars = 0, cellsBar = 0, cellsWindowStart = 0;
  uint8_t cellsWindow = 0;  // bars, 0 none
  // the song playing, for the Song page
  mc::brain::SongView song;
  // the keys held on the controller (and its drum pads), a bit a note
  uint32_t keysHeld[4] = {};
  // the touch surface (mc::brain::Touch), 0 to 127 across and up: where the notes lie that a finger or Hold
  // holds (0xFF none); the values laid: whether, where, where each goes back to and whether it does
  // anything there; the L6max channel its sends work
  struct Pad {
    static constexpr int FINGERS = 6;
    uint8_t held[FINGERS][2] = {{0xFF, 0xFF}, {0xFF, 0xFF}, {0xFF, 0xFF}, {0xFF, 0xFF}, {0xFF, 0xFF}, {0xFF, 0xFF}};
    bool on = false, reaches[2] = {true, true};
    uint8_t at[2] = {0, 0}, home[2] = {0, 0}, channel = 0;
    // the motion going round: so many places of its path, evenly (0xFF where no finger was); 0 none
    static constexpr int PATH = 96;
    uint8_t pathN = 0, path[PATH][2] = {};
    // the presets' names and ways, and whether the settings are no longer the chosen one's
    char presets[mc::brain::TOUCH_PRESET_COUNT][mc::brain::TOUCH_PRESET_NAME + 1] = {};
    uint8_t ways[mc::brain::TOUCH_PRESET_COUNT][2] = {};
    bool changed = false;
  } pad;
  bool keyHeld(int note) const { return note >= 0 && note < 128 && ((keysHeld[note >> 5] >> (note & 31)) & 1u); }
};

// What a touch asks of the brain.
struct FaceAction {
  // Set: a control to a value. ToggleStep, SelectTrack: by index. Pad: a pad of a bank's page
  // (index = bank << 8 | pad, value 1 pressed, 0 released), as the Launchkey's. Key: a key of the
  // keybed (index the note, value its velocity, 0 released), as the Launchkey's keys. Turn: an
  // encoder (index = EncBank << 8 | enc, value the steps turned). SelectStep: the step to edit (0xFF
  // none), value what of it: held, let go after a hold, still being looked
  // at, opened (its details at once). StepOn: a step on (value 1) or off (0) as a whole. ClearStep: its locks (value 0) or all of it (1). DrumLane, EuclidLane, EuclidFlip,
  // EuclidMute: by index. Tool: mc::brain::Surface::Tool by index. CellsBar: a bar pressed (value 1)
  // or let go (0). A Key with KEY_DRUM in its index is a drum pad (channel 10, as the Launchkey's
  // drum pads). StepLock: a step's lock turned (index = lock << 8 | step, value the detents, the
  // locks as the step encoders: 0 pitch, 1 velocity, 2 gate and ties). StepNote: a step's notes moved
  // (index the step, value semitones). Open: a screen of the device's own (index a SCREEN_IDS entry),
  // never sent to the brain. TouchPreset: a preset held, to be written over (its index), the screen's own too.
  // Touch: a finger on the touch surface (index = across << 7 | up, 0 to 127 each, value the finger, 0 to 5),
  // TouchEnd: it lifted (index the finger). SongGo: the song to an entry of its order (index). SongHold: its scene comes
  // round until it is let go on (value 1), or not (0). SongEdit: the song made (index a SongOp, value what of it).
  // SongMenu: a scene held (index 0) or an entry of the order (1), by its number: the screen's own, what to do with it.
  static constexpr uint16_t KEY_DRUM = 0x100;
  // New: a scene of what plays. Add: the scene playing at the order's end. Bars, Times: so many more. Soon: a scene asked
  // for starts at the next bar line (1) or the end of the one playing (0). Vary: 1 or 0. Cut: the scene, here. Clip: a
  // track on its next one. Move: an entry (from * 256 + to). Out: an entry. Remove: a scene. Keep: the order as played, or not.
  enum SongOp : uint8_t { SONG_NEW, SONG_ADD, SONG_BARS, SONG_TIMES, SONG_SOON, SONG_VARY, SONG_CUT, SONG_CLIP, SONG_MOVE, SONG_OUT, SONG_REMOVE, SONG_KEEP };
  enum : uint8_t { STEP_HOLD = 1, STEP_LET_GO = 2, STEP_STAY = 3, STEP_OPEN = 4 };
  enum class Kind : uint8_t {
    None, Set, ToggleStep, SelectTrack, Pad, Key, Turn, SelectStep, ClearStep, DrumLane, Tool, EuclidLane, EuclidFlip, EuclidMute, CellsBar,
    StepLock, StepNote, StepOn, Open, TouchPreset, Touch, TouchEnd, SongGo, SongHold, SongEdit, SongMenu
  } kind = Kind::None;
  uint16_t index = 0;
  float value = 0;
};

class FaceView {
public:
  FaceView(const mc::ControlTable& t, mc::ui::Face f) : table(t), face(std::move(f)) {
    for (const auto& p : face.parts)
    {
      for (const auto& n : p.second.nodes)
        for (const auto& w : n.when) switches.push_back({w.nrpn, false, 0.0f});
      for (const auto& i : p.second.instead) switches.push_back({i.nrpn, i.follow, 0.0f});
    }
    choose(face.chosen);
  }

  void choose(const std::string& id) {
    chosen = id;
    target = nullptr;
    held = nullptr;
    hint = nullptr;
    pageTint = 0;
    helperDrawn = false;
    for (auto& f : fingers) f = KeyFinger{};
    for (const auto& c : face.choices)
      if (c.id == id) pageTint = c.tint;
    lay();
  }

private:
  // The page's areas and controls in their places, those of them there are now.
  void lay() {
    placed.clear();
    const auto areas = mc::ui::layoutFace(face, bounds, GAP, [](const mc::ui::Cell& c) {
      return c.kind == mc::ui::Cell::Kind::Keys ? c.columns * KEY_W + (c.columns - 1) * GAP : 0;
    });
    for (const auto& a : areas) {
      const mc::ui::Cell* c = face.cell(a.name);
      Area area{a.name, a.r, c, nullptr, {}, ~0u, false};
      if (c && c->kind == mc::ui::Cell::Kind::Part) {
        area.panel = face.part(mc::ui::partFor(c->part, chosen));
        if (area.panel) area.panel = faceOf(area.panel);
        if (area.panel) {
          const mc::ui::Rect inner{a.r.x + PAD, a.r.y + TITLE_H, a.r.w - 2 * PAD, a.r.h - TITLE_H - PAD};
          for (const auto& pn : mc::ui::layoutPanel(*area.panel, inner, GAP, [this](const mc::ui::Node& k) { return shown(k); })) area.nodes.push_back({pn.node, pn.r, ~0u});
        }
      }
      placed.push_back(std::move(area));
    }
    full = true;
  }

public:
  void setBounds(mc::ui::Rect r) {
    bounds = r;
    choose(chosen);
  }

  // The page as the controls that show and hide its parts say: laid out again when one did, the finger
  // still on what it holds; and its two ways in the colours of what they set.
  void settle(const FaceState& s) {
    std::vector<bool> was;
    for (const auto& a : placed)
      if (a.panel)
        for (const auto& n : a.panel->nodes) was.push_back(shown(n));
    for (auto& w : switches) w.value = valueOf(static_cast<uint16_t>(w.nrpn + (w.follow ? s.track * TRACK_STRIDE : 0)), s);
    size_t i = 0;
    bool other = false, ways = false;
    for (const auto& a : placed)
      if (a.panel) {
        other = other || faceOf(face.part(mc::ui::partFor(a.cell->part, chosen))) != a.panel;
        for (const auto& n : a.panel->nodes) other = other || was[i] != shown(n), ways = ways || n.way, ++i;
      }
    for (int k = 0; k < 2; ++k) {
      const uint32_t t = axisTint(axisOf(k, s));
      if (t != wayTint[k]) wayTint[k] = t, full = full || ways;
    }
    if (!other) return;
    auto nodeOf = [](const PlacedNode* p) { return p ? p->node : nullptr; };
    const auto *t = nodeOf(target), *h = nodeOf(held), *q = nodeOf(hint);
    const mc::ui::Node* keys[6];
    for (int k = 0; k < 6; ++k) keys[k] = nodeOf(fingers[k].node);
    lay();
    auto placeOf = [&](const mc::ui::Node* n) -> PlacedNode* {
      if (n)
        for (auto& a : placed)
          for (auto& p : a.nodes)
            if (p.node == n) return &p;
      return nullptr;
    };
    target = placeOf(t), held = placeOf(h), hint = placeOf(q);
    for (int k = 0; k < 6; ++k) fingers[k].node = placeOf(keys[k]);
    if (t && !target) dragOwed = false, dragIndex = -1, spin = 0;
  }

  void draw(const FaceState& s) {
    auto& d = gfx();
    settle(s);
    dirty.clear();
    // a step's details over the controls below its steps: everything drawn again when they come or go
    const bool details = detailsWanted(s);
    if (details != detailsDrawn) full = true;
    if (details) detailsRect = detailsArea();
    if (details && detailsFor != s.step) openDetails(s);
    if (!details) detailsFor = -1;
    if (full) {
      d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, col(face.look.face));
      dirty.push_back(bounds);
    }
    // the magnified control: where it was drawn is drawn again when it moves or goes
    const Helper want = helperWanted(s);
    if (helperDrawn && !full && (want.kind == HelperKind::None || !same(want.r, helperRect))) uncover(helperRect);
    if (want.kind == HelperKind::None || full) helperDrawn = false;
    bool under = false;  // something under the helper drawn again: the helper over it again
    for (auto& a : placed) {
      if (!a.cell) continue;
      switch (a.cell->kind) {
        case mc::ui::Cell::Kind::Keys:
          if (!full && !a.stale) break;
          drawKeys(a);
          if (!full) dirty.push_back(a.r);
          a.stale = false;
          under = under || overlaps(a.r, want.r);
          break;
        case mc::ui::Cell::Kind::Screen: {
          const uint32_t k = screenKey(s);
          if (k == a.drawn && !full && !a.stale) break;
          a.drawn = k;
          a.stale = false;
          drawScreen(a, s);
          if (!full) dirty.push_back(a.r);
          under = under || overlaps(a.r, want.r);
          break;
        }
        case mc::ui::Cell::Kind::Part:
          if (full || a.stale) drawPanelFrame(a);
          a.stale = false;
          for (auto& n : a.nodes) {
            if (details && overlaps(n.r, detailsRect)) continue;  // under the details
            if (n.node->type == mc::ui::NodeType::Touchpad) {  // a column at a time
              if (drawPad(n, s)) under = under || overlaps(n.r, want.r);
              continue;
            }
            const uint32_t k = keyOf(n, s);
            if (k == n.drawn && !full) continue;
            n.drawn = k;
            drawNode(n, s);
            if (!full) dirty.push_back(n.r);
            under = under || overlaps(n.r, want.r);
          }
          break;
      }
    }
    if (details) {
      const uint32_t k = detailsKey(s);
      if (full || k != detailsDrawnKey || overlaps(detailsRect, want.r)) {
        drawDetails(s);
        detailsDrawnKey = k;
        if (!full) dirty.push_back(detailsRect);
      }
    }
    detailsDrawn = details;
    if (want.kind != HelperKind::None) {
      const uint32_t k = helperKey(want, s);
      if (!helperDrawn || k != helperDrawnKey || under || full) {
        drawHelper(want, s);
        helperDrawn = true;
        helperDrawnKey = k;
        helperRect = want.r;
        if (!full) dirty.push_back(want.r);
      }
    }
    full = false;
    present();
  }

  // A touch at (x, y): pressed this frame, still down (moved or not: call it every frame it is),
  // or released. Returns how many things the brain should do, each action(i); a page change is the
  // view's own. Each control tells a tap from a hold and a drag (mc::ui::Press): what a hold does is
  // its `hold` (a value back to its default, a track muted, an action that fires only when held).
  int touch(int x, int y, bool pressed, bool released, const FaceState& s) {
    outN = 0;
    const uint32_t now = millis();
    if (released) {
      letGo(s, now);
      keyUp(PRIMARY);
      detailsUp(PRIMARY);
      return outN;
    }
    if (pressed) {
      letGo(s, now);  // a release never seen
      keyUp(PRIMARY);
      detailsUp(PRIMARY);
      if (onDetails(x, y)) {
        detailsPress(PRIMARY, x, y, s);
        return outN;
      }
      if (Area* a = areaAt(x, y); a && a->cell->kind == mc::ui::Cell::Kind::Keys) {
        pressKey(*a, x, y, s);
      } else if (PlacedNode* n = nodeAt(x, y)) {
        int px = x, py = y;  // what a finger beside the control means on it
        mc::ui::onto(n->r, px, py);
        if (n->node->type == mc::ui::NodeType::Keyboard) {
          keyDown(PRIMARY, *n, px, py, s);
        } else {
          target = n;
          pressMs = now;
          press = mc::ui::Press(timingOf(*n->node));
          press.down(x, y, now);
          pressNode(*n, px, py, s);
        }
      }
      return outN;
    }
    if (fingerOf(PRIMARY)) {
      keyMove(PRIMARY, x, y, s);
      return outN;
    }
    if (detailsTouch(PRIMARY)) {
      detailsMove(PRIMARY, x, y);
      return outN;
    }
    if (!target) return 0;
    switch (press.at(x, y, now, spin != 0)) {
      case mc::ui::Press::Event::Hold: holdNode(*target, s); break;
      case mc::ui::Press::Event::Repeat: spinBy(*target, s, spin); break;
      default: break;
    }
    if (press.dragged()) dragNode(*target, x, y, s);
    return outN;
  }
  const FaceAction& action(int i) const { return out_[i]; }

  // Another finger than the first (`id` the touch screen's own): it plays the keys and the pads alone,
  // so a chord can be held. Lifted (or lost: `released`) lets its key go.
  int touchKey(int id, int x, int y, bool pressed, bool released, const FaceState& s) {
    outN = 0;
    if (released) {
      keyUp(id);
      detailsUp(id);
      padUp(id);
    } else if (pressed) {
      if (onDetails(x, y)) detailsPress(id, x, y, s);
      else if (onPad(x, y)) padDown(id, x, y, s);
      else if (PlacedNode* n = keyboardAt(x, y)) {
        mc::ui::onto(n->r, x, y);
        keyDown(id, *n, x, y, s);
      }
    } else if (detailsTouch(id)) {
      detailsMove(id, x, y);
    } else if (padFinger(id)) {
      padMove(id, x, y, s);
    } else {
      keyMove(id, x, y, s);
    }
    return outN;
  }
  // Whether (x, y) is on the touch surface: every finger there plays (touchKey), so another works the
  // controls round it meanwhile.
  bool onPad(int x, int y) {
    const PlacedNode* n = onDetails(x, y) ? nullptr : nodeAt(x, y);
    return n && n->node->type == mc::ui::NodeType::Touchpad;
  }
  // Whether a finger by that id plays a key now, or holds something of a step's details (else a new
  // one does only on the keys).
  bool playsKey(int id) const {
    for (const auto& f : fingers)
      if (f.id == id) return true;
    for (const auto& f : dfingers)
      if (f.id == id) return true;
    for (const auto& f : pfingers)
      if (f.id == id) return true;
    return false;
  }
  // What a finger at (x, y) would work, by name ("volume", "steps 3", "details lock 2"), "" for
  // nothing: the hit test itself, so what is measured (tools/fifth_face/fingers.sh) is what a finger finds.
  std::string targetAt(int x, int y, const FaceState& s) {
    if (onDetails(x, y)) {
      const int c = detailsCell(x, y, s);
      return c < 0 ? "" : c < 10 ? "details button " + std::to_string(c) : c < 100 ? "details lock " + std::to_string(c - 10) : "details key " + std::to_string(c - 100);
    }
    const Area* a = areaAt(x, y);
    if (a && a->cell->kind == mc::ui::Cell::Kind::Keys) {
      const int k = keyAt(*a, x, y);
      return k < 0 ? "" : "page " + a->cell->keys[k].choice;
    }
    const PlacedNode* n = nodeAt(x, y);
    if (!n) return "";
    mc::ui::onto(n->r, x, y);
    const int c = cellAt(*n, x, y, s);
    return c < 0 ? "" : c == ONE ? n->node->id : n->node->id + " " + std::to_string(c);
  }
  // How much of the screen the last draw changed, in pixels.
  int dirtyArea() const {
    int n = 0;
    for (const auto& r : dirty) n += r.w * r.h;
    return n;
  }
  // Whether the magnified control is on the screen (as last drawn).
  bool helperShown() const { return helperDrawn; }

  const std::string& page() const { return chosen; }

  // The back buffer for another screen drawn in the face's place (the Library), and the way to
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
  static constexpr uint16_t KNOB_NRPN = 0x200;  // the first track's first knob (mc::brain::TRACK_KNOB_NRPN_BASE)
  static const char* routeShort(uint8_t r) { return routeWord(r); }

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
    bool stale;  // drawn over (by the magnified control): drawn again whole
  };

  // ---- where a finger is: the area, the control and the part of it a touch means. Between two
  // controls, or on the frame round them, it means the nearest (mc::ui::nearest), so a control answers
  // over more than it draws.

  static constexpr int REACH = PAD + GAP / 2;  // from a control to the middle of the gap past its frame
  static constexpr int ONE = 1 << 20;          // cellAt's answer for a control that is one target
  static constexpr int LANE_STEP = 100;        // Euclid's cells: its lanes, then its steps from here

  Area* areaAt(int x, int y) {
    const int i = mc::ui::nearest(static_cast<int>(placed.size()), [&](int k) { return placed[k].r; }, x, y, GAP / 2);
    return i >= 0 && placed[i].cell ? &placed[i] : nullptr;
  }
  PlacedNode* nodeAt(int x, int y) {
    Area* a = areaAt(x, y);
    if (!a) return nullptr;
    const int i = mc::ui::nearest(static_cast<int>(a->nodes.size()), [&](int k) { return a->nodes[k].r; }, x, y, REACH);
    return i < 0 ? nullptr : &a->nodes[i];
  }
  // The details, and the frame round them (what lies under them there is not to be touched).
  bool onDetails(int x, int y) const {
    const auto& r = detailsRect;
    return detailsDrawn && x >= r.x - REACH && x < r.x + r.w + REACH && y >= r.y - GAP / 2 && y < r.y + r.h + REACH;
  }
  template <class At>
  static int cellOf(int n, At at, int x, int y) { return mc::ui::nearest(n, at, x, y, GAP); }

  // The part of a control under (x, y): a track, a step, a lane, a pad...; ONE when it is one target,
  // -1 between them.
  int cellAt(const PlacedNode& n, int x, int y, const FaceState& s) const {
    const auto& r = n.r;
    switch (n.node->type) {
      case mc::ui::NodeType::Tracks: return n.node->view == "one" ? (x < r.x + r.w / 2 ? 0 : 1) : trackAt(r, x);
      case mc::ui::NodeType::Steps: return stepAt(r, s, x, y);
      case mc::ui::NodeType::Drums:
        return s.drums ? cellOf(16, [&](int k) { return laneCell(r, 16, k); }, x, y) : -1;
      case mc::ui::NodeType::Euclid: {
        const int lanes = lanesShown(s), steps = std::min<int>(32, s.laneLen);
        const int k = cellOf(lanes + steps, [&](int i) { return i < lanes ? laneCell(laneStrip(r), lanes, i) : gridStep(laneSteps(r), s.laneLen, i - lanes); }, x, y);
        return k < lanes ? k : LANE_STEP + k - lanes;
      }
      case mc::ui::NodeType::Cells: {
        if (!s.cellsLoaded) return -1;
        const uint32_t left = s.cellsBars > firstBar(s) ? s.cellsBars - firstBar(s) : 0;
        return cellOf(static_cast<int>(std::min<uint32_t>(32, left)), [&](int k) { return barCell(r, k); }, x, y);
      }
      case mc::ui::NodeType::Song: return songCellAt(n, x, y, s);
      case mc::ui::NodeType::Program:
        switch (programMode(s.tracks[s.track])) {
          case ProgramMode::Gm: return cellOf(24, [&](int k) { return k < 16 ? familyCell(r, k) : patchCell(r, k - 16); }, x, y);
          case ProgramMode::Kits: return cellOf(static_cast<int>(mc::gm::DRUM_KIT_COUNT), [&](int k) { return kitCell(r, k); }, x, y);
          case ProgramMode::Numbers: return cellOf(8, [&](int k) { return stepCell(r, k / 4, k % 4); }, x, y);
          case ProgramMode::Cells: return cellOf(cells::FAMILY_COUNT + 1 + 8, [&](int k) { return k <= cells::FAMILY_COUNT ? cellsFamilyCell(r, k) : patchCell(r, k - cells::FAMILY_COUNT - 1); }, x, y);
          case ProgramMode::Chip: return cellOf(chipCount(false), [&](int k) { return chipCell(r, k, false); }, x, y);
          case ProgramMode::ChipKits: return cellOf(chipCount(true), [&](int k) { return chipCell(r, k, true); }, x, y);
        }
        return -1;
      case mc::ui::NodeType::Perform: return cellOf(16, [&](int k) { return performCell(r, k); }, x, y);
      case mc::ui::NodeType::Keyboard: {
        if (!padsFor(s) && x < keysArea(r).x) return y < r.y + r.h / 2 ? 200 : 201;  // the octave keys
        return noteAt(n, x, y, s);
      }
      case mc::ui::NodeType::Touchpad: {
        const auto m = touchMap(s);
        return padStep(r, 0, m.steps(0), x) + 16 * padStep(r, 1, m.steps(1), y);
      }
      case mc::ui::NodeType::Knob:
        if (n.node->view == "spinner") return 1 + spinSide(r, x);
        if (n.node->view == "upright") return y < r.y + r.h / 2 ? 2 : 0;
        if (n.node->view == "slider") return x < r.x + r.w / 2 ? 0 : 1;
        if (n.node->view == "presets") return presetAt(r, x);
        if (n.node->view == "segments") {
          const int i = indexOf(*n.node, s);
          return i < 0 ? -1 : static_cast<int>(segmentAt(n, table.at(static_cast<uint16_t>(i)), x));
        }
        return ONE;
      default: return ONE;
    }
  }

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

  // What a touch asks of the brain, a few at a time (a curve's handle moves two controls).
  static constexpr int OUT_MAX = 4;
  FaceAction out_[OUT_MAX];
  int outN = 0;
  // The control under the finger, and the finger told apart: a tap, a hold, a drag.
  PlacedNode* target = nullptr;
  mc::ui::Press press;
  // A drag sends a value only when it changes, and at most every DRAG_MS, so the brain (and the gear
  // the brain sends it to over 31250 baud) is not flooded: a flood held up the clock (Tab5,
  // 2026-12-15). The value held back last goes out on release.
  static constexpr uint32_t DRAG_MS = 20;
  int dragIndex = -1;
  float dragSent = 0, dragPending = 0;
  uint32_t dragSentMs = 0;
  bool dragOwed = false;
  // a pad or a button held down, and what letting go of it sends
  PlacedNode* held = nullptr;
  FaceAction heldRelease;
  // the keys under the fingers, each finger by its id (the first finger's PRIMARY); the octave the
  // keys are moved by, and its key while pressed
  struct KeyFinger {
    int id = -1;
    PlacedNode* node = nullptr;
    int note = -1;
    bool drum = false;
  };
  static constexpr int PRIMARY = 1000;
  KeyFinger fingers[6];
  int octave = 0, octavePressed = 0, octaveId = -1;
  // the fingers on the touch surface: each by its id, what it last asked. They outlive a page change, so
  // the lift of one is still told.
  struct PadFinger {
    int id = -1;
    mc::ui::Rect r;  // the surface it came down on
    int x = -1, y = 0;  // what it last asked, 0 to 127 across and up
  };
  PadFinger pfingers[FaceState::Pad::FINGERS];
  int padLast = -1;                          // the one that moved last
  uint32_t padGround = 0, padLit = 0, padOver = 0;  // what its ground, its notes and what lies over it showed
  // where the lines, rings and words over its ground were drawn
  static constexpr int OVER_MAX = 24;
  mc::ui::Rect overs[OVER_MAX];
  int overN = 0;
  // the controls that show and hide parts, and their values as laid out
  struct Switch {
    uint16_t nrpn;
    bool follow;  // the active track's
    float value;
  };
  std::vector<Switch> switches;
  int switched(uint16_t nrpn, bool follow) const {
    for (const auto& w : switches)
      if (w.nrpn == nrpn && w.follow == follow) return static_cast<int>(w.value);
    return -1;
  }
  // The part shown in a part's place, itself unless one of its `instead` says so.
  const mc::ui::Panel* faceOf(const mc::ui::Panel* p) const {
    if (p)
      for (const auto& i : p->instead)
        if (switched(i.nrpn, i.follow) == i.value) return face.part(i.part);
    return p;
  }
  bool shown(const mc::ui::Node& n) const {
    if (n.when.empty()) return true;
    for (const auto& w : n.when)
      if (std::count(w.values.begin(), w.values.end(), switched(w.nrpn, false))) return true;
    return false;
  }
  // the touch surface's two ways in the colours of what they set
  uint32_t wayTint[2] = {0, 0};
  // the value slid by the finger, and the detents of it already sent (an encoder's, a step's)
  mc::ui::Slide slide;
  int slideSent = 0;
  bool sliding = false;  // the finger on the control has moved: its slide begun
  // when the finger came down on its control (the magnified control waits a little: a tap shows none)
  uint32_t pressMs = 0;
  // the magnified control as last drawn
  bool helperDrawn = false;
  mc::ui::Rect helperRect{0, 0, 0, 0};
  uint32_t helperDrawnKey = 0;
  // a step dragged: which way (0 not yet, 1 across: gate and ties, 2 up and down: note or velocity)
  int stepDragAxis = 0;
  // the step under the finger (a tap toggles it, a hold edits it), and whether the hold came
  int heldStep = -1;
  bool stepHolding = false;
  // details showed as it came down: a tap opens the step's details instead of toggling it
  bool stepBrowsing = false;
  // a spinner's side pressed (-1 minus, 1 plus, 0 neither) and the value it has stepped to
  int spin = 0;
  float spinValue = 0;
  // a curve's handle held, and the values it moved to that are still to go
  struct Want {
    int index;
    float value;
  };
  int curveHandle = -1;
  Want curveWant[2] = {{-1, 0}, {-1, 0}};
  bool curveOwed = false;
  uint32_t curveSentMs = 0;
  // an action that asks for a hold, tapped: it says so until hintUntil
  static constexpr uint32_t HINT_MS = 1500;
  const PlacedNode* hint = nullptr;
  uint32_t hintUntil = 0;
  // the page's colour (its choice's tint), 0 none
  uint32_t pageTint = 0;
  // the part of the control the finger came down on (cellAt)
  int pressCell = -1;
  // an encoder turned by a finger: a detent for every ENC_PX moved up or right
  static constexpr int ENC_PX = 14;
  // a step's details: where they are drawn, what they showed, the notes their keys reach (from when
  // they opened on that step), and the fingers on them (a key played, a lock turned, a button)
  bool detailsDrawn = false;
  mc::ui::Rect detailsRect{0, 0, 0, 0};
  uint32_t detailsDrawnKey = 0;
  int detailsFor = -1, detailsLo = 48, detailsHi = 71;
  struct DetailsFinger {
    int id = -1;
    int note = -1;  // a key it plays
    bool drum = false;
    int enc = -1;   // a lock it turns
    int button = -1;
    int x0 = 0, y0 = 0, sent = 0;  // where it came down, and a lock's detents sent
    bool turning = false;          // moved: its lock turns
    mc::ui::Slide slide;
  };
  DetailsFinger dfingers[4];

  // The encoder bank a node names (`"bank"`), -1 for none.
  static int encBank(const mc::ui::Node& n) { return encBankOf(n.bank.c_str()); }
  // A tool's action by its id.
  static bool toolOf(const std::string& id, const FaceState& s, FaceAction& out) {
    const int t = fifth::toolOf(id.c_str());
    if (t >= 0) {
      out = {FaceAction::Kind::Tool, static_cast<uint16_t>(t), 0};
      return true;
    }
    const int screen = screenOf(id.c_str());
    if (screen >= 0) {
      out = {FaceAction::Kind::Open, static_cast<uint16_t>(screen), 0};
      return true;
    }
    if (isStepTool(id.c_str()) && s.step != 0xFF) {
      out = {FaceAction::Kind::ClearStep, s.step, id == STEP_TOOL_IDS[1] ? 1.0f : 0.0f};
      return true;
    }
    return false;
  }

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
  void valueText(const mc::ui::Node& node, int i, const FaceState& s, char* out, size_t n) const {
    if (i < 0) {
      std::snprintf(out, n, "-");
      return;
    }
    if (node.format == "note") {
      // a MIDI note by name, middle C (60) C4
      static constexpr const char* NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      const int v = static_cast<int>(std::lround(s.values[i]));
      std::snprintf(out, n, "%s%d", NAMES[((v % 12) + 12) % 12], v / 12 - 1);
      return;
    }
    // an Enum shows its option's label (value lo + k), anything else the number and its unit
    const auto& c = table.at(static_cast<uint16_t>(i));
    const int iv = static_cast<int>(std::lround(s.values[i]));
    const int k = iv - static_cast<int>(c.lo);
    if (endsWith(c.id, ".route") && c.type == mc::CtlType::Enum) std::snprintf(out, n, "%s", routeWord(static_cast<uint8_t>(iv)));
    else if (endsWith(c.id, ".also") && c.type == mc::CtlType::Enum) std::snprintf(out, n, "%s", iv <= 0 ? "None" : routeWord(static_cast<uint8_t>(iv - 1)));
    else if (c.type == mc::CtlType::Enum && c.options && k >= 0 && k < c.optionCount) std::snprintf(out, n, "%s", c.options[k]);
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

  // What a control shows, as a number that changes when it does: its state, and the finger on it
  // (a hold coming, a spinner's side, a curve's handle, a hint).
  uint32_t keyOf(const PlacedNode& n, const FaceState& s) const {
    uint32_t h = stateKey(n, s);
    if (target == &n) h = mix(mix(mix(h, 1u + static_cast<uint32_t>(holdShown(n) * 12)), spin + 2), curveHandle + 2);
    if (n.node->type == mc::ui::NodeType::Action) h = mix(mix(h, hinting(n)), target == &n && press.held());
    return h;
  }
  uint32_t stateKey(const PlacedNode& n, const FaceState& s) const {
    uint32_t h = 2166136261u;
    switch (n.node->type) {
      case mc::ui::NodeType::Steps:
        h = mix(mix(mix(mix(h, s.steps), s.length), s.playing ? s.curStep : 0xFF), s.track);
        h = mix(mix(mix(h, s.step), s.drums), s.tracks[s.track].route);
        for (const auto& v : s.stepViews) h = mix(mix(h, v.flags | v.vel << 8), v.note | v.notes << 8 | v.gate << 16 | v.tie << 24);
        for (const auto& v : s.stepViews)
          for (uint8_t k = 0; k < v.chord; ++k) h = mix(h, v.chordNotes[k]);
        break;
      case mc::ui::NodeType::Encoder: {
        const int b = encBank(*n.node);
        if (b >= 0) h = mixText(h, s.enc[b][n.node->enc & 7]);
        if (b == ENC_STEP) h = mix(h, s.step);
        break;
      }
      case mc::ui::NodeType::Drums:
        h = mixText(mix(mix(mix(mix(h, s.drums), s.drumLane), s.track), s.step), s.stepNote);
        break;
      case mc::ui::NodeType::Euclid:
        h = mix(mix(mix(mix(mix(h, s.lane), s.laneHits), s.laneFlips), s.laneLen), s.playing ? s.lanePos : 0xFF);
        h = mix(mix(h, s.track), s.drums);
        for (uint8_t i = 0; i < s.laneCount && i < 16; ++i)
          h = mixText(mix(mix(h, s.lanes[i].pulses | s.lanes[i].len << 8), s.lanes[i].live | s.lanes[i].muted << 1), s.lanes[i].name);
        break;
      case mc::ui::NodeType::Cells:
        h = mix(mix(mix(mix(mix(h, s.cellsLoaded), s.cellsBars), s.cellsBar), s.cellsWindow), s.cellsWindowStart);
        h = mixText(mix(h, held == &n), s.cellsName);
        break;
      case mc::ui::NodeType::Song: h = songKey(n, s, h); break;
      case mc::ui::NodeType::Action:
        h = mix(mix(h, held == &n), s.step);
        break;
      case mc::ui::NodeType::Tracks:
        h = mix(h, s.track);
        for (const auto& t : s.tracks) {
          h = mixText(mixText(h, t.label), t.patch);
          h = mix(mix(mix(h, t.route), t.muted | t.solo << 1 | t.hasSteps << 2 | t.hasLanes << 3), t.activity >> 4);
        }
        for (int t = 0; t < 8; ++t) h = mixValue(h, norm(volumeOf(t), s));
        break;
      case mc::ui::NodeType::Program: {
        const auto& t = s.tracks[s.track];
        h = mix(mix(mix(mix(mix(h, s.track), t.route), t.channel), t.program), t.bank);
        if (t.route == ROUTE_CELLS) h = mix(mix(mix(mix(h, s.cardStamp), cellsBrowse + 1), cellsBrowseTrack + 1), cardPage);
        break;
      }
      case mc::ui::NodeType::Perform:
        h = mix(mix(h, s.fxOn), s.fxTargets);
        break;
      case mc::ui::NodeType::Keyboard:
        h = mix(mix(mix(h, static_cast<uint32_t>(octave + 8)), octavePressed + 2), s.drums);
        h = mix(h, s.step);
        if (const StepView* v = lightingStep(s))
          for (uint8_t k = 0; k <= v->chord; ++k) h = mix(h, k < v->chord ? v->chordNotes[k] + 1u : v->flags & StepView::ACTIVE);
        for (const auto& f : fingers) h = mix(h, static_cast<uint32_t>(f.note + 1));
        for (const auto k : s.keysHeld) h = mix(h, k);
        break;
      case mc::ui::NodeType::Button:
        h = mix(h, held == &n);
        // fall through: and its control's value
      default:
        if (follows(*n.node)) h = mix(h, s.track);
        if (n.node->view == "presets") {
          h = mix(h, s.pad.changed);
          for (int k = 0; k < mc::brain::TOUCH_PRESET_COUNT; ++k) h = mixText(mix(h, s.pad.ways[k][0] | s.pad.ways[k][1] << 8), s.pad.presets[k]);
        }
        for (const char* c = labelOf(*n.node, s); *c; ++c) h = mix(h, static_cast<uint8_t>(*c));
        for (const auto& b : n.node->bind) {
          const int i = table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + (b.follow ? s.track * TRACK_STRIDE : 0)));
          h = mixValue(h, i >= 0 ? s.values[i] : 0);
        }
        if (n.node->view == "play") h = mix(mix(h, s.beat), s.playing | s.recording << 1);
        if (n.node->view == "record") h = mix(h, s.recording | s.playing << 1);
        if (n.node->type == mc::ui::NodeType::Fader || n.node->type == mc::ui::NodeType::Switch) {
          // a track's fader or mute shows whether it sounds
          const int t = trackOf(*n.node);
          if (t >= 0) h = mix(h, s.tracks[t].muted);
        }
    }
    return h;
  }

  // A track's volume, by control index: what its key slides.
  static constexpr uint16_t VOLUME_NRPN = 0x104;  // track 1's
  int volumeOf(int track) const { return table.indexOfNrpn(static_cast<uint16_t>(VOLUME_NRPN + track * TRACK_STRIDE)); }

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
      // each page in its own colour: lit when chosen, a stripe along the bottom when not
      uint32_t tint = face.look.accent;
      for (const auto& c : face.choices)
        if (c.id == k.choice && c.tint) tint = c.tint;
      const uint16_t fill = on ? col(tint) : col(face.look.key);
      d.fillRoundRect(x, y, kw, kh, 10, fill);
      if (!on) d.fillRoundRect(x + 14, y + kh - 9, kw - 28, 4, 2, col(deep(tint, 200)));
      d.setTextColor(on ? col(face.look.face) : col(face.look.ink), fill);
      fit(keyLabel(k).c_str(), x + kw / 2, y + kh / 2, kw - 12, 24, 18);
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
    if (chosen == SONG_PAGE && s.song.on) h = mix(mix(mix(mix(mix(h, s.song.entry), s.song.time), s.song.bar), s.song.next), s.song.held | s.song.ended << 1 | s.song.writing << 2);
    return mixText(h, s.cellsName);
  }

  // The device's screen, as the AtomS3R's: the tempo with the beat, MIDI on each port
  // (U the controller, A B C the buses), the Cells loop, the active track and its sound, the
  // transposition, and the value changed last.
  void drawScreen(const Area& a, const FaceState& s) {
    auto& d = gfx();
    const auto& r = a.r;
    const uint16_t bg = col(0x000000), line = col(face.look.line), ink = col(face.look.ink), muted = col(tones::QUIET);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 10, bg);
    d.drawRoundRect(r.x, r.y, r.w, r.h, 10, line);
    const int top = r.y + 10, mid = r.y + r.h / 2;
    int x = r.x + 18;  // the transport's state is on its own keys (Play, Record)
    char buf[48];
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(ink, bg);
    std::snprintf(buf, sizeof(buf), "%u", s.bpm);
    d.drawString(buf, x, mid);
    x += d.textWidth("888") + 8;
    d.fillCircle(x + 8, mid, 8, s.beat ? col(face.look.accent) : col(tones::LINE));
    x += 30;
    // the ports
    static constexpr const char* PORTS[5] = {"U", "A", "B", "C", "D"};
    d.setFont(&fonts::DejaVu18);
    for (int i = 0; i < 5; ++i) {
      const bool on = (s.ports >> i) & 1u;
      const uint16_t c = on ? col(tones::port(i)) : col(tones::LINE);
      d.setTextDatum(middle_center);
      d.setTextColor(c, bg);
      d.drawString(PORTS[i], x + 9, mid - 8);
      d.fillRect(x, mid + 8, 18, 5, c);
      x += 24;
    }
    x += 8;
    // the Cells loop, when a piece is loaded
    if (s.cellsLoaded) {
      const uint16_t c = s.cellsMuted ? col(tones::WARN) : col(tones::LOOP);
      d.fillRoundRect(x, mid - 14, 28, 28, 6, c);
      d.setTextDatum(middle_center);
      d.setTextColor(bg, c);
      d.drawString("C", x + 14, mid);
      x += 38;
    }
    if (chosen == SONG_PAGE && s.song.on) return drawSongWords(r, x, s);
    // the active track: its route's colour, its name and its sound
    const auto& t = s.tracks[s.track];
    const uint16_t rc = col(tones::route(t.route));
    d.fillRoundRect(x, top, 6, r.h - 20, 3, rc);
    x += 16;
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(rc, bg);
    std::snprintf(buf, sizeof(buf), "T%u %s", s.track + 1, t.label);
    const int room = r.x + r.w - 280 - x - 8;  // up to the transposition
    fit(buf, x, top, room, 24, 18);
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(bottom_left);
    d.setTextColor(ink, bg);
    if ((isSam(t.route) && !isKit(t)) || (t.route >= 5 && t.patch[0])) std::snprintf(buf, sizeof(buf), "%03u %s", t.program, t.patch);
    else if (isKit(t)) std::snprintf(buf, sizeof(buf), "%s", t.patch);
    else std::snprintf(buf, sizeof(buf), "%s ch %u  prog %u", routeShort(t.route), t.channel, t.program);
    fit(buf, x, r.y + r.h - 10, room, 18, 12);
    // the transposition, lit while the keys are set to transpose
    const int tx = r.x + r.w - 280;
    if (s.transpose[0]) {
      const uint16_t tc = s.transposeArmed ? col(tones::TRANSPOSE) : col(tones::KEY);
      d.fillRoundRect(tx, mid - 16, 76, 32, 8, tc);
      d.setTextDatum(middle_center);
      d.setTextColor(ink, tc);
      d.drawString(s.transpose, tx + 38, mid);
    }
    // the last value changed
    d.setTextDatum(top_right);
    d.setTextColor(muted, bg);
    fit(s.lastLabel, r.x + r.w - 16, top, 180, 18, 12);
    d.setTextDatum(bottom_right);
    d.setTextColor(col(face.look.accent), bg);
    fit(s.lastValue, r.x + r.w - 16, r.y + r.h - 8, 180, 24, 18);
  }

  void drawPanelFrame(const Area& a) {
    auto& d = gfx();
    d.drawRoundRect(a.r.x, a.r.y, a.r.w, a.r.h, 10, col(face.look.line));
    // what sets one way of the touch surface on a plate of its own
    for (int k = 0; k < 2; ++k) {
      int x0 = W, y0 = H, x1 = 0, y1 = 0;
      for (const auto& n : a.nodes)
        if (n.node->way == 'x' + k) x0 = std::min(x0, n.r.x), y0 = std::min(y0, n.r.y), x1 = std::max(x1, n.r.x + n.r.w), y1 = std::max(y1, n.r.y + n.r.h);
      if (x1 > x0) d.fillRoundRect(x0 - 4, y0 - 4, x1 - x0 + 8, y1 - y0 + 8, 10, col(mc::ui::hue::mix(face.look.face, wayTint[k], 120)));
    }
  }

  // ---- colour and text

  // A control's colour: its own tint, else its page's, else the face's accent.
  uint32_t tintOf(const mc::ui::Node& n) const { return n.tint ? n.tint : n.way ? wayTint[n.way == 'y'] : accent(); }
  uint32_t accent() const { return pageTint ? pageTint : face.look.accent; }
  // A tint sunk into the key colour, for what is on but not lit, and for under a curve.
  uint32_t deep(uint32_t tint, uint8_t k = 70) const { return mc::ui::hue::mix(face.look.key, tint, k); }

  void setPx(int px) {
    auto& d = gfx();
    d.setFont(px >= 40 ? &fonts::DejaVu40 : px >= 24 ? &fonts::DejaVu24 : px >= 18 ? &fonts::DejaVu18 : &fonts::DejaVu12);
  }
  // `t` at (x, y) by the datum set, in the largest size from `px` down to `minPx` that fits `room`,
  // cut short with ".." when even that one does not.
  void fit(const char* t, int x, int y, int room, int px, int minPx = 12) {
    auto& d = gfx();
    static constexpr int SIZES[4] = {40, 24, 18, 12};
    int sizes[4], n = 0;
    for (int sz : SIZES)
      if (sz <= px && sz >= minPx) sizes[n++] = sz;
    if (!n) sizes[n++] = px;
    const int size = mc::ui::fitSize(t, room, sizes, n, [&](const char* s, int p) {
      setPx(p);
      return static_cast<int>(d.textWidth(s));
    });
    setPx(size);
    char buf[64];
    mc::ui::fitText(t, room, [&](const char* s) { return static_cast<int>(d.textWidth(s)); }, buf, sizeof(buf));
    d.drawString(buf, x, y);
  }

  // How far a hold on this control has come (0 to 1), for the bar that fills while the finger waits.
  float holdShown(const PlacedNode& n) const {
    if (target != &n || !waitsForHold(n) || press.held()) return 0;
    const float p = press.holdProgress(millis());
    return p < 0.15f ? 0 : p;  // a tap shows nothing
  }
  bool hinting(const PlacedNode& n) const { return hint == &n && static_cast<int32_t>(hintUntil - millis()) > 0; }

  // ---- the controls

  void drawNode(const PlacedNode& n, const FaceState& s) {
    drawBody(n, s);
    const float p = holdShown(n);
    if (p > 0) {
      // a bar along the top fills while a hold is coming
      auto& d = gfx();
      const auto r = n.node->type == mc::ui::NodeType::Tracks && pressCell >= 0 ? trackKey(n.r, pressCell) : n.r;
      d.fillRoundRect(r.x + 8, r.y + 3, r.w - 16, 5, 2, col(face.look.line));
      d.fillRoundRect(r.x + 8, r.y + 3, static_cast<int>((r.w - 16) * p), 5, 2, col(face.look.ink));
    }
  }

  void drawBody(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const uint16_t bg = col(face.look.key), ink = col(face.look.ink);
    const uint32_t tint = tintOf(*n.node);
    const uint16_t acc = col(tint);
    // the composite ones draw their own background
    switch (n.node->type) {
      case mc::ui::NodeType::Tracks: return n.node->view == "one" ? drawTrackOne(n, s) : drawTracks(n, s);
      case mc::ui::NodeType::Steps: return drawSteps(r, s);
      case mc::ui::NodeType::Program: return drawProgram(n, s);
      case mc::ui::NodeType::Perform: return drawPerform(r, s);
      case mc::ui::NodeType::Keyboard: return drawKeyboard(n, s);
      case mc::ui::NodeType::Drums: return drawDrums(r, s);
      case mc::ui::NodeType::Euclid: return drawEuclid(r, s);
      case mc::ui::NodeType::Cells: return drawCells(r, s);
      case mc::ui::NodeType::Song: return drawSong(n, s);
      case mc::ui::NodeType::Curve: return drawCurve(n, s);
      default: break;
    }
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(ink, bg);
    switch (n.node->type) {
      case mc::ui::NodeType::Knob: {
        if (n.node->view == "spinner") return drawSpinner(n, s);
        if (n.node->view == "segments") return drawSegments(n, s);
        if (n.node->view == "upright") return drawUpright(n, s);
        if (n.node->view == "cycle") return drawCycle(n, s);
        if (n.node->view == "presets") return drawPresets(n, s);
        if (n.node->view == "slider") return drawSlider(n, s);
        const int i = indexOf(*n.node, s);
        const float v = norm(i, s);
        const bool bi = bipolar(*n.node, i);
        char val[24];
        valueText(*n.node, i, s, val, sizeof(val));
        if (r.h < 100) {
          // too short for a dial: the label left, the value right, a bar along the bottom
          d.setTextDatum(middle_right);
          d.setFont(&fonts::DejaVu18);
          const int vw = d.textWidth(val);
          d.setTextColor(acc, bg);
          d.drawString(val, r.x + r.w - 10, r.y + (r.h - 8) / 2);
          d.setTextColor(ink, bg);
          d.setTextDatum(middle_left);
          fit(labelOf(*n.node, s), r.x + 10, r.y + (r.h - 8) / 2, r.w - 30 - vw, 18);
          const int bw = r.w - 20, bx = r.x + 10, by = r.y + r.h - 12;
          d.fillRect(bx, by, bw, 4, col(face.look.line));
          if (bi) {
            const int mid = bx + bw / 2, to = bx + static_cast<int>(bw * v);
            d.fillRect(std::min(mid, to), by, std::max(2, std::abs(to - mid)), 4, acc);
          } else if (bw * v >= 1) {
            d.fillRect(bx, by, static_cast<int>(bw * v), 4, acc);
          }
          break;
        }
        const int cx = r.x + r.w / 2, cy = r.y + r.h / 2 - 6, rad = std::max(8, std::min(r.w, r.h - 40) / 2 - 6);
        // a 270° arc from 7:30 to 4:30, filled as far as the value (from the top when it goes both ways)
        d.fillArc(cx, cy, rad, rad - 8, 135, 405, col(face.look.line));
        if (bi) {
          const float a = 135 + 270 * v;
          if (std::fabs(a - 270) >= 1) d.fillArc(cx, cy, rad, rad - 8, std::min(a, 270.0f), std::max(a, 270.0f), acc);
          d.fillRect(cx - 1, cy - rad - 3, 3, 6, col(face.look.ink));
        } else if (v > 0) {
          d.fillArc(cx, cy, rad, rad - 8, 135, 135 + 270 * v, acc);
        }
        d.setTextDatum(middle_center);
        d.setFont(&fonts::DejaVu18);
        if (d.textWidth(val) > 2 * (rad - 10)) fit(val, cx, cy + rad - 4, r.w - 12, 18);  // a word too wide goes under it
        else fit(val, cx, cy, 2 * (rad - 10), 24, 18);
        d.setTextDatum(bottom_center);
        fit(labelOf(*n.node, s), cx, r.y + r.h - 6, r.w - 12, 18);
        break;
      }
      case mc::ui::NodeType::Fader: {
        const int i = indexOf(*n.node, s);
        const float v = norm(i, s);
        const int t = trackOf(*n.node);
        const bool silent = t >= 0 && s.tracks[t].muted;
        const uint16_t fill = silent ? col(tones::WARN) : t >= 0 ? col(tones::route(s.tracks[t].route)) : acc;
        char val[24];
        valueText(*n.node, i, s, val, sizeof(val));
        const mc::ui::Rect tr = faderTrack(r);
        d.fillRoundRect(tr.x, tr.y, tr.w, tr.h, 6, col(face.look.line));
        const int fh = static_cast<int>(tr.h * v);
        if (fh > 0) d.fillRoundRect(tr.x, tr.y + tr.h - fh, tr.w, fh, 6, fill);
        // the cap where the value is
        d.fillRoundRect(r.x + 8, tr.y + tr.h - fh - 5, r.w - 16, 10, 4, ink);
        d.setTextDatum(top_center);
        fit(val, r.x + r.w / 2, r.y + 6, r.w - 8, 18);
        d.setTextDatum(bottom_center);
        fit(labelOf(*n.node, s), r.x + r.w / 2, r.y + r.h - 6, r.w - 8, 18);
        break;
      }
      case mc::ui::NodeType::Switch:
        if (n.node->view == "play" || n.node->view == "record") return drawTransportKey(n, s);
        // fall through
      case mc::ui::NodeType::Button: {
        const int i = indexOf(*n.node, s);
        const bool on = n.node->type == mc::ui::NodeType::Button ? held == &n : norm(i, s) >= 0.5f;
        // a track's mute and solo light in their own colours
        const bool mute = n.node->label == "Mute", solo = n.node->label == "Solo";
        const uint32_t lit = mute ? tones::WARN : solo ? tones::SOLO : tint;
        if (n.node->type == mc::ui::NodeType::Button || mute || solo) {
          // a key that lights whole
          if (on) d.fillRoundRect(r.x, r.y, r.w, r.h, 8, col(lit));
          d.setTextColor(on ? col(face.look.face) : ink, on ? col(lit) : bg);
        } else {
          // a switch: a lamp over its label, its key tinted while on
          const uint16_t fill = on ? col(deep(lit, 60)) : bg;
          if (on) d.fillRoundRect(r.x, r.y, r.w, r.h, 8, fill);
          d.fillRoundRect(r.x + r.w / 2 - 18, r.y + 8, 36, 6, 3, on ? col(lit) : col(face.look.line));
          d.setTextColor(on ? ink : col(tones::SOFT), fill);
        }
        d.setTextDatum(middle_center);
        fit(labelOf(*n.node, s), r.x + r.w / 2, r.y + r.h / 2 + 3, r.w - 12, 18);
        // a track muted by another's solo: an outline
        const int t = trackOf(*n.node);
        if (mute && !on && t >= 0 && s.tracks[t].muted) d.drawRoundRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 7, col(tones::WARN));
        break;
      }
      case mc::ui::NodeType::Encoder: {
        // an encoder of the controller: its label left, what the controller's screen shows right
        const int b = encBank(*n.node);
        const bool off = b == ENC_STEP && s.step == 0xFF;
        const char* value = b >= 0 && !off ? s.enc[b][n.node->enc & 7] : "-";
        // side by side when both fit, else the label above and the value below
        const int vw = d.textWidth(value);
        const bool fits = d.textWidth(labelOf(*n.node, s)) + vw + 36 <= r.w || r.h < 56;
        d.setTextColor(off ? col(tones::DIM) : ink, bg);
        d.setTextDatum(fits ? middle_left : top_left);
        fit(labelOf(*n.node, s), r.x + 10, fits ? r.y + r.h / 2 : r.y + 8, fits ? r.w - 40 - vw : r.w - 30, 18);
        d.setTextDatum(fits ? middle_right : bottom_right);
        d.setTextColor(off ? col(tones::DIM) : acc, bg);
        fit(value, r.x + r.w - 18, fits ? r.y + r.h / 2 : r.y + r.h - 8, r.w - 30, 18);
        // up and down: two chevrons along the right edge say it turns
        d.fillTriangle(r.x + r.w - 8, r.y + 6, r.x + r.w - 14, r.y + 12, r.x + r.w - 2, r.y + 12, col(face.look.line));
        d.fillTriangle(r.x + r.w - 8, r.y + r.h - 6, r.x + r.w - 14, r.y + r.h - 12, r.x + r.w - 2, r.y + r.h - 12, col(face.look.line));
        break;
      }
      case mc::ui::NodeType::Action: {
        const bool on = held == &n || (target == &n && press.held());
        const bool off = (n.node->id == "clear_locks" || n.node->id == "clear_step") && s.step == 0xFF;
        const bool confirm = holdOf(*n.node) == "confirm";
        const uint32_t lit = confirm ? tones::WARN : tint;  // what needs a hold is what cannot be undone
        if (on) d.fillRoundRect(r.x, r.y, r.w, r.h, 8, col(lit));
        else if (confirm) d.drawRoundRect(r.x, r.y, r.w, r.h, 8, col(deep(lit, 150)));
        d.setTextColor(on ? col(face.look.face) : off ? col(tones::DIM) : ink, on ? col(lit) : bg);
        d.setTextDatum(middle_center);
        if (hinting(n)) {
          d.setTextColor(col(lit), bg);
          fit("Hold to do it", r.x + r.w / 2, r.y + r.h / 2, r.w - 12, 18);
        } else {
          fit(labelOf(*n.node, s), r.x + r.w / 2, r.y + r.h / 2, r.w - 12, 18);
        }
        break;
      }
      case mc::ui::NodeType::Xy: {
        const float x = norm(indexOf(*n.node, s, 'x'), s), y = norm(indexOf(*n.node, s, 'y'), s);
        d.drawRect(r.x + 6, r.y + 6, r.w - 12, r.h - 12, col(face.look.line));
        d.fillCircle(r.x + 6 + static_cast<int>(x * (r.w - 12)), r.y + r.h - 6 - static_cast<int>(y * (r.h - 12)), 14, acc);
        break;
      }
      case mc::ui::NodeType::Label:
        d.setTextColor(col(tones::QUIET), bg);
        lines(n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2, r.w - 6, 18);
        break;
      default:
        d.setTextDatum(middle_center);
        d.setTextColor(col(tones::QUIET), bg);
        fit(n.node->label.empty() ? n.node->id.c_str() : n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2, r.w - 12, 18);
        break;
    }
  }

  // Play and Record: the key is the transport's light too. Play stopped: a green triangle; playing:
  // lit green, beating with the quarter notes (a tap stops it). Record off: a red dot;
  // armed or recording: lit red (pulsing while it records as it plays).
  void drawTransportKey(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const bool play = n.node->view == "play";
    const uint32_t lit = play ? tones::GO : tones::WARN;
    const int i = indexOf(*n.node, s);
    const bool on = norm(i, s) >= 0.5f;
    const bool pulse = play ? s.beat : (s.playing && s.beat);
    const uint32_t fillRgb = on ? (pulse ? mc::ui::hue::mix(lit, tones::BRIGHT, 50) : lit) : face.look.key;
    const uint16_t fill = col(fillRgb), ink = on ? col(face.look.face) : col(face.look.ink);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, fill);
    // the icon alone, in the middle, when the key is too narrow for its word
    const bool words = r.w >= 110;
    const int iconW = std::min(34, r.h - 24), cx = words ? r.x + 14 + iconW / 2 : r.x + r.w / 2, cy = r.y + r.h / 2;
    const uint16_t icon = on ? col(face.look.face) : col(lit);
    if (play) d.fillTriangle(cx - iconW / 2 + 3, cy - iconW / 2, cx - iconW / 2 + 3, cy + iconW / 2, cx + iconW / 2, cy, icon);
    else d.fillCircle(cx, cy, iconW / 2 - 2, icon);
    if (!words) return;
    d.setTextDatum(middle_left);
    d.setTextColor(ink, fill);
    const char* word = play ? (on ? "Playing" : "Play") : (on ? (s.playing ? "Recording" : "Armed") : "Record");
    fit(word, r.x + 22 + iconW, cy, r.w - 30 - iconW, 18, 12);
  }

  // A control that goes both ways from its middle: one below zero, a pan, or one the face says is
  // (`"view": "bipolar"`: a DJ filter, a relative tone control).
  bool bipolar(const mc::ui::Node& n, int i) const {
    if (i < 0) return false;
    const auto& c = table.at(static_cast<uint16_t>(i));
    return n.view == "bipolar" || (c.type != mc::CtlType::Enum && (c.lo < 0 || endsWith(c.id, "pan")));
  }

  // A spinner: the label above, the value between a minus and a plus, the keys no taller than a
  // finger needs and a little wider than tall.
  // The side a finger at x steps: the minus (-1) and the plus (1) as wide as a finger; the value
  // between them (0) answers only where the spinner has room for three, else each has its half.
  static int spinSide(const mc::ui::Rect& r, int x) {
    const int key = r.w >= 3 * FINGER ? std::max(FINGER, spinKeyW(r) + 6) : (r.w + 1) / 2;
    return x < r.x + key ? -1 : x >= r.x + r.w - key ? 1 : 0;
  }
  static int spinRoom(const mc::ui::Rect& r) { return r.h - 8 - (r.h >= 90 ? 26 : 0); }
  static int spinKeyW(const mc::ui::Rect& r) { return std::min(r.w * 28 / 100, 3 * std::min(spinRoom(r), 96) / 2); }
  void drawSpinner(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const int i = indexOf(*n.node, s);
    const uint32_t tint = tintOf(*n.node);
    char val[24];
    valueText(*n.node, i, s, val, sizeof(val));
    const bool tall = r.h >= 90;
    // the keys drawn a little narrower than the thirds they answer in, so the value has room
    const int room = spinRoom(r), h = std::min(room, 96), top = r.y + r.h - 4 - room + (room - h) / 2;
    const int w3 = spinKeyW(r), mid = r.w - 2 * w3;
    if (tall) {
      d.setTextDatum(top_center);
      d.setTextColor(col(tones::SOFT), col(face.look.key));
      fit(labelOf(*n.node, s), r.x + r.w / 2, r.y + 6, r.w - 12, 18);
    }
    for (int side = -1; side <= 1; side += 2) {
      const bool pressed = target == &n && spin == side;
      const int x = side < 0 ? r.x + 4 : r.x + r.w - w3 + 2;
      const uint16_t fill = pressed ? col(tint) : col(deep(tint, 45));
      d.fillRoundRect(x, top, w3 - 6, h, 6, fill);
      const int cx = x + (w3 - 6) / 2, cy = top + h / 2, arm = std::min(10, (w3 - 6) / 4);
      const uint16_t sign = pressed ? col(face.look.face) : col(face.look.ink);
      d.fillRect(cx - arm, cy - 2, 2 * arm, 4, sign);
      if (side > 0) d.fillRect(cx - 2, cy - arm, 4, 2 * arm, sign);
    }
    d.setTextDatum(middle_center);
    d.setTextColor(col(tint), col(face.look.key));
    if (tall) {
      fit(val, r.x + r.w / 2, top + h / 2, mid - 4, 40, 12);
    } else {
      // short: the value over its label in the middle
      fit(val, r.x + r.w / 2, top + h / 2 - 9, mid - 4, 18, 12);
      d.setTextColor(col(tones::SOFT), col(face.look.key));
      fit(labelOf(*n.node, s), r.x + r.w / 2, top + h / 2 + 12, mid - 4, 12);
    }
  }

  // A slider: its value over its label, a minus and a plus either side (a tap on a half is one step
  // that way), its track along the bottom with a cap where the value is. Dragged, it is magnified.
  void drawSlider(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const int i = indexOf(*n.node, s);
    const uint32_t tint = tintOf(*n.node);
    const uint16_t bg = col(face.look.key);
    char val[24];
    valueText(*n.node, i, s, val, sizeof(val));
    const int cx = r.x + r.w / 2, ty = r.y + r.h - 12, top = ty - 8 - r.y;  // the words' room over the track
    d.setTextDatum(middle_center);
    d.setTextColor(col(tint), bg);
    fit(val, cx, r.y + top / 2 - (top >= 40 ? 7 : 0), r.w - 72, 24, 18);
    if (top >= 40) {
      d.setTextColor(col(tones::SOFT), bg);
      fit(labelOf(*n.node, s), cx, r.y + top - 7, r.w - 16, 12);
    }
    const uint16_t sign = col(tones::QUIET);
    const int sy = r.y + top / 2 - 3;
    d.fillRect(r.x + 10, sy - 1, 14, 3, sign);
    d.fillRect(r.x + r.w - 24, sy - 1, 14, 3, sign);
    d.fillRect(r.x + r.w - 18, sy - 7, 3, 14, sign);
    const int bx = r.x + 10, bw = r.w - 20, to = static_cast<int>(bw * norm(i, s));
    d.fillRoundRect(bx, ty - 3, bw, 6, 3, col(face.look.line));
    if (to > 6) d.fillRoundRect(bx, ty - 3, to, 6, 3, col(tint));
    d.fillRoundRect(bx + std::min(bw - 6, std::max(0, to - 3)), ty - 8, 6, 16, 3, col(face.look.ink));
  }

  // Segments: every option of a short list side by side, the chosen one lit; the label above.
  static mc::ui::Rect segmentsArea(const mc::ui::Rect& r) {
    const bool tall = r.h >= 90;
    if (!tall) return {r.x + 6, r.y + 26, r.w - 12, r.h - 30};
    const int room = r.h - 38, h = std::min(room, 80);  // no taller than a finger needs
    return {r.x + 6, r.y + 32 + (room - h) / 2, r.w - 12, h};
  }
  void drawSegments(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const int i = indexOf(*n.node, s);
    const uint32_t tint = tintOf(*n.node);
    d.setTextDatum(top_left);
    d.setTextColor(col(tones::SOFT), col(face.look.key));
    fit(labelOf(*n.node, s), r.x + 10, r.y + 5, r.w - 20, 18, 12);
    if (i < 0) return;
    const auto& c = table.at(static_cast<uint16_t>(i));
    const int count = static_cast<int>(c.hi - c.lo) + 1, cur = static_cast<int>(std::lround(s.values[i] - c.lo));
    const auto a = segmentsArea(r);
    const int gap = 3;
    d.setTextDatum(middle_center);
    for (int k = 0; k < count; ++k) {
      const int x0 = a.x + k * (a.w + gap) / count, x1 = a.x + (k + 1) * (a.w + gap) / count - gap;
      const bool on = k == cur;
      const uint16_t fill = on ? col(tint) : col(deep(tint, 40));
      d.fillRoundRect(x0, a.y, x1 - x0, a.h, 6, fill);
      d.setTextColor(on ? col(face.look.face) : col(face.look.ink), fill);
      char word[16];
      if (c.type == mc::CtlType::Enum && c.options && k < c.optionCount) std::snprintf(word, sizeof(word), "%s", c.options[k]);
      else std::snprintf(word, sizeof(word), "%d", static_cast<int>(c.lo) + k);
      fit(word, (x0 + x1) / 2, a.y + a.h / 2, x1 - x0 - 2, 18, 12);
    }
  }

  // Words in the middle of a place, on two lines where one is too narrow for them.
  void lines(const char* t, int x, int y, int room, int px) {
    auto& d = gfx();
    d.setTextDatum(middle_center);
    setPx(px);
    const char* gap = std::strchr(t, ' ');
    if (!gap || d.textWidth(t) <= room) return fit(t, x, y, room, px);
    for (const char* g = gap; g; g = std::strchr(g + 1, ' '))  // the space nearest the middle
      if (std::abs((g - t) * 2 - static_cast<int>(std::strlen(t))) < std::abs((gap - t) * 2 - static_cast<int>(std::strlen(t)))) gap = g;
    if (px > 12 && (d.textWidth(std::string(t, gap).c_str()) > room || d.textWidth(gap + 1) > room)) setPx(px = 12);  // both in one size
    fit(std::string(t, gap).c_str(), x, y - px / 2 - 2, room, px);
    fit(gap + 1, x, y + px / 2 + 2, room, px);
  }
  // A spinner on its end: up for more above, down for less below, the value between them.
  void drawUpright(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const uint32_t tint = tintOf(*n.node);
    char val[24];
    valueText(*n.node, indexOf(*n.node, s), s, val, sizeof(val));
    const int h = std::min(44, r.h * 3 / 10), cx = r.x + r.w / 2;
    for (int side = -1; side <= 1; side += 2) {
      const bool pressed = target == &n && spin == side;
      const int y = side > 0 ? r.y + 4 : r.y + r.h - 4 - h, cy = y + h / 2;
      d.fillRoundRect(r.x + 4, y, r.w - 8, h, 6, pressed ? col(tint) : col(deep(tint, 45)));
      d.fillTriangle(cx - 11, cy + 6 * side, cx + 11, cy + 6 * side, cx, cy - 7 * side, pressed ? col(face.look.face) : col(face.look.ink));
    }
    d.setTextColor(col(mc::color::mix(tint, face.look.ink, 0.35f)), col(face.look.key));
    lines(val, cx, r.y + r.h / 2, r.w - 6, std::strlen(val) > 2 ? 18 : 24);
  }
  // A few values, one shown: a tap is the next.
  void drawCycle(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    char val[24];
    valueText(*n.node, indexOf(*n.node, s), s, val, sizeof(val));
    d.setTextDatum(middle_center);
    d.setTextColor(col(tintOf(*n.node)), col(face.look.key));
    fit(val, r.x + r.w / 2, r.y + r.h / 2 - 9, r.w - 8, 18, 12);
    d.setTextColor(col(tones::SOFT), col(face.look.key));
    fit(n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2 + 14, r.w - 8, 12);
  }
  // The active track alone, the one before and the one after it either side.
  void drawTrackOne(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const auto& t = s.tracks[s.track];
    const uint16_t bg = col(face.look.key);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
    const uint32_t tint = tones::route(t.route);
    for (int side = -1; side <= 1; side += 2) {
      const int cx = side < 0 ? r.x + 16 : r.x + r.w - 16, cy = r.y + r.h / 2;
      d.fillTriangle(cx + 7 * side, cy, cx - 6 * side, cy - 10, cx - 6 * side, cy + 10, col(target == &n && pressCell == (side > 0) ? tint : tones::QUIET));
    }
    char buf[24];
    std::snprintf(buf, sizeof(buf), "T%u", s.track + 1u);
    d.setTextDatum(middle_center);
    d.setTextColor(col(tint), bg);
    fit(buf, r.x + r.w / 2, r.y + r.h / 2 - 11, r.w - 60, 24, 18);
    d.setTextColor(col(face.look.ink), bg);
    fit(t.label, r.x + r.w / 2, r.y + r.h / 2 + 15, r.w - 60, 18, 12);
  }

  // The touch surface's presets, a key each on the ground it plays on: the chosen one framed, with a dot
  // once its settings were changed. A tap recalls one, held it is written over.
  static int presetAt(const mc::ui::Rect& r, int x) {
    const int n = mc::brain::TOUCH_PRESET_COUNT;
    return std::max(0, std::min(n - 1, (x - r.x) * n / std::max(1, r.w)));
  }
  void drawPresets(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const int count = mc::brain::TOUCH_PRESET_COUNT, cur = static_cast<int>(valueOf(mc::brain::N_TOUCH_PRESET, s)) - 1;
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    auto m = touchMap(s);
    d.setTextDatum(middle_center);
    for (int k = 0; k < count; ++k) {
      const int x0 = r.x + k * (r.w + GAP) / count, w = r.x + (k + 1) * (r.w + GAP) / count - GAP - x0;
      const bool on = k == cur, down = target == &n && pressCell == k;
      m.x = static_cast<mc::brain::TouchAxis>(s.pad.ways[k][0]), m.y = static_cast<mc::brain::TouchAxis>(s.pad.ways[k][1]);
      const uint32_t tints[2] = {axisTint(m.x), axisTint(m.y)};
      constexpr int COLS = 8, ROWS = 4;
      for (int j = 0; j < ROWS; ++j)
        for (int i = 0; i < COLS; ++i) {
          const int ax = x0 + w * i / COLS, bx = x0 + w * (i + 1) / COLS, ay = r.y + r.h * j / ROWS, by = r.y + r.h * (j + 1) / ROWS;
          const uint32_t c = groundAt(m, tints, (i + 0.5f) / COLS, 1 - (j + 0.5f) / ROWS, 0, s);
          d.fillRect(ax, ay, bx - ax, by - ay, col(on || down ? c : mc::color::mix(c, face.look.face, 0.35f)));
        }
      if (on)
        for (int e = 0; e < 3; ++e) d.drawRect(x0 + e, r.y + e, w - 2 * e, r.h - 2 * e, col(face.look.ink));
      if (on && s.pad.changed) d.fillCircle(x0 + w - 12, r.y + 12, 4, col(tones::WARN));
      const uint16_t ink = on ? col(face.look.ink) : col(mc::color::grey(0.8f));
      d.setTextColor(ink, ink);
      fit(s.pad.presets[k], x0 + w / 2, r.y + r.h / 2, w - 10, 18, 12);
    }
  }

  // ---- curves: a shape drawn from its controls (each binding's role), moved by its handles. A
  // handle moves one role across (time, frequency) and maybe another up (level, resonance).

  struct Handle {
    const char* across;  // the role it moves across, or nullptr
    const char* up;      // the role it moves up, or nullptr
    int x, y;
    int from, span;      // the stretch of x it moves `across` over
  };
  struct CurveShape {
    mc::ui::Rect plot;
    Handle handles[3];
    int count = 0;
  };

  int indexOfRole(const mc::ui::Node& n, const FaceState& s, const char* role) const {
    for (const auto& b : n.bind)
      if (b.role == role) return table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + (b.follow ? s.track * TRACK_STRIDE : 0)));
    return -1;
  }
  float roleNorm(const mc::ui::Node& n, const FaceState& s, const char* role, float none = 0.5f) const {
    const int i = indexOfRole(n, s, role);
    return i < 0 ? none : norm(i, s);
  }
  static mc::ui::Rect plotOf(const mc::ui::Rect& r) { return {r.x + 14, r.y + 42, r.w - 28, r.h - 56}; }

  // The vibrato's period in pixels at rate `rate` (0 to 1): from half the plot to a twelfth.
  static float vibPeriod(const mc::ui::Rect& p, float rate) { return p.w * (0.5f - rate * 0.42f); }

  CurveShape shapeOf(const PlacedNode& pn, const FaceState& s) const {
    const mc::ui::Node& n = *pn.node;
    CurveShape c;
    const auto p = plotOf(pn.r);
    c.plot = p;
    const int bottom = p.y + p.h;
    if (n.view == "lowpass") {
      const float cut = roleNorm(n, s, "cutoff"), res = roleNorm(n, s, "resonance", 0);
      c.handles[c.count++] = {"cutoff", "resonance", p.x + static_cast<int>(cut * p.w), bottom - static_cast<int>(res * p.h), p.x, p.w};
    } else if (n.view == "envelope") {
      // each point slides along its own third: the attack's peak, the decay's end (and the sustain
      // up and down, when there is one), the release's end after the key is let go at two thirds
      const int q = p.w / 3;
      const float sus = roleNorm(n, s, "sustain", 0.55f);
      const int a = p.x + static_cast<int>(roleNorm(n, s, "attack") * q);
      const int dEnd = p.x + q + static_cast<int>(roleNorm(n, s, "decay") * q);
      const int rEnd = p.x + 2 * q + static_cast<int>(roleNorm(n, s, "release") * q);
      c.handles[c.count++] = {"attack", nullptr, a, p.y, p.x, q};
      c.handles[c.count++] = {"decay", indexOfRole(n, s, "sustain") >= 0 ? "sustain" : nullptr, dEnd, bottom - static_cast<int>(sus * p.h), p.x + q, q};
      c.handles[c.count++] = {"release", nullptr, rEnd, bottom, p.x + 2 * q, q};
    } else if (n.view == "vibrato") {
      const int mid = p.y + p.h / 2;
      const int dx = p.x + static_cast<int>(roleNorm(n, s, "delay") * p.w * 0.45f);
      const float period = vibPeriod(p, roleNorm(n, s, "rate"));
      const int amp = static_cast<int>(roleNorm(n, s, "depth") * p.h * 0.48f);
      c.handles[c.count++] = {"delay", nullptr, dx, mid, p.x, static_cast<int>(p.w * 0.45f)};
      c.handles[c.count++] = {"rate", "depth", dx + static_cast<int>(period * 1.25f), mid - amp, dx, 0};
    }
    return c;
  }

  // The curve's height (from the plot's top, in pixels) at column x.
  int curveAt(const mc::ui::Node& n, const FaceState& s, const CurveShape& c, int x) const {
    const auto& p = c.plot;
    float y = 0;
    if (n.view == "lowpass") {
      const float q = 0.7f + roleNorm(n, s, "resonance", 0) * 7.0f;
      const float db = mc::ui::curve::lowpassDb((x - c.handles[0].x) * 7.0f / p.w, q);
      y = (18.0f - db) / 60.0f * p.h;  // +18 dB at the top, -42 dB at the bottom
    } else if (n.view == "envelope") {
      mc::ui::curve::Envelope e;
      e.attack = static_cast<float>(c.handles[0].x - p.x);
      e.decay = static_cast<float>(c.handles[1].x - c.handles[0].x);
      e.sustain = 1.0f - static_cast<float>(c.handles[1].y - p.y) / p.h;
      e.gate = static_cast<float>(2 * (p.w / 3));
      e.release = static_cast<float>(c.handles[2].x - (p.x + 2 * (p.w / 3)));
      y = (1.0f - e.at(static_cast<float>(x - p.x))) * p.h;
    } else if (n.view == "vibrato") {
      const float period = vibPeriod(p, roleNorm(n, s, "rate"));
      const float amp = roleNorm(n, s, "depth") * p.h * 0.48f;
      y = p.h / 2.0f - amp * mc::ui::curve::vibrato(static_cast<float>(x - c.handles[0].x), 0, 1.0f / period, period);
    }
    return std::max(0, std::min(p.h, static_cast<int>(y)));
  }

  void drawCurve(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const uint32_t tint = tintOf(*n.node);
    const uint16_t bg = col(face.look.key);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, bg);
    const auto c = shapeOf(n, s);
    const auto& p = c.plot;
    // its name, and its controls' values beside it
    d.setTextDatum(top_left);
    d.setTextColor(col(face.look.ink), bg);
    d.setFont(&fonts::DejaVu18);
    const int lw = std::min<int>(d.textWidth(labelOf(*n.node, s)), r.w / 3);
    fit(labelOf(*n.node, s), r.x + 12, r.y + 8, r.w / 3, 18);
    char line[64] = "", one[24];
    for (const auto& b : n.node->bind) {
      const int i = table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + (b.follow ? s.track * TRACK_STRIDE : 0)));
      if (i < 0) continue;
      valueText(*n.node, i, s, one, sizeof(one));
      const size_t len = std::strlen(line);
      std::string role = b.role;
      if (!role.empty()) role[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(role[0])));
      std::snprintf(line + len, sizeof(line) - len, "%s%s %s", len ? "   " : "", role.c_str(), one);
    }
    d.setTextDatum(top_right);
    d.setTextColor(col(tint), bg);
    fit(line, r.x + r.w - 12, r.y + 10, r.w - lw - 40, 18, 12);
    // the grid, the area under the curve, the curve
    const uint16_t grid = col(mc::ui::hue::mix(face.look.key, face.look.line, 140));
    const int cols = n.node->view == "envelope" ? 3 : 4;  // the envelope's thirds, each a point's
    for (int k = 1; k < cols; ++k) d.fillRect(p.x + k * (p.w / cols), p.y, 1, p.h, grid);
    for (int k = 1; k < 4; ++k) d.fillRect(p.x, p.y + k * p.h / 4, p.w, 1, grid);
    const uint16_t under = col(deep(tint, 70)), stroke = col(tint);
    constexpr int STEP = 3;
    int px = p.x, py = p.y + curveAt(*n.node, s, c, p.x);
    if (n.node->view == "vibrato") {
      d.fillRect(p.x, p.y + p.h / 2, p.w, 1, col(face.look.line));
    }
    for (int x = p.x; x < p.x + p.w; x += STEP) {
      const int y = p.y + curveAt(*n.node, s, c, x);
      if (n.node->view == "vibrato") d.fillRect(x, std::min(y, p.y + p.h / 2), STEP, std::abs(y - (p.y + p.h / 2)) + 1, under);
      else if (y < p.y + p.h) d.fillRect(x, y, STEP, p.y + p.h - y, under);
      if (x > p.x) d.drawWideLine(px, py, x, y, 1.5f, stroke);
      px = x, py = y;
    }
    // the handle held: the ways it slides drawn through it (its stretch across, its height), and its
    // values over it, large
    if (target == &n && curveHandle >= 0 && curveHandle < c.count) {
      const auto& hd = c.handles[curveHandle];
      const uint16_t guide = col(face.look.ink);
      int from = 0, to = 0, top = 0, foot = 0;
      if (guideOf(*n.node, c, curveHandle, from, to, top, foot)) {
        if (to > from) {
          d.fillRect(from, hd.y - 1, to - from, 3, guide);
          d.fillRect(from, hd.y - 9, 3, 19, guide);
          d.fillRect(to - 3, hd.y - 9, 3, 19, guide);
        }
        if (foot > top) {
          d.fillRect(hd.x - 1, top, 3, foot - top, guide);
          d.fillRect(hd.x - 9, top, 19, 3, guide);
          d.fillRect(hd.x - 9, foot - 3, 19, 3, guide);
        }
      }
      char said[48] = "", one[16];
      for (const char* role : {hd.across, hd.up}) {
        if (!role) continue;
        const int i = indexOfRole(*n.node, s, role);
        if (i < 0) continue;
        valueText(*n.node, i, s, one, sizeof(one));
        std::string name = role;
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        const size_t len = std::strlen(said);
        std::snprintf(said + len, sizeof(said) - len, "%s%s %s", len ? "  " : "", name.c_str(), one);
      }
      d.setFont(&fonts::DejaVu24);
      const int tw = std::min<int>(d.textWidth(said) + 24, p.w), th = 36;
      const int bx = std::max(p.x, std::min(hd.x - tw / 2, p.x + p.w - tw));
      int byTop = hd.y - 30 - th >= r.y + 4 ? hd.y - 30 - th : hd.y + 30;
      byTop = std::max(r.y + 4, std::min(byTop, r.y + r.h - th - 4));  // inside the curve's own key
      d.fillRoundRect(bx, byTop, tw, th, 10, col(tones::WELL));
      d.drawRoundRect(bx, byTop, tw, th, 10, stroke);
      d.setTextDatum(middle_center);
      d.setTextColor(col(face.look.ink), col(tones::WELL));
      fit(said, bx + tw / 2, byTop + th / 2, tw - 12, 24, 18);
    }
    // the handles, the one held larger
    for (int h = 0; h < c.count; ++h) {
      const auto& hd = c.handles[h];
      const bool on = target == &n && curveHandle == h;
      d.fillCircle(hd.x, hd.y, on ? 15 : 11, col(face.look.ink));
      d.fillCircle(hd.x, hd.y, on ? 11 : 7, on ? stroke : col(deep(tint, 160)));
    }
  }

  // Where a handle slides: across from `from` to `to` (at its height), up from `top` to `foot` (where
  // it is across); false for neither.
  bool guideOf(const mc::ui::Node& n, const CurveShape& c, int h, int& from, int& to, int& top, int& foot) const {
    const auto& hd = c.handles[h];
    const auto& p = c.plot;
    from = to = top = foot = 0;
    if (hd.across) {
      if (n.view == "vibrato" && std::strcmp(hd.across, "rate") == 0) {
        // the crest's place for the slowest rate to the fastest
        from = hd.from + static_cast<int>(vibPeriod(p, 1) * 1.25f);
        to = hd.from + static_cast<int>(vibPeriod(p, 0) * 1.25f);
      } else {
        from = hd.from;
        to = hd.from + hd.span;
      }
    }
    if (hd.up) {
      if (n.view == "vibrato") {
        top = p.y + p.h / 2 - static_cast<int>(p.h * 0.48f);
        foot = p.y + p.h / 2;
      } else {
        top = p.y;
        foot = p.y + p.h;
      }
    }
    return to > from || foot > top;
  }

  int nearestHandle(const PlacedNode& n, const FaceState& s, int x, int y) const {
    const auto c = shapeOf(n, s);
    int best = -1, bestD = 1 << 30;
    for (int h = 0; h < c.count; ++h) {
      const int dx = c.handles[h].x - x, dy = c.handles[h].y - y, dd = dx * dx + dy * dy;
      if (dd < bestD) bestD = dd, best = h;
    }
    return best;
  }

  // The held handle where the finger is: its roles' values, sent no more often than DRAG_MS.
  void dragCurve(PlacedNode& n, int x, int y, const FaceState& s) {
    const auto c = shapeOf(n, s);
    if (curveHandle < 0 || curveHandle >= c.count) return;
    const auto& h = c.handles[curveHandle];
    const auto& p = c.plot;
    auto to = [&](const char* role, float f) {
      const int i = indexOfRole(*n.node, s, role);
      if (i < 0) return;
      const auto& ctl = table.at(static_cast<uint16_t>(i));
      f = std::min(1.0f, std::max(0.0f, f));
      const float v = std::round(ctl.lo + f * (ctl.hi - ctl.lo));
      for (auto& w : curveWant)
        if (w.index == i || w.index < 0) {
          w = {i, v};
          return;
        }
    };
    if (h.across) {
      if (n.node->view == "vibrato" && std::strcmp(h.across, "rate") == 0) {
        // the first crest a quarter period past the delay... drawn at 1.25 periods: rate from it
        const float period = std::max(1.0f, (x - h.from) / 1.25f);
        to("rate", (0.5f - period / p.w) / 0.42f);
      } else {
        to(h.across, static_cast<float>(x - h.from) / std::max(1, h.span));
      }
    }
    if (h.up) {
      if (n.node->view == "vibrato") to(h.up, static_cast<float>(p.y + p.h / 2 - y) / (p.h * 0.48f));
      else to(h.up, static_cast<float>(p.y + p.h - y) / std::max(1, p.h));
    }
    curveOwed = true;
    if (millis() - curveSentMs >= DRAG_MS) sendCurve(false);
  }
  void sendCurve(bool last) {
    for (auto& w : curveWant) {
      if (w.index >= 0) set(w.index, w.value);
      w = {-1, 0};
    }
    curveOwed = false;
    curveSentMs = millis();
    if (last) curveHandle = -1;
  }

  static mc::ui::Rect faderTrack(const mc::ui::Rect& r) {
    const int w = std::min(28, r.w / 3);
    return {r.x + (r.w - w) / 2, r.y + 34, w, r.h - 34 - 32};
  }

  static mc::ui::Rect trackKey(const mc::ui::Rect& r, int t) {
    const int w = (r.w - 7 * 6) / 8;
    return {r.x + t * (w + 6), r.y, w, r.h};
  }
  // A key per track: its name, its sound, its volume along the bottom in its route's colour, lit while its notes
  // sound (a flash of its route's colour, the active one a bar that fills), the active one in the
  // accent; muted ones dimmed and outlined with an M, solo ones an S; whether its steps play (a
  // grid) and its Euclidean lanes (a ring) in its top left; the one under a finger outlined.
  void drawTracks(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    const int w = (r.w - 7 * 6) / 8;
    for (int t = 0; t < 8; ++t) {
      const auto& tv = s.tracks[t];
      const int x = r.x + t * (w + 6);
      const bool on = t == s.track;
      const uint32_t route = tones::route(tv.route);
      const uint32_t base = on ? accent() : face.look.key;
      const bool sounding = tv.activity > 16;
      const uint16_t fill = sounding && !on ? col(blend(face.look.key, route, tv.activity)) : col(base);
      d.fillRoundRect(x, r.y, w, r.h, 8, fill);
      const uint16_t ink = on ? col(face.look.face) : tv.muted ? col(tones::QUIET) : col(face.look.ink);
      d.setTextColor(ink, fill);
      d.setTextDatum(top_center);
      fit(tv.label, x + w / 2, r.y + 8, w - 64, 18);
      if (r.h >= 70) {
        d.setTextDatum(middle_center);
        fit(tv.patch, x + w / 2, r.y + r.h / 2 + 6, w - 12, 18, 12);
      }
      // its volume along the bottom in its route's colour; the active one's fills while its notes sound
      d.fillRoundRect(x + 6, r.y + r.h - 10, w - 12, 5, 2, col(on ? mc::ui::hue::mix(base, face.look.face, 90) : tones::DIM));
      if (const int vw = static_cast<int>((w - 12) * norm(volumeOf(t), s)); vw > 3) d.fillRoundRect(x + 6, r.y + r.h - 10, vw, 5, 2, col(route));
      if (on && sounding) d.fillRoundRect(x + 6, r.y + r.h - 14, (w - 12) * std::min<int>(tv.activity, 127) / 127, 9, 3, col(tones::BRIGHT));
      // what plays on it: steps (a small grid), Euclidean lanes (a ring)
      const uint16_t mark = on ? col(face.look.face) : col(face.look.ink);
      int mx = x + 8;
      if (tv.hasSteps) {
        for (int k = 0; k < 4; ++k) d.fillRect(mx + (k % 2) * 6, r.y + 9 + (k / 2) * 6, 4, 4, mark);
        mx += 16;
      }
      if (tv.hasLanes) d.fillArc(mx + 5, r.y + 14, 6, 3, 0, 360, mark);
      // muted: outlined, an M; solo: an S
      d.setFont(&fonts::DejaVu12);
      d.setTextDatum(middle_center);
      if (tv.muted) {
        d.drawRoundRect(x, r.y, w, r.h, 8, col(tones::WARN));
        d.drawRoundRect(x + 1, r.y + 1, w - 2, r.h - 2, 7, col(tones::WARN));
        d.fillRoundRect(x + w - 22, r.y + 6, 16, 16, 4, col(tones::WARN));
        d.setTextColor(col(face.look.face), col(tones::WARN));
        d.drawString("M", x + w - 14, r.y + 14);
      }
      if (tv.solo) {
        const int sx = x + w - (tv.muted ? 42 : 22);
        d.fillRoundRect(sx, r.y + 6, 16, 16, 4, col(tones::SOLO));
        d.setTextColor(col(face.look.face), col(tones::SOLO));
        d.drawString("S", sx + 8, r.y + 14);
      }
      if (target == &n && pressCell == t) d.drawRoundRect(x, r.y, w, r.h, 8, col(face.look.ink));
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

  // The active track's steps, sixteen to a row: on in its route's colour (a drum track's chosen lane
  // in that lane's, its other notes dimmed), with locks marked, ties joined, the playhead lit and the
  // step chosen for editing outlined.
  static void stepGrid(const mc::ui::Rect& r, uint8_t length, int& w, int& h, int& rows) {
    rows = length > 16 ? 2 : 1;
    w = (r.w - 15 * 6) / 16;
    h = (r.h - (rows - 1) * 8) / rows;
  }
  // The step under (x, y): a column of the piano roll, a key of the grid; -1 for none.
  static int stepAt(const mc::ui::Rect& r, const FaceState& s, int x, int y) {
    if (!s.drums) {
      for (int i = 0; i < s.length && i < 32; ++i) {
        const auto c = rollColumn(r, s, i);
        const int half = rollGap(s) / 2;
        if (x >= c.x - half && x < c.x + c.w + rollGap(s) - half) return i;
      }
      return -1;
    }
    return gridStepAt(r, s.length, x, y);
  }
  static mc::ui::Rect gridStep(const mc::ui::Rect& r, uint8_t length, int i) {
    int w, h, rows;
    stepGrid(r, length, w, h, rows);
    return {r.x + (i % 16) * (w + 6), r.y + (i / 16) * (h + 8), w, h};
  }
  static int gridStepAt(const mc::ui::Rect& r, uint8_t length, int x, int y) {
    return cellOf(std::min<int>(32, length), [&](int k) { return gridStep(r, length, k); }, x, y);
  }

  // ---- a melodic track's steps as a piano roll: a column a step, a row a semitone (the pattern's
  // notes and an octave at least, the lowest at the bottom), each note a bar in its own colour as
  // long as its gate (across the steps it is tied over); a key a row on the left in its pitch's
  // colour. A step that is off keeps its notes, grey. The playhead's column lit, the step held or chosen outlined, locks marked.

  static constexpr int ROLL_KEYS = 44;  // the keys on the left
  static int rollGap(const FaceState& s) { return s.length > 16 ? 3 : 6; }
  static mc::ui::Rect rollColumn(const mc::ui::Rect& r, const FaceState& s, int i) {
    const int n = std::max<int>(1, std::min<int>(32, s.length)), gap = rollGap(s), x0 = r.x + ROLL_KEYS + 6;
    const float w = static_cast<float>(r.x + r.w - x0 + gap) / n;
    const int x = x0 + static_cast<int>(i * w);
    return {x, r.y, static_cast<int>((i + 1) * w) - static_cast<int>(i * w) - gap, r.h};
  }
  // The notes the roll shows, lowest and highest: the pattern's, at least an octave round its middle.
  static void rollRange(const FaceState& s, int& lo, int& hi) {
    lo = 128, hi = -1;
    for (int i = 0; i < s.length && i < 32; ++i) {
      const auto& v = s.stepViews[i];
      for (uint8_t k = 0; k < v.chord; ++k) lo = std::min<int>(lo, v.chordNotes[k]), hi = std::max<int>(hi, v.chordNotes[k]);
    }
    if (hi < 0) lo = 60, hi = 71;  // nothing yet: middle C's octave
    while (hi - lo < 11) {
      if (lo > 0) --lo;
      if (hi - lo < 11 && hi < 127) ++hi;
    }
  }
  void drawRoll(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    int lo, hi;
    rollRange(s, lo, hi);
    const int rowsN = hi - lo + 1;
    const float rh = static_cast<float>(r.h) / rowsN;
    auto rowY = [&](int n) { return r.y + static_cast<int>((hi - n) * rh); };
    auto rowH = [&](int n) { return std::max(2, r.y + static_cast<int>((hi - n + 1) * rh) - rowY(n) - (rh >= 6 ? 1 : 0)); };
    // the keys: each row's pitch, a C named
    for (int n = lo; n <= hi; ++n) {
      const bool black = isBlack(n);
      const int y = rowY(n), h = rowH(n);
      d.fillRect(r.x + 26, y, ROLL_KEYS - 26, h, col(black ? mc::ui::theme::sunk(mc::ui::theme::noteHint(n), 0.45f) : mc::ui::theme::noteHint(n)));
      if (n % 12 == 0 && rh >= 5) {
        char nb[8];
        noteName(n, nb, sizeof(nb));
        d.setFont(&fonts::DejaVu12);
        d.setTextDatum(middle_left);
        d.setTextColor(col(tones::QUIET), col(face.look.face));
        d.drawString(nb, r.x, y + h / 2);
      }
    }
    const uint16_t keyBg = col(face.look.key), cLine = col(tones::LINE);
    const int playing = s.playing ? s.curStep : -1;
    for (int i = 0; i < s.length && i < 32; ++i) {
      const auto c = rollColumn(r, s, i);
      const bool here = i == playing;
      d.fillRoundRect(c.x, c.y, c.w, c.h, 4, here ? col(mc::ui::theme::sunk(tones::BRIGHT, 0.72f)) : keyBg);
      // an octave's C a faint line across, so the rows can be read
      for (int n = lo; n <= hi; ++n)
        if (n % 12 == 0 && n != lo) d.fillRect(c.x, rowY(n) + rowH(n), c.w, 1, cLine);
      if (i % 4 == 0) d.fillRect(c.x + 3, c.y + c.h - 3, c.w - 6, 2, col(tones::QUIET));
    }
    // the notes of the steps that are off, grey, under those that play
    for (int i = 0; i < s.length && i < 32; ++i) {
      const auto& v = s.stepViews[i];
      if (v.flags & StepView::ACTIVE) continue;
      const auto c = rollColumn(r, s, i);
      const int w = std::max(6, c.w * std::min<int>(std::max<int>(v.gate, 12), 100) / 100) - 2;
      for (uint8_t k = 0; k < v.chord; ++k)
        d.fillRoundRect(c.x + 1, rowY(v.chordNotes[k]), w, rowH(v.chordNotes[k]), rowH(v.chordNotes[k]) >= 6 ? 3 : 1, col(tones::DIM));
    }
    // the notes, over the columns: as long as the gate, across a tie's steps
    for (int i = 0; i < s.length && i < 32; ++i) {
      const auto& v = s.stepViews[i];
      if (!(v.flags & StepView::ACTIVE)) continue;
      const auto c = rollColumn(r, s, i);
      int x1;
      if (v.tie > 1) {
        const auto e = rollColumn(r, s, std::min<int>(s.length, i + v.tie) - 1);
        x1 = e.x + e.w;
      } else {
        x1 = c.x + std::max(6, c.w * std::min<int>(std::max<int>(v.gate, 12), 100) / 100);
      }
      const bool sounding = playing >= 0 && (playing == i || (playing > i && playing < i + v.tie));
      for (uint8_t k = 0; k < v.chord; ++k) {
        const int n = v.chordNotes[k];
        if (n < lo || n > hi) continue;
        uint32_t nc = mc::ui::theme::note(n);
        if (sounding) nc = mc::color::mix(nc, tones::BRIGHT, 0.35f);
        // velocity: a softer note a little sunk
        nc = mc::ui::theme::sunk(nc, (127 - v.vel) / 127.0f * 0.45f);
        const int y = rowY(n), h = rowH(n);
        d.fillRoundRect(c.x + 1, y, x1 - c.x - 2, h, h >= 6 ? 3 : 1, col(nc));
      }
      if (v.flags & StepView::LOCKS) d.fillCircle(c.x + c.w - 6, c.y + 6, 4, col(tones::LOCK));
    }
    // the step held or chosen
    if (s.step < 32 && s.step < s.length) {
      const auto c = rollColumn(r, s, s.step);
      const uint16_t o = col(s.stepHeld ? tones::BRIGHT : accent());
      d.drawRoundRect(c.x, c.y, c.w, c.h, 4, o);
      d.drawRoundRect(c.x + 1, c.y + 1, c.w - 2, c.h - 2, 3, o);
    }
  }

  void drawSteps(const mc::ui::Rect& r, const FaceState& s) {
    if (!s.drums) return drawRoll(r, s);
    auto& d = gfx();
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    int w, h, rows;
    stepGrid(r, s.length, w, h, rows);
    const uint32_t accRgb = s.drums ? drumColour(s.drumLane) : tones::route(s.tracks[s.track].route);
    const uint16_t acc = col(accRgb), ink = col(face.look.face);
    for (int i = 0; i < s.length && i < 32; ++i) {
      const int x = r.x + (i % 16) * (w + 6), y = r.y + (i / 16) * (h + 8);
      const auto& v = s.stepViews[i];
      const bool on = s.drums ? (v.flags & StepView::LANE) : (v.flags & StepView::ACTIVE), here = s.playing && i == s.curStep;
      const bool tail = !s.drums && !on && (v.flags & StepView::TIE);
      uint16_t fill = on ? acc : col(face.look.key);
      if (!on && s.drums && (v.flags & StepView::ACTIVE)) fill = col(tones::LINE);  // other lanes play here
      if (tail) fill = col(deep(accRgb, 110));                                     // held over from a tie
      if (here) fill = on || tail ? col(tones::BRIGHT) : col(tones::QUIET);
      d.fillRoundRect(x, y, w, h, 6, fill);
      // off, but keeping the chosen lane's drum: a grey bar where its velocity would stand
      if (s.drums && !(v.flags & StepView::ACTIVE) && v.sounds(mc::gm::DRUM_PAD_NOTES[s.drumLane & 15]))
        d.fillRoundRect(x + 6, y + 8, w - 12, h - 20, 4, col(here ? tones::LINE : tones::DIM));
      // a tie: a band through the middle, from the step that holds it across the rests it holds over
      const int by = y + h / 2 - 4;
      const uint16_t band = here ? col(tones::LINE) : col(tones::WHITE_KEY);
      if (tail) {
        const bool more = i + 1 < s.length && (i + 1) % 16 && (s.stepViews[i + 1].flags & StepView::TIE);
        const int x0 = i % 16 ? x - 6 : x, x1 = more ? x + w : x + w / 2;
        d.fillRect(x0, by, x1 - x0, 8, band);
      } else if (on && !s.drums && v.tie > 1) {
        d.fillRect(x + w / 2, by, w - w / 2, 8, band);
      }
      if (on && !here) {
        // velocity as the height of a bar, the gate as a line along the bottom (to the edge: legato)
        d.fillRect(x + 4, y + h - 8 - (h - 16) * v.vel / 127, 4, (h - 16) * v.vel / 127, ink);
        if (!s.drums && v.tie <= 1) d.fillRect(x + 10, y + h - 12, (w - 14) * std::min<int>(v.gate, 100) / 100, 3, ink);
      }
      if (v.flags & StepView::LOCKS) d.fillCircle(x + w - 9, y + 9, 5, col(tones::LOCK));
      if (i % 4 == 0) d.fillRect(x + 4, y + h - 6, w - 8, 3, here || on ? ink : col(face.look.ink));
      // a melodic step's note: its name along the top (and how many more it plays)
      if (on && !s.drums && v.note != 0xFF && h >= 40) {
        char nb[12];
        noteName(v.note, nb, sizeof(nb));
        d.setTextDatum(top_center);
        d.setTextColor(ink, fill);
        fit(nb, x + w / 2, y + 8, w - 16, 18, 12);
        if (v.notes > 1 && h >= 70) {
          std::snprintf(nb, sizeof(nb), "+%u", v.notes - 1u);
          fit(nb, x + w / 2, y + 30, w - 16, 12, 12);
        }
      }
      if (i == s.step) {
        d.drawRoundRect(x, y, w, h, 6, col(tones::BRIGHT));
        d.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 5, col(tones::BRIGHT));
      }
    }
  }

  // The GM drum lanes' colours by kind, as the Launchkey's pads shade them (ux::drumLaneColor).
  static uint32_t drumColour(uint8_t lane) {
    const auto c = mc::brain::ux::drumLaneColor(lane & 15);
    return static_cast<uint32_t>(std::min(255, c.r * 2)) << 16 | static_cast<uint32_t>(std::min(255, c.g * 2)) << 8 | std::min(255, c.b * 2);
  }

  // Lanes as a strip of keys, sixteen drums across (as wide as the sixteen steps under or over them)
  // or a melodic track's eight Euclidean lanes; the chosen one lit. Drums start at the kick, as the
  // Launchkey's pads do from their bottom row up. A melodic track has no drum lanes: a word on how its steps are edited
  // instead.
  static mc::ui::Rect laneCell(const mc::ui::Rect& r, int count, int lane) {
    const int w = (r.w - (count - 1) * 6) / count, at = count == 16 ? (lane + 8) & 15 : lane;
    return {r.x + at * (w + 6), r.y, w, r.h};
  }
  void drawDrums(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    const uint16_t bg = col(face.look.face);
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    d.setFont(&fonts::DejaVu18);
    if (!s.drums) {
      d.setTextDatum(middle_left);
      d.setTextColor(col(tones::QUIET), bg);
      if (s.step == 0xFF) {
        d.drawString("Tap a step to switch it on or off. Hold a step and play keys (here or on the controller):", r.x + 8, r.y + r.h / 2 - 14);
        d.drawString("each toggles its note in the step. Hold one and let go for its details.", r.x + 8, r.y + r.h / 2 + 14);
      } else {
        d.setTextColor(col(accent()), bg);
        d.drawString(s.stepNote, r.x + 8, r.y + r.h / 2 - 14);
        d.setTextColor(col(tones::QUIET), bg);
        d.drawString("Keys played now toggle its notes; let go, they play again.", r.x + 8, r.y + r.h / 2 + 14);
      }
      return;
    }
    d.setTextDatum(middle_center);
    for (int l = 0; l < 16; ++l) {
      const auto c = laneCell(r, 16, l);
      const bool on = l == s.drumLane;
      const uint16_t lc = col(drumColour(static_cast<uint8_t>(l)));
      d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? lc : col(face.look.key));
      if (!on) d.fillRect(c.x + 6, c.y + c.h - 7, c.w - 12, 3, lc);
      d.setTextColor(on ? bg : col(face.look.ink), on ? lc : col(face.look.key));
      fit(mc::gm::DRUM_PAD_NAMES[l], c.x + c.w / 2, c.y + c.h / 2 - 2, c.w - 6, 18, 12);
    }
  }

  // ---- the Euclidean lanes: a strip of them on top (each lane's name and its pulses over its length;
  // a tap chooses it, a hold mutes it, as a track's key), the chosen lane's steps below it, sixteen to
  // a row as the Steps page's (its hits, the ones flipped by hand marked, the playhead)

  static int lanesShown(const FaceState& s) { return std::max<int>(1, std::min<int>(16, s.laneCount)); }
  static mc::ui::Rect laneStrip(const mc::ui::Rect& r) { return {r.x, r.y, r.w, (r.h - 2 * 8) / 3}; }
  static mc::ui::Rect laneSteps(const mc::ui::Rect& r) {
    const int top = laneStrip(r).h + 8;
    return {r.x, r.y + top, r.w, r.h - top};
  }
  void drawEuclid(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    const uint16_t bg = col(face.look.face), key = col(face.look.key), ink = col(face.look.ink);
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    char buf[24];
    const int count = lanesShown(s);
    d.setTextDatum(middle_center);
    for (int l = 0; l < count; ++l) {
      const auto c = laneCell(laneStrip(r), count, l);
      const auto& lv = s.lanes[l];
      const bool on = l == s.lane;
      const uint32_t lane = s.drums ? drumColour(static_cast<uint8_t>(l)) : tones::LOOP;
      const uint16_t fill = on ? col(lane) : key;
      d.fillRoundRect(c.x, c.y, c.w, c.h, 6, fill);
      if (!on) d.fillRect(c.x + 6, c.y + c.h - 7, c.w - 12, 3, lv.live && !lv.muted ? col(lane) : col(face.look.line));
      d.setTextColor(on ? bg : lv.muted ? col(tones::WARN) : lv.live ? ink : col(tones::QUIET), fill);
      fit(lv.name, c.x + c.w / 2, c.y + c.h / 2 - 11, c.w - 6, 18, 12);
      if (lv.live) std::snprintf(buf, sizeof(buf), "%u/%u", lv.pulses, lv.len);
      else std::snprintf(buf, sizeof(buf), "-");
      fit(buf, c.x + c.w / 2, c.y + c.h / 2 + 11, c.w - 6, 18, 12);
      if (lv.muted)
        for (int k = 0; k < 2; ++k) d.drawRoundRect(c.x + k, c.y + k, c.w - 2 * k, c.h - 2 * k, 6, col(tones::WARN));
    }
    const uint16_t lc = s.drums ? col(drumColour(s.lane)) : col(tones::LOOP);
    for (int i = 0; i < s.laneLen && i < 32; ++i) {
      const auto c = gridStep(laneSteps(r), s.laneLen, i);
      const bool hit = (s.laneHits >> i) & 1u, here = s.playing && i == s.lanePos;
      const uint16_t fill = here ? (hit ? col(tones::BRIGHT) : col(tones::QUIET)) : hit ? lc : key;
      d.fillRoundRect(c.x, c.y, c.w, c.h, 6, fill);
      if (i % 4 == 0) d.fillRect(c.x + 4, c.y + c.h - 6, c.w - 8, 3, here || hit ? bg : ink);
      if ((s.laneFlips >> i) & 1u) d.fillCircle(c.x + c.w - 9, c.y + 9, 5, col(tones::LOCK));
    }
  }

  // ---- the Cells piece: its name, its bars eight to a row (the one playing lit, a loop window
  // marked); a bar held loops it, let go plays on

  static constexpr int CELLS_HEAD = 40;
  static mc::ui::Rect barCell(const mc::ui::Rect& r, int i) {
    const int w = (r.w - 7 * 6) / 8, h = std::min(70, (r.h - CELLS_HEAD - 3 * 6) / 4);
    return {r.x + (i % 8) * (w + 6), r.y + CELLS_HEAD + (i / 8) * (h + 6), w, h};
  }
  // the first bar shown: 32 bars around the one playing
  static uint32_t firstBar(const FaceState& s) { return s.cellsBar / 32 * 32; }
  void drawCells(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    const uint16_t bg = col(face.look.face), key = col(face.look.key), ink = col(face.look.ink);
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(middle_left);
    char buf[48];
    if (!s.cellsLoaded) {
      d.setTextColor(col(tones::QUIET), bg);
      d.drawString("No Cells piece loaded: push one from cells (cells-push) or cell-universe", r.x + 8, r.y + CELLS_HEAD / 2);
      return;
    }
    d.setTextColor(s.cellsMuted ? col(tones::WARN) : col(tones::LOOP), bg);
    std::snprintf(buf, sizeof(buf), "%s   bar %lu of %lu", s.cellsName, static_cast<unsigned long>(s.cellsBar + 1),
                  static_cast<unsigned long>(s.cellsBars));
    d.drawString(buf, r.x + 8, r.y + CELLS_HEAD / 2);
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(middle_center);
    const uint32_t first = firstBar(s);
    for (int i = 0; i < 32; ++i) {
      const uint32_t bar = first + i;
      if (bar >= s.cellsBars) break;
      const auto c = barCell(r, i);
      const bool cur = bar == s.cellsBar;
      const bool win = s.cellsWindow && bar >= s.cellsWindowStart && bar < s.cellsWindowStart + s.cellsWindow;
      const uint16_t fill = cur ? col(tones::BRIGHT) : win ? col(tones::SOLO) : key;
      d.fillRoundRect(c.x, c.y, c.w, c.h, 6, fill);
      d.setTextColor(cur || win ? bg : ink, fill);
      std::snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(bar + 1));
      d.drawString(buf, c.x + c.w / 2, c.y + c.h / 2);
    }
  }

  // ---- the song playing: its order, its scenes, what each track plays, and its keys. A tap on an entry or a scene goes
  // there, an entry slid along the strip moves, either held asks what to do with it (brain_mode.h's question). A track's
  // clip is two halves: its name chooses the track, its notes put the next of its clips there. A page of entries and one of
  // scenes show, those where the song is, until the key at the end turns to the next.

  static constexpr const char* SONG_PAGE = "song";
  static constexpr int ORDER_PAGE = 9, SCENE_PAGE = 7, SONG_MORE = 100, SONG_PLUS = 101, SONG_MORE_W = 74;
  int orderTurned = 0, scenesTurned = 0;  // pages turned on from where the song is
  uint32_t songTurnedAt = 0;              // where the song was then: they come back as it goes on
  int songPressed = -1, songTo = -1;      // the entry or scene under the finger, and the place it is slid to

  static uint32_t sceneTint(int i) { return mc::ui::theme::category(mc::color::angleOf(static_cast<float>(i % 8), 8) + 210); }
  // The first of the page shown
  static int songPage(int at, int turned, int count, int page) {
    const int pages = (count + page - 1) / page;
    return pages ? (at / page + turned) % pages * page : 0;
  }
  bool turnedStill(const FaceState& s) const { return songTurnedAt == (s.song.entry | static_cast<uint32_t>(s.song.entries) << 16); }
  int orderFirst(const FaceState& s) const { return songPage(s.song.aside() ? 0 : s.song.entry, turnedStill(s) ? orderTurned : 0, s.song.entries, ORDER_PAGE); }
  int scenesFirst(const FaceState& s) const { return songPage(s.song.entries ? s.song.sceneNow() : 0, turnedStill(s) ? scenesTurned : 0, s.song.scenes, SCENE_PAGE); }

  // An entry's place on the strip, `i` of the page: as wide as its bars, a finger at least
  static mc::ui::Rect orderCell(const mc::ui::Rect& r, const FaceState& s, int first, int i) {
    const int n = std::min<int>(ORDER_PAGE, s.song.entries - first), gap = 6, least = 84;
    const int room = r.w - (SONG_MORE_W + gap) * (s.song.entries > ORDER_PAGE ? 2 : 1) - (n - 1) * gap - n * least;
    long bars = 0, before = 0, own = 0;
    for (int k = 0; k < n; ++k) {
      const long b = static_cast<long>(s.song.order[first + k].times) * s.song.sceneOf(static_cast<uint16_t>(first + k)).bars;
      if (k < i) before += b;
      if (k == i) own = b;
      bars += b;
    }
    // (a short song doesn't fill the strip: a bar is 40 px at most)
    const long most = std::min<long>(room, bars * 40);
    const int x = r.x + i * (least + gap) + static_cast<int>(before * most / bars);
    return {x, r.y, least + static_cast<int>((before + own) * most / bars - before * most / bars), r.h};
  }
  static mc::ui::Rect sceneCell(const mc::ui::Rect& r, const FaceState& s, int i) {
    const int w = r.w - (s.song.scenes > SCENE_PAGE ? SONG_MORE_W + 6 : 0);
    const int each = (w - SCENE_PAGE * 6) / (SCENE_PAGE + 1);
    return {r.x + i * (each + 6), r.y, each, r.h};
  }
  static mc::ui::Rect songMore(const mc::ui::Rect& r) { return {r.x + r.w - SONG_MORE_W, r.y, SONG_MORE_W, r.h}; }
  // After the last shown: the order's plus, the scenes' New
  static mc::ui::Rect songPlus(const mc::ui::Rect& r, const FaceState& s, bool order, int first) {
    if (!order) return sceneCell(r, s, std::min<int>(SCENE_PAGE, s.song.scenes - first));
    const auto last = orderCell(r, s, first, std::min<int>(ORDER_PAGE, s.song.entries - first) - 1);
    return {last.x + last.w + 6, r.y, SONG_MORE_W, r.h};
  }
  // What to touch of the order or the scenes: those shown, the plus, More
  template <typename Each>
  int songCells(const mc::ui::Rect& r, const FaceState& s, bool order, Each each) const {
    const int count = order ? s.song.entries : s.song.scenes, page = order ? ORDER_PAGE : SCENE_PAGE, first = order ? orderFirst(s) : scenesFirst(s);
    const int shown = std::min(page, count - first), cells = shown + 1 + (count > page);
    for (int i = 0; i < cells; ++i)
      each(i, i < shown ? i : i == shown ? SONG_PLUS : SONG_MORE, i < shown ? (order ? orderCell(r, s, first, i) : sceneCell(r, s, i)) : i == shown ? songPlus(r, s, order, first) : songMore(r));
    return cells;
  }

  int songCellAt(const PlacedNode& n, int x, int y, const FaceState& s) const {
    const auto& v = s.song;
    const std::string& what = n.node->view;
    if (what == "clips") {
      const int t = trackAt(n.r, x);
      return t < 0 ? t : v.on && y >= n.r.y + n.r.h / 2 ? t + 8 : t;
    }
    if (!v.on) return -1;
    if (what == "bars" || what == "times") return x >= n.r.x + n.r.w / 2;
    const bool order = what == "order";
    if (!order && what != "scenes") return 0;
    mc::ui::Rect at[16];
    int code[16];
    const int cells = songCells(n.r, s, order, [&](int i, int c, const mc::ui::Rect& r) { at[i] = r, code[i] = c; });
    const int k = cellOf(cells, [&](int i) { return at[i]; }, x, y);
    return k < 0 ? -1 : code[k];
  }

  // The keys at once; the rest as the finger lifts (tapSong), for it may slide or be held
  void pressSong(PlacedNode& n, int cell, const FaceState& s) {
    const auto& v = s.song;
    const std::string& what = n.node->view;
    songPressed = songTo = -1;
    if (cell < 0 || !v.on) return;
    if (what == "order" || what == "scenes") {
      if (cell < SONG_MORE) songPressed = (what == "order" ? orderFirst(s) : scenesFirst(s)) + cell;
      return;
    }
    if (what == "onward") return emit({FaceAction::Kind::SongHold, 0, v.held ? 0.0f : 1.0f});
    auto edit = [&](FaceAction::SongOp op, float value) { emit({FaceAction::Kind::SongEdit, op, value}); };
    if (what == "bars") return edit(FaceAction::SONG_BARS, cell ? 1 : -1);
    if (what == "times" && !v.aside()) return edit(FaceAction::SONG_TIMES, cell ? 1 : -1);
    if (what == "soon") return edit(FaceAction::SONG_SOON, !v.soon);
    if (what == "vary") return edit(FaceAction::SONG_VARY, !v.vary);
    if (what == "cut" && v.canCut) return edit(FaceAction::SONG_CUT, 0);
  }
  void tapSong(PlacedNode& n, const FaceState& s) {
    const auto& v = s.song;
    const std::string& what = n.node->view;
    if (pressCell < 0) return;
    if (what == "clips") {
      if (pressCell < 8) return emit({FaceAction::Kind::SelectTrack, static_cast<uint16_t>(pressCell), 0});
      return emit({FaceAction::Kind::SongEdit, FaceAction::SONG_CLIP, static_cast<float>(pressCell - 8)});
    }
    const bool order = what == "order";
    if (!v.on || (!order && what != "scenes")) return;
    if (pressCell == SONG_PLUS) return emit({FaceAction::Kind::SongEdit, order ? FaceAction::SONG_ADD : FaceAction::SONG_NEW, 0});
    if (pressCell == SONG_MORE) {
      if (!turnedStill(s)) orderTurned = scenesTurned = 0;
      songTurnedAt = v.entry | static_cast<uint32_t>(v.entries) << 16;
      ++(order ? orderTurned : scenesTurned);
      return;
    }
    if (songPressed < 0 || songPressed >= (order ? v.entries : v.scenes)) return;
    // (a scene the order doesn't have is played by itself)
    const uint16_t entry = order ? static_cast<uint16_t>(songPressed) : v.scene[songPressed].entry;
    emit({FaceAction::Kind::SongGo, entry == mc::brain::SongView::NONE ? static_cast<uint16_t>(mc::brain::SongView::ASIDE | songPressed) : entry, 0});
  }

  uint32_t songKey(const PlacedNode& n, const FaceState& s, uint32_t h) const {
    const auto& v = s.song;
    const std::string& what = n.node->view;
    h = mix(mix(h, v.on | v.held << 1 | v.ended << 2 | s.playing << 3), v.entry);
    if (what == "clips") {
      h = mix(h, s.track);
      for (int t = 0; t < 8; ++t) {
        h = mixText(mixText(mix(mix(h, s.tracks[t].muted), s.tracks[t].route), s.tracks[t].label), v.clip[t].name);
        h = mix(h, s.playing ? v.clip[t].at >> 2 : 0xFF);
        h = mix(h, v.clip[t].which | v.clip[t].of << 8 | v.clip[t].joins << 16);
        for (const uint16_t c : v.clip[t].columns) h = mix(h, c);
      }
      return h;
    }
    h = mix(h, v.next);
    h = mix(h, v.soon | v.vary << 1 | v.canCut << 2);
    if (what == "bars") return v.on ? mix(h, v.sceneOf(v.entry).bars) : h;
    if (what == "times") return v.on && !v.aside() ? mix(h, v.order[v.entry].times) : h;
    if (what == "cut") return mix(h, v.bar);
    if (what == "vary") return mix(mixText(mix(h, s.track), v.clip[s.track].name), v.clip[s.track].scenes);
    if (what != "order" && what != "scenes") return h;
    h = mix(h, songTo + 1);
    h = mix(mix(h, v.entries | v.scenes << 16), what == "order" ? orderFirst(s) : scenesFirst(s));
    if (what == "order") h = mix(h, v.time | v.bar << 8);
    for (int i = 0; i < v.scenes; ++i) h = mixText(mix(h, v.scene[i].bars | v.scene[i].tracks << 8), v.scene[i].name);
    for (int i = orderFirst(s); i < v.entries && i < orderFirst(s) + ORDER_PAGE; ++i) h = mix(h, v.order[i].scene | v.order[i].times << 8);
    return h;
  }

  // On the device's screen, on this page: the scene, how far, and what comes after it
  void drawSongWords(const mc::ui::Rect& r, int x, const FaceState& s) {
    auto& d = gfx();
    const auto& v = s.song;
    const uint16_t bg = col(0x000000);
    char buf[64];
    d.setTextDatum(top_left);
    d.setTextColor(col(sceneTint(v.sceneNow())), bg);
    if (v.ended) std::snprintf(buf, sizeof(buf), "The song has ended");
    else std::snprintf(buf, sizeof(buf), "%s, bar %u of %u", v.sceneOf(v.entry).name, v.bar + 1u, v.sceneOf(v.entry).bars);
    const int room = r.x + r.w - 190 - x;
    fit(buf, x, r.y + 12, room, 24, 18);
    if (v.ended) std::snprintf(buf, sizeof(buf), "Play starts it again");
    else if (v.writing) std::snprintf(buf, sizeof(buf), v.next == v.entry ? "recorded, then again" : "recorded, then %s", v.next == mc::brain::SongView::NONE ? "the end" : v.sceneOf(v.next).name);
    else if (v.next == mc::brain::SongView::NONE) std::snprintf(buf, sizeof(buf), "then it ends");
    else if ((v.held || v.aside()) && v.next == v.entry) std::snprintf(buf, sizeof(buf), "round and round");
    else std::snprintf(buf, sizeof(buf), v.next == v.entry ? "then again" : "then %s", v.sceneOf(v.next).name);
    d.setTextDatum(bottom_left);
    d.setTextColor(col(face.look.ink), bg);
    fit(buf, x, r.y + r.h - 12, room, 18, 12);
    d.setTextDatum(top_right);
    d.setTextColor(col(tones::QUIET), bg);
    if (v.aside()) std::snprintf(buf, sizeof(buf), "not in the order");
    else std::snprintf(buf, sizeof(buf), "bar %u of %u", static_cast<unsigned>(v.songBar + 1), static_cast<unsigned>(v.songBars));
    fit(buf, r.x + r.w - 16, r.y + 14, 170, 18, 12);
  }

  void drawSong(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const auto& v = s.song;
    const std::string& what = n.node->view;
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    if (what == "clips") return drawClips(r, s);
    if (what != "order" && what != "scenes") return drawSongButton(n, s);
    const bool order = what == "order";
    if (!v.on) {
      if (!order) return;
      d.setTextDatum(middle_left);
      d.setTextColor(col(tones::QUIET), col(face.look.face));
      return fit("No song yet: Songs, above, has those on the card", r.x + 8, r.y + r.h / 2, r.w - 16, 24, 18);
    }
    const int first = order ? orderFirst(s) : scenesFirst(s), count = order ? v.entries : v.scenes, page = order ? ORDER_PAGE : SCENE_PAGE;
    songCells(r, s, order, [&](int, int code, const mc::ui::Rect& c) {
      if (code < SONG_MORE) return order ? drawEntry(c, first + code, s) : drawScene(c, first + code, s);
      const bool plus = code == SONG_PLUS;
      if (plus) d.drawRoundRect(c.x, c.y, c.w, c.h, 8, col(tones::DIM));
      else d.fillRoundRect(c.x, c.y, c.w, c.h, 8, col(face.look.key));
      const uint16_t on = col(plus ? face.look.face : face.look.key);
      d.setTextDatum(middle_center);
      d.setTextColor(col(face.look.ink), on);
      if (plus && order) {
        d.fillRect(c.x + c.w / 2 - 14, c.y + c.h / 2 - 1, 29, 3, col(face.look.ink));
        d.fillRect(c.x + c.w / 2 - 1, c.y + c.h / 2 - 14, 3, 29, col(face.look.ink));
        return;
      }
      char buf[16];
      std::snprintf(buf, sizeof(buf), "%d/%d", first / page + 1, (count + page - 1) / page);
      fit(plus ? "New scene" : "More", c.x + c.w / 2, c.y + c.h / 2 - 12, c.w - 8, plus ? 24 : 18, 12);
      d.setTextColor(col(tones::SOFT), on);
      fit(plus ? "of what plays" : buf, c.x + c.w / 2, c.y + c.h / 2 + 14, c.w - 8, 18, 12);
    });
    // where an entry slid along would go
    if (order && songTo >= first && songTo < first + page && songTo < count && songTo != songPressed) {
      const auto c = orderCell(r, s, first, songTo - first);
      d.fillRect(songTo > songPressed ? c.x + c.w - 4 : c.x, c.y, 6, c.h, col(accent()));
    }
  }

  // A key of the song's: its name, what it is at, a minus and a plus where it counts, lit while it is on
  void drawSongButton(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const auto& v = s.song;
    const std::string& what = n.node->view;
    const auto& clip = v.clip[s.track];
    char buf[40] = "";
    bool lit = false, off = !v.on, counts = false;
    if (what == "onward") {
      lit = v.on && v.held;
      std::snprintf(buf, sizeof(buf), lit ? "stays here" : "plays on");
    } else if (what == "bars") {
      counts = true;
      std::snprintf(buf, sizeof(buf), "%u", v.sceneOf(v.entry).bars);
    } else if (what == "times") {
      counts = !v.aside();
      off = off || v.aside();
      if (counts) std::snprintf(buf, sizeof(buf), "x %u", v.order[v.entry % mc::brain::SongView::ENTRIES].times);
      else std::snprintf(buf, sizeof(buf), "+ puts it in");
    } else if (what == "soon") {
      std::snprintf(buf, sizeof(buf), v.soon ? "the next bar" : "this one's end");
    } else if (what == "vary") {
      lit = v.on && v.vary;
      if (clip.scenes > 1) std::snprintf(buf, sizeof(buf), "%s is in %u", clip.name, clip.scenes);
      else std::snprintf(buf, sizeof(buf), v.vary ? "on" : "off");
    } else if (what == "cut") {
      off = off || !v.canCut;
      if (off) std::snprintf(buf, sizeof(buf), "at a later bar");
      else std::snprintf(buf, sizeof(buf), "before bar %u", v.bar + 1u);
    }
    if (!v.on) buf[0] = 0, counts = false;
    const uint32_t fill = lit ? accent() : face.look.key;
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, col(fill));
    d.setTextDatum(middle_center);
    d.setTextColor(col(lit ? face.look.face : off ? tones::QUIET : tones::SOFT), col(fill));
    fit(n.node->label.c_str(), r.x + r.w / 2, r.y + r.h / 2 - 16, r.w - 16, 18, 12);
    const uint16_t ink = col(lit ? face.look.face : off ? tones::QUIET : face.look.ink);
    d.setTextColor(ink, col(fill));
    fit(buf, r.x + r.w / 2, r.y + r.h / 2 + 12, r.w - (counts ? 100 : 16), 24, 12);
    if (!counts) return;
    d.fillRect(r.x + 22, r.y + r.h / 2 + 10, 18, 3, ink);
    d.fillRect(r.x + r.w - 40, r.y + r.h / 2 + 10, 18, 3, ink);
    d.fillRect(r.x + r.w - 32, r.y + r.h / 2 + 2, 3, 18, ink);
  }

  void drawEntry(const mc::ui::Rect& r, int e, const FaceState& s) {
    auto& d = gfx();
    const auto& v = s.song;
    const auto& scene = v.sceneOf(static_cast<uint16_t>(e));
    const uint32_t tint = sceneTint(v.order[e].scene);
    const bool on = e == v.entry && !v.ended;
    const uint32_t fill = on ? tint : face.look.key;
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, col(fill));
    if (!on) d.fillRoundRect(r.x + 8, r.y + r.h - 8, r.w - 16, 4, 2, col(tint));
    if (e == v.next && !on) d.drawRoundRect(r.x, r.y, r.w, r.h, 8, col(tint)), d.drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 7, col(tint));
    const bool more = v.order[e].times > 1;
    d.setTextDatum(middle_center);
    d.setTextColor(on ? col(face.look.face) : col(face.look.ink), col(fill));
    fit(scene.name, r.x + r.w / 2, r.y + r.h / 2 - (more ? 12 : 2), r.w - 12, 24, 12);
    if (more) {
      char buf[16];
      std::snprintf(buf, sizeof(buf), "x %u", v.order[e].times);
      d.setTextColor(on ? col(face.look.face) : col(tones::SOFT), col(fill));
      fit(buf, r.x + r.w / 2, r.y + r.h / 2 + 14, r.w - 12, 18, 12);
    }
    // where it is, by the bar
    if (on) {
      const int bars = std::max(1, v.order[e].times * scene.bars), at = std::min(bars - 1, v.time * scene.bars + v.bar);
      d.fillRect(r.x + 6 + (r.w - 16) * at / bars, r.y, 4, r.h, col(tones::BRIGHT));
    }
  }

  void drawScene(const mc::ui::Rect& r, int i, const FaceState& s) {
    auto& d = gfx();
    const auto& v = s.song;
    const auto& scene = v.scene[i];
    const uint32_t tint = sceneTint(i);
    const bool on = i == v.sceneNow() && !v.ended, next = !on && v.next != mc::brain::SongView::NONE && v.indexOf(v.next) == i;
    const uint32_t fill = on ? tint : face.look.key;
    d.fillRoundRect(r.x, r.y, r.w, r.h, 8, col(fill));
    if (next)
      for (int k = 0; k < 3; ++k) d.drawRoundRect(r.x + k, r.y + k, r.w - 2 * k, r.h - 2 * k, 8 - k, col(tint));
    const bool never = scene.entry == mc::brain::SongView::NONE;
    d.setTextDatum(middle_center);
    d.setTextColor(on ? col(face.look.face) : never ? col(tones::DIM) : col(face.look.ink), col(fill));
    fit(scene.name, r.x + r.w / 2, r.y + r.h / 2 - 24, r.w - 12, 24, 12);
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%s%u bar%s", next ? "next, " : "", scene.bars, scene.bars == 1 ? "" : "s");
    d.setTextColor(on ? col(face.look.face) : col(tones::SOFT), col(fill));
    fit(buf, r.x + r.w / 2, r.y + r.h / 2 + 2, r.w - 12, 18, 12);
    // the tracks it plays, in their routes' colours
    const int step = std::min(16, (r.w - 12) / 8), x0 = r.x + (r.w - 8 * step + 4) / 2;
    for (int t = 0; t < 8; ++t) {
      const bool plays = scene.tracks >> t & 1;
      const uint32_t c = plays ? (on ? face.look.face : tones::route(s.tracks[t].route)) : mc::ui::hue::mix(fill, on ? face.look.face : face.look.ink, 40);
      d.fillRoundRect(x0 + t * step, r.y + r.h / 2 + 18, step - 4, step - 4, 3, col(c));
    }
  }

  void drawClips(const mc::ui::Rect& r, const FaceState& s) {
    auto& d = gfx();
    const int w = (r.w - 7 * 6) / 8;
    for (int t = 0; t < 8; ++t) {
      const auto& clip = s.song.clip[t];
      const auto& tr = s.tracks[t];
      const int x = r.x + t * (w + 6);
      const bool on = clip.name[0], quiet = !on || tr.muted;
      const uint32_t tint = tones::route(tr.route);
      d.fillRoundRect(x, r.y, w, r.h, 8, col(face.look.key));
      d.fillRoundRect(x + 8, r.y + 4, w - 16, 4, 2, col(quiet ? tones::DIM : tint));
      d.setTextDatum(middle_center);
      d.setTextColor(quiet ? col(tones::QUIET) : col(face.look.ink), col(face.look.key));
      fit(tr.label, x + w / 2, r.y + 26, w - 12, 24, 18);
      d.setTextColor(col(on ? tones::SOFT : tones::DIM), col(face.look.key));
      char words[24];
      if (clip.joins) std::snprintf(words, sizeof(words), clip.which ? "then %u of %u" : "then off", clip.which, clip.of);
      else if (on && clip.of > 1) std::snprintf(words, sizeof(words), "%s, %u of %u", clip.name, clip.which, clip.of);
      else std::snprintf(words, sizeof(words), "%s", on ? clip.name : clip.of ? "off" : s.song.on ? "empty" : "");
      fit(words, x + w / 2, r.y + 50, w - 12, 18, 12);
      // its notes, and how far it is
      const mc::ui::Rect p{x + 8, r.y + 66, w - 16, r.h - 76};
      d.fillRoundRect(p.x, p.y, p.w, p.h, 4, col(tones::EMPTY));
      constexpr int HEIGHTS = mc::brain::SongView::HEIGHTS, COLUMNS = mc::brain::SongView::COLUMNS;
      const int tall = std::max(3, (p.h - 8) / HEIGHTS);
      if (on)
        for (int c = 0; c < COLUMNS; ++c)
          for (int k = 0; k < HEIGHTS; ++k)
            if (clip.columns[c] >> k & 1) {
              const int x0 = p.x + 4 + (p.w - 8) * c / COLUMNS, x1 = p.x + 4 + (p.w - 8) * (c + 1) / COLUMNS;
              d.fillRect(x0, p.y + p.h - 4 - (p.h - 8) * (k + 1) / HEIGHTS, std::max(2, x1 - x0 - 1), tall - 1, col(tr.muted ? tones::DIM : tint));
            }
      if (on && s.playing) d.fillRect(p.x + 4 + (p.w - 10) * (clip.at >> 2) / 63, p.y, 2, p.h, col(tones::BRIGHT));
      if (t == s.track) d.drawRoundRect(x, r.y, w, r.h, 8, col(accent())), d.drawRoundRect(x + 1, r.y + 1, w - 2, r.h - 2, 7, col(accent()));
    }
  }

  // ---- the program: GM families and their patches, the SAM2695's drum kits, or an external
  // instrument's program and bank by number

  enum class ProgramMode : uint8_t { Gm, Kits, Numbers, Cells, Chip, ChipKits };
  static ProgramMode programMode(const TrackView& t) {
    if (t.route == ROUTE_CELLS) return ProgramMode::Cells;
    if (t.route == ROUTE_CHIP) return t.channel == 10 ? ProgramMode::ChipKits : ProgramMode::Chip;
    return isKit(t) ? ProgramMode::Kits : isSam(t.route) ? ProgramMode::Gm : ProgramMode::Numbers;
  }
  // Cells: its families three by three on the left (the card's slots the last), the family's instruments two by four on
  // the right; a card of more than eight pages through them by its last key
  static mc::ui::Rect cellsFamilyCell(const mc::ui::Rect& r, int f) {
    const int top = r.y + PROGRAM_HEAD, h = (r.h - PROGRAM_HEAD - 3 * 6) / 4, w = (r.w * 13 / 25 - 2 * 6) / 3;
    return {r.x + (f % 3) * (w + 6), top + (f / 3) * (h + 6), w, h};
  }
  // the programs the family `f` shows: its instruments, or the card's filled slots from page `page`; `more` when a
  // last key pages on
  int cellsShown(const FaceState& s, int f, int page, int* out, bool* more) const {
    *more = false;
    int n = 0;
    if (f >= 0 && f < cells::FAMILY_COUNT) {
      for (int k = 0; k < cells::FAMILIES[f].count && n < 8; ++k)
        if (cells::FAMILIES[f].first + k < s.cellsCount) out[n++] = cells::FAMILIES[f].first + k;
      return n;
    }
    int filled[cells::CARD_SLOTS], all = 0;
    for (int k = 0; k < cells::CARD_SLOTS; ++k)
      if (s.cardNames[k][0]) filled[all++] = cells::CARD_FIRST + k;
    if (all <= 8) {
      for (int k = 0; k < all; ++k) out[n++] = filled[k];
      return n;
    }
    const int pages = (all + 6) / 7, from = (page % pages) * 7;
    for (int k = from; k < all && n < 7; ++k) out[n++] = filled[k];
    *more = true;
    return n;
  }
  static void spoken(const char* id, char* out, size_t n) {  // "tine_piano" as "Tine piano"
    size_t k = 0;
    for (; id[k] && k + 1 < n; ++k) out[k] = id[k] == '_' ? ' ' : (k == 0 ? static_cast<char>(std::toupper(static_cast<unsigned char>(id[k]))) : id[k]);
    out[k] = 0;
  }
  const char* cellsName(const FaceState& s, int program) const {
    if (program >= 0 && program < s.cellsCount && s.cellsNames) return s.cellsNames[program];
    if (program >= cells::CARD_FIRST && program < cells::CARD_FIRST + cells::CARD_SLOTS) return s.cardNames[program - cells::CARD_FIRST];
    return "";
  }
  // the family a Cells track's page shows: the one tapped last, else its program's
  int cellsFamily(const FaceState& s) const {
    const auto& t = s.tracks[s.track];
    if (cellsBrowse >= 0 && cellsBrowseTrack == s.track) return cellsBrowse;
    const int f = cells::familyOf(t.program);
    return f < 0 ? 0 : f;
  }
  // the chip's presets: three by four (its kits two by three)
  static mc::ui::Rect chipCell(const mc::ui::Rect& r, int k, bool kits) {
    const int cols = kits ? 2 : 3, rows = kits ? 3 : 4, top = r.y + PROGRAM_HEAD;
    const int w = (r.w - (cols - 1) * 6) / cols, h = (r.h - PROGRAM_HEAD - (rows - 1) * 6) / rows;
    return {r.x + (k % cols) * (w + 6), top + (k / cols) * (h + 6), w, h};
  }
  static int chipCount(bool kits) { return kits ? mc::chip::RHYTHM_PRESET_COUNT : mc::chip::MELODY_PRESET_COUNT; }
  static const char* chipName(bool kits, int k) { return kits ? mc::chip::RHYTHM_PRESET_NAMES[k] : mc::chip::MELODY_PRESET_NAMES[k]; }
  int cellsBrowse = -1, cellsBrowseTrack = -1, cardPage = 0;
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
  // the kits: two columns
  static mc::ui::Rect kitCell(const mc::ui::Rect& r, int k) {
    const int rows = (static_cast<int>(mc::gm::DRUM_KIT_COUNT) + 1) / 2, top = r.y + PROGRAM_HEAD, w = (r.w - 6) / 2;
    const int h = std::min(90, (r.h - PROGRAM_HEAD - (rows - 1) * 6) / rows);
    return {r.x + (k / rows) * (w + 6), top + (k % rows) * (h + 6), w, h};
  }
  // numbers: program and bank, each with -10 -1 +1 +10
  static mc::ui::Rect stepCell(const mc::ui::Rect& r, int row, int k) {
    const int top = r.y + PROGRAM_HEAD + 20 + row * 120, w = (r.w - 3 * 8) / 4;
    return {r.x + k * (w + 8), top + 36, w, 76};
  }
  static constexpr int STEP_BY[4] = {-10, -1, 1, 10};

  void drawProgram(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const auto& t = s.tracks[s.track];
    const uint16_t bg = col(face.look.face), key = col(face.look.key), ink = col(face.look.ink), acc = col(accent());
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    char buf[40];
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(middle_left);
    d.setTextColor(ink, bg);
    const auto mode = programMode(t);
    if (mode == ProgramMode::Gm) std::snprintf(buf, sizeof(buf), "%03u  %s", t.program, mc::gm::PATCH_NAMES[t.program & 127]);
    else if (mode == ProgramMode::Cells || mode == ProgramMode::Chip || mode == ProgramMode::ChipKits) {
      char name[24];
      spoken(mode == ProgramMode::Cells ? cellsName(s, t.program) : t.patch, name, sizeof(name));
      std::snprintf(buf, sizeof(buf), "%03u  %s", t.program, name[0] ? name : "(none)");
    } else if (mode == ProgramMode::Kits) std::snprintf(buf, sizeof(buf), "Drum kit: %s", mc::gm::drumKitName(t.program));
    else std::snprintf(buf, sizeof(buf), "%s  ch %u", routeShort(t.route), t.channel);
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
        fit(mc::gm::FAMILY_NAMES[f], c.x + c.w / 2, c.y + c.h / 2, c.w - 10, 18, 12);
      }
      for (int p = 0; p < 8; ++p) {
        const auto c = patchCell(r, p);
        const int prog = fam * 8 + p;
        const bool on = prog == t.program;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        d.setTextDatum(middle_left);
        std::snprintf(buf, sizeof(buf), "%03d  %s", prog, mc::gm::PATCH_NAMES[prog]);
        fit(buf, c.x + 12, c.y + c.h / 2, c.w - 20, 18, 12);
      }
    } else if (mode == ProgramMode::Cells) {
      const int fam = cellsFamily(s);
      for (int f = 0; f <= cells::FAMILY_COUNT; ++f) {
        const auto c = cellsFamilyCell(r, f);
        const bool on = f == fam;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        fit(f < cells::FAMILY_COUNT ? cells::FAMILIES[f].name : "Card", c.x + c.w / 2, c.y + c.h / 2, c.w - 10, 18, 12);
      }
      int shown[8];
      bool more = false;
      const int count = cellsShown(s, fam, cardPage, shown, &more);
      d.setTextDatum(middle_left);
      for (int p = 0; p < count + more; ++p) {
        const auto c = patchCell(r, p);
        const bool next = p == count, on = !next && shown[p] == t.program;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        char name[24];
        if (next) std::snprintf(buf, sizeof(buf), "More ..");
        else spoken(cellsName(s, shown[p]), name, sizeof(name)), std::snprintf(buf, sizeof(buf), "%03d  %s", shown[p], name);
        fit(buf, c.x + 12, c.y + c.h / 2, c.w - 20, 18, 12);
      }
      if (!count) {
        d.setTextColor(col(tones::QUIET), bg);
        const auto c = patchCell(r, 0);
        fit("No instruments on the card: cell-universe sends them", c.x + 4, c.y + c.h / 2, r.x + r.w - c.x - 8, 18, 12);
      }
    } else if (mode == ProgramMode::Chip || mode == ProgramMode::ChipKits) {
      const bool kits = mode == ProgramMode::ChipKits;
      for (int k = 0; k < chipCount(kits); ++k) {
        const auto c = chipCell(r, k, kits);
        const bool on = k == t.program;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, on ? acc : key);
        d.setTextColor(on ? bg : ink, on ? acc : key);
        fit(chipName(kits, k), c.x + c.w / 2, c.y + c.h / 2, c.w - 10, 18, 12);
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
    d.setTextColor(col(tones::QUIET), bg);
    d.drawString("Reaches   (tap a track)          Effects   (tap latches, hold plays while held)", r.x, r.y + 2);
    d.setTextDatum(middle_center);
    char buf[8];
    for (int p = 0; p < 16; ++p) {
      const auto c = performCell(r, p);
      const bool on = p < 8 ? ((s.fxTargets >> p) & 1u) : ((s.fxOn >> (p - 8)) & 1u);
      const uint16_t lit = p < 8 ? col(tones::route(s.tracks[p].route)) : col(tones::effect(p - 8));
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
  // recording as they do, an octave at a time up or down (the keys on its left). On a drum track it
  // is the Launchkey's sixteen drum pads instead, in their order, each its GM drum. A key lights
  // while a finger holds it and while the controller's key holds it. Each finger plays its own key.

  static bool isBlack(int note) {
    const int k = ((note % 12) + 12) % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
  }
  static constexpr int OCT_W = 96;
  static bool padsFor(const FaceState& s) { return s.drums; }
  // the keys' own rectangle, beside the octave keys
  static mc::ui::Rect keysArea(const mc::ui::Rect& r) { return {r.x + OCT_W + 8, r.y, r.w - OCT_W - 8, r.h}; }
  static mc::ui::Rect octaveKey(const mc::ui::Rect& r, int dir) {
    const int h = (r.h - 2 * 6) / 3;
    return {r.x, dir > 0 ? r.y : r.y + r.h - h, OCT_W, h};
  }
  // the lowest and highest note shown, the node's range moved by the octave chosen (never past 0 to 127)
  int lowOf(const mc::ui::Node& n) const { return n.low + 12 * octaveFor(n); }
  int highOf(const mc::ui::Node& n) const { return n.high + 12 * octaveFor(n); }
  int octaveFor(const mc::ui::Node& n) const {
    int o = octave;
    while (o > 0 && n.high + 12 * o > 127) --o;
    while (o < 0 && n.low + 12 * o < 0) ++o;
    return o;
  }
  int whiteCount(int low, int high) const {
    int c = 0;
    for (int k = low; k <= high; ++k) c += !isBlack(k);
    return c;
  }
  static mc::ui::Rect padCell(const mc::ui::Rect& r, int lane) {
    const int w = (r.w - 7 * 6) / 8, h = (r.h - 6) / 2;
    return {r.x + (lane % 8) * (w + 6), r.y + (lane / 8) * (h + 6), w, h};
  }
  // The note under (x, y): a pad's drum, or a key (a black key over its white neighbours in its top
  // three fifths); -1 for none.
  int noteAt(const PlacedNode& n, int x, int y, const FaceState& s) const {
    if (padsFor(s)) {
      const int l = cellOf(16, [&](int k) { return padCell(n.r, k); }, x, y);
      return l < 0 ? -1 : mc::gm::DRUM_PAD_NOTES[l];
    }
    const auto r = keysArea(n.r);
    const int low = lowOf(*n.node), high = highOf(*n.node);
    const int whites = whiteCount(low, high);
    if (!whites || x < r.x) return -1;
    const float ww = static_cast<float>(r.w) / whites;
    const int wi = static_cast<int>((x - r.x) / ww);
    int note = low, seen = -1;
    for (; note <= high; ++note)
      if (!isBlack(note) && ++seen == wi) break;
    if (note > high) return -1;
    if (y < r.y + r.h * 3 / 5) {
      const float within = (x - r.x) / ww - wi;
      if (within < 0.3f && note - 1 >= low && isBlack(note - 1)) return note - 1;
      if (within > 0.7f && note + 1 <= high && isBlack(note + 1)) return note + 1;
    }
    return note;
  }
  // The step whose notes light the keys: the one being edited (held, or its details showing), else
  // while playing the one sounding now (a tie's first step while it holds over); none.
  static const StepView* lightingStep(const FaceState& s) {
    if (s.step < 32) return &s.stepViews[s.step];
    if (!s.playing || s.curStep >= 32) return nullptr;
    for (int i = s.curStep; i >= 0; --i) {
      const auto& v = s.stepViews[i];
      if (v.flags & StepView::ACTIVE) return i == s.curStep || i + v.tie > s.curStep ? &v : nullptr;
      if (!(v.flags & StepView::TIE)) return nullptr;
    }
    return nullptr;
  }
  bool fingerOn(int note) const {
    for (const auto& f : fingers)
      if (f.id >= 0 && f.note == note) return true;
    return false;
  }
  static void noteName(int note, char* out, size_t n) {
    static constexpr const char* NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (note < 0 || note > 127) std::snprintf(out, n, "-");
    else std::snprintf(out, n, "%s%d", NAMES[note % 12], note / 12 - 1);
  }

  void drawKeyboard(const PlacedNode& n, const FaceState& s) {
    auto& d = gfx();
    const auto& r = n.r;
    const uint16_t bg = col(face.look.face), acc = col(accent());
    d.fillRect(r.x, r.y, r.w, r.h, bg);
    // what a step lights: the one being edited, else the one playing
    const StepView* lit = lightingStep(s);
    if (padsFor(s)) {
      // the drum pads: lit while a finger or the controller's pad holds them
      d.setTextDatum(middle_center);
      for (int l = 0; l < 16; ++l) {
        const auto c = padCell(r, l);
        const int note = mc::gm::DRUM_PAD_NOTES[l];
        const bool on = fingerOn(note) || s.keyHeld(note) || (lit && lit->sounds(note));
        const bool grey = on && !fingerOn(note) && !s.keyHeld(note) && !(lit->flags & StepView::ACTIVE);
        const uint16_t lc = col(drumColour(static_cast<uint8_t>(l)));
        const uint16_t fill = grey ? col(tones::DIM) : on ? lc : col(face.look.key);
        d.fillRoundRect(c.x, c.y, c.w, c.h, 8, fill);
        if (!on) d.fillRoundRect(c.x + 8, c.y + c.h - 10, c.w - 16, 4, 2, lc);
        d.setTextColor(on ? bg : col(face.look.ink), fill);
        fit(mc::gm::DRUM_PAD_NAMES[l], c.x + c.w / 2, c.y + c.h / 2 - 2, c.w - 10, 18, 12);
      }
      return;
    }
    // the octave keys and what the keys reach
    const int o = octaveFor(*n.node);
    char buf[16];
    for (int dir = 1; dir >= -1; dir -= 2) {
      const auto k = octaveKey(r, dir);
      const bool pressed = octavePressed == dir;
      const uint16_t fill = pressed ? acc : col(face.look.key);
      d.fillRoundRect(k.x, k.y, k.w, k.h, 8, fill);
      const int cx = k.x + k.w / 2, cy = k.y + k.h / 2, a = 12;
      const uint16_t ink = pressed ? bg : col(face.look.ink);
      if (dir > 0) d.fillTriangle(cx - a, cy + a / 2, cx + a, cy + a / 2, cx, cy - a / 2 - 2, ink);
      else d.fillTriangle(cx - a, cy - a / 2, cx + a, cy - a / 2, cx, cy + a / 2 + 2, ink);
    }
    d.setTextDatum(middle_center);
    d.setTextColor(o ? acc : col(face.look.ink), bg);
    noteName(lowOf(*n.node), buf, sizeof(buf));
    fit(buf, r.x + OCT_W / 2, r.y + r.h / 2 - 10, OCT_W - 8, 24, 18);
    d.setTextColor(col(tones::QUIET), bg);
    std::snprintf(buf, sizeof(buf), o ? "Oct %+d" : "Oct 0", o);
    fit(buf, r.x + OCT_W / 2, r.y + r.h / 2 + 16, OCT_W - 8, 18, 12);
    const auto kr = keysArea(r);
    const int low = lowOf(*n.node), high = highOf(*n.node), whites = whiteCount(low, high);
    if (!whites) return;
    const float ww = static_cast<float>(kr.w) / whites;
    // a key lit in its note's colour: a finger or the controller's key holds it, or a step plays it
    // (the step being edited shows its notes); at rest, a stripe of its colour
    auto isLit = [&](int k) { return fingerOn(k) || s.keyHeld(k) || (lit && lit->sounds(k)); };
    auto litOf = [&](int k, uint16_t idle) {
      if (fingerOn(k) || s.keyHeld(k)) return col(mc::ui::theme::note(k));
      if (!lit || !lit->sounds(k)) return idle;
      return lit->flags & StepView::ACTIVE ? col(mc::ui::theme::note(k)) : col(tones::DIM);  // a step off: grey
    };
    int wi = 0;
    for (int k = low; k <= high; ++k) {
      if (isBlack(k)) continue;
      const int x = kr.x + static_cast<int>(wi * ww);
      const uint16_t fill = litOf(k, col(tones::WHITE_KEY));
      d.fillRoundRect(x + 1, kr.y, static_cast<int>(ww) - 2, kr.h, 6, fill);
      if (!isLit(k)) d.fillRect(x + 6, kr.y + kr.h - 26, static_cast<int>(ww) - 12, 4, col(mc::ui::theme::noteHint(k)));
      if (k % 12 == 0) {
        noteName(k, buf, sizeof(buf));
        d.setFont(&fonts::DejaVu12);
        d.setTextDatum(bottom_center);
        d.setTextColor(col(tones::KEY_LABEL), fill);
        d.drawString(buf, x + static_cast<int>(ww / 2), kr.y + kr.h - 6);
      }
      ++wi;
    }
    wi = 0;
    for (int k = low; k <= high; ++k) {
      if (isBlack(k)) {
        const int x = kr.x + static_cast<int>(wi * ww - ww * 0.3f), bw = static_cast<int>(ww * 0.6f);
        d.fillRoundRect(x, kr.y, bw, kr.h * 3 / 5, 4, litOf(k, col(tones::BLACK_KEY)));
        if (!isLit(k)) d.fillRect(x + 4, kr.y + kr.h * 3 / 5 - 10, bw - 8, 3, col(mc::ui::theme::noteHint(k)));
      } else {
        ++wi;
      }
    }
  }

  // A finger down on the keyboard: the octave keys, or a key (a pad) played; each finger by its id.
  void keyDown(int id, PlacedNode& n, int x, int y, const FaceState& s) {
    if (!padsFor(s) && x < keysArea(n.r).x) {
      // the octave keys, each with half of what is left of the keys
      const int dir = y < n.r.y + n.r.h / 2 ? 1 : -1;
      const int before = octaveFor(*n.node);
      octave = std::max(-4, std::min(4, before + dir));
      octave = octaveFor(*n.node);
      octavePressed = dir;
      octaveId = id;
      return;
    }
    const int note = noteAt(n, x, y, s);
    if (note < 0) return;
    KeyFinger* f = fingerOf(id);
    if (!f) f = fingerOf(-1);
    if (!f) return;
    if (f->note >= 0) keyUp(id);
    *f = KeyFinger{id, &n, note, padsFor(s)};
    // harder towards the front of the key, the bottom of a pad
    const auto& r = n.r;
    const int vel = std::min(127, std::max(40, 40 + 87 * (y - r.y) / std::max(1, r.h)));
    emit({FaceAction::Kind::Key, static_cast<uint16_t>(note | (f->drum ? FaceAction::KEY_DRUM : 0)), static_cast<float>(vel)});
  }
  // A finger sliding over the keys: the key it leaves let go, the one it reaches played.
  void keyMove(int id, int x, int y, const FaceState& s) {
    KeyFinger* f = fingerOf(id);
    if (!f || !f->node || !f->node->r.contains(x, y)) return;
    const int note = noteAt(*f->node, x, y, s);
    if (note == f->note || note < 0) return;
    emit({FaceAction::Kind::Key, static_cast<uint16_t>(f->note | (f->drum ? FaceAction::KEY_DRUM : 0)), 0});
    f->note = note;
    f->drum = padsFor(s);
    emit({FaceAction::Kind::Key, static_cast<uint16_t>(note | (f->drum ? FaceAction::KEY_DRUM : 0)), 90});
  }
  void keyUp(int id) {
    if (id == octaveId) octavePressed = 0, octaveId = -1;
    KeyFinger* f = fingerOf(id);
    if (!f) return;
    if (f->note >= 0) emit({FaceAction::Kind::Key, static_cast<uint16_t>(f->note | (f->drum ? FaceAction::KEY_DRUM : 0)), 0});
    *f = KeyFinger{};
  }
  KeyFinger* fingerOf(int id) {
    for (auto& f : fingers)
      if (f.id == id) return &f;
    return nullptr;
  }
  PlacedNode* keyboardAt(int x, int y) {
    PlacedNode* n = nodeAt(x, y);
    return n && n->node->type == mc::ui::NodeType::Keyboard ? n : nullptr;
  }

  // A node's label: a track knob's the name its instrument gives it, where it has one
  static const char* labelOf(const mc::ui::Node& n, const FaceState& s) {
    if (n.bind.size() == 1 && n.bind[0].nrpn >= KNOB_NRPN && n.bind[0].nrpn < KNOB_NRPN + 8 && s.knobNames[n.bind[0].nrpn - KNOB_NRPN][0])
      return s.knobNames[n.bind[0].nrpn - KNOB_NRPN];
    return n.label.c_str();
  }

  // ---- the touch surface: what its two ways set (mc::brain::TouchMap) is its ground, a colour for each.
  // Notes are columns (up it, rows) in their pitches' colours, chords bands that lighten as they fill,
  // a value a glow of its own colour that grows its way; two of them lie over each other.

  using TouchAxis = mc::brain::TouchAxis;
  static uint32_t axisTint(TouchAxis a) {
    // round the ring so that the two of each preset are well apart
    static constexpr int16_t ANGLES[] = {-1, 40, 330, 205, 130, 165, 275, 285, 175, 90, 60, 0, 240, 320, 110, 15, 265, 75, 215, 120, -1, 300};
    static_assert(sizeof(ANGLES) / sizeof(ANGLES[0]) == static_cast<size_t>(TouchAxis::COUNT), "an axis without its colour");
    const int k = ANGLES[static_cast<size_t>(a) % (sizeof(ANGLES) / sizeof(ANGLES[0]))];
    return k < 0 ? mc::color::grey(a == TouchAxis::Off ? 0.45f : 0.78f) : mc::ui::theme::category(static_cast<float>(k));
  }
  float valueOf(uint16_t nrpn, const FaceState& s) const {
    const int i = table.indexOfNrpn(nrpn);
    return i < 0 ? 0 : s.values[i];
  }
  TouchAxis axisOf(int way, const FaceState& s) const { return static_cast<TouchAxis>(static_cast<int>(valueOf(way ? mc::brain::N_TOUCH_Y : mc::brain::N_TOUCH_X, s))); }
  mc::brain::TouchMap touchMap(const FaceState& s) const {
    using namespace mc::brain;
    auto u8 = [&](uint16_t n) { return static_cast<uint8_t>(valueOf(n, s)); };
    return TouchMap(axisOf(0, s), axisOf(1, s), s.drums, u8(N_TOUCH_OCTAVE), u8(N_TOUCH_RANGE), u8(N_TOUCH_CHORDS), u8(N_ROOT), static_cast<mc::ScaleType>(u8(N_SCALE)));
  }

  // A way's step under a finger (0 where it has none), a step's stretch of the surface, and where a value
  // lies: the outer 12 px are none and all of it, so a finger reaches both; a step's in its middle.
  static constexpr int PAD_EDGE = 12;
  static int padStep(const mc::ui::Rect& r, int way, int steps, int at) {
    if (!steps) return 0;
    constexpr int OUT = GAP / 2;  // the outer ones reach into the gap round it, so each has as much
    const int room = std::max(1, (way ? r.h : r.w) + 2 * OUT), in = (way ? r.y + r.h - 1 - at : at - r.x) + OUT;
    return std::max(0, std::min(steps - 1, in * steps / room));
  }
  static mc::ui::Rect stepBand(const mc::ui::Rect& r, int way, int steps, int k) {
    if (way) {
      const int y0 = r.h - r.h * (k + 1) / steps, y1 = r.h - r.h * k / steps;
      return {r.x, r.y + y0, r.w, y1 - y0};
    }
    const int x0 = r.w * k / steps, x1 = r.w * (k + 1) / steps;
    return {r.x + x0, r.y, x1 - x0, r.h};
  }
  static int padValue(const mc::ui::Rect& r, int way, int steps, int at) {
    if (steps) return mc::brain::TouchMap::middle(static_cast<uint8_t>(padStep(r, way, steps, at)), static_cast<uint8_t>(steps));
    const int room = std::max(1, (way ? r.h : r.w) - 2 * PAD_EDGE), in = way ? r.y + r.h - PAD_EDGE - at : at - r.x - PAD_EDGE;
    return std::max(0, std::min(127, (in * 127 + room / 2) / room));
  }
  static int padPlace(const mc::ui::Rect& r, int way, int steps, int v) {
    if (steps) {
      const auto b = stepBand(r, way, steps, mc::brain::TouchMap::stepAt(static_cast<uint8_t>(v), static_cast<uint8_t>(steps)));
      return way ? b.y + b.h / 2 : b.x + b.w / 2;
    }
    return way ? r.y + r.h - PAD_EDGE - v * (r.h - 2 * PAD_EDGE) / 127 : r.x + PAD_EDGE + v * (r.w - 2 * PAD_EDGE) / 127;
  }

  PadFinger* padFinger(int id) {
    for (auto& f : pfingers)
      if (f.id == id) return &f;
    return nullptr;
  }
  void padAsk(PadFinger& f, int x, int y, const FaceState& s) {
    mc::ui::onto(f.r, x, y);  // slid off the surface: its nearest edge
    const auto m = touchMap(s);
    const int across = padValue(f.r, 0, m.steps(0), x), up = padValue(f.r, 1, m.steps(1), y);
    if (across == f.x && up == f.y) return;
    f.x = across, f.y = up;
    padLast = static_cast<int>(&f - pfingers);
    emit({FaceAction::Kind::Touch, static_cast<uint16_t>(across << 7 | up), static_cast<float>(padLast)});
  }
  void padDown(int id, int x, int y, const FaceState& s) {
    padUp(id);
    PadFinger* f = padFinger(-1);
    const PlacedNode* n = nodeAt(x, y);
    if (!f || !n || (!touchMap(s).plays() && padFingers())) return;  // one finger sets both values
    f->id = id;
    f->r = n->r;
    padAsk(*f, x, y, s);
  }
  void padMove(int id, int x, int y, const FaceState& s) {
    PadFinger* f = padFinger(id);
    for (const auto& a : placed)
      for (const auto& n : a.nodes)
        if (f && n.node->type == mc::ui::NodeType::Touchpad) return padAsk(*f, x, y, s);  // on another page it holds what it held
  }
  void padUp(int id) {
    PadFinger* f = padFinger(id);
    if (!f) return;
    const int k = static_cast<int>(f - pfingers);
    emit({FaceAction::Kind::TouchEnd, static_cast<uint16_t>(k), 0});
    *f = PadFinger{};
    if (padLast != k) return;
    padLast = -1;
    for (int i = 0; i < FaceState::Pad::FINGERS && padLast < 0; ++i)
      if (pfingers[i].id >= 0) padLast = i;
  }
  int padFingers() const {
    int n = 0;
    for (const auto& f : pfingers) n += f.id >= 0;
    return n;
  }

  // The ground's colour at a place of the surface, 0 to 1 across and up: `lit` where its note sounds.
  uint32_t groundAt(const mc::brain::TouchMap& m, const uint32_t* tints, float u, float v, bool lit, const FaceState& s) const {
    const uint8_t vx = static_cast<uint8_t>(u * 127.9f), vy = static_cast<uint8_t>(v * 127.9f);
    uint32_t c = mc::ui::theme::well();
    if (m.plays() && m.notes.count) {
      const uint8_t note = m.noteAt(vx, vy);
      const int zone = m.zoneAt(vx, vy), way = m.y == TouchAxis::Notes;
      uint32_t own = mc::ui::theme::note(note);
      if (s.drums) own = drumColour(static_cast<uint8_t>((mc::brain::TouchMap::stepAt(way ? vy : vx, m.notes.count) + 8) % 16));
      const bool root = !s.drums && note % 12 == m.root % 12;
      float sunk = (root ? 0.74f : 0.85f) - 0.11f * (zone < 0 ? 0 : zone);
      if (lit) sunk -= 0.42f;
      c = mc::ui::theme::sunk(own, sunk < 0.2f ? 0.2f : sunk);
    }
    if (mc::brain::isValue(m.x)) c = mc::color::mix(c, tints[0], 0.55f * u);
    if (mc::brain::isValue(m.y)) c = mc::color::mix(c, tints[1], 0.55f * v);
    return c;
  }
  // The ground and the words on it, as far as they lie inside `in`.
  void drawGround(const mc::ui::Rect& r, const mc::ui::Rect& in, const mc::brain::TouchMap& m, uint32_t lit, const FaceState& s) {
    using namespace mc::brain;
    auto& d = gfx();
    d.setClipRect(in.x, in.y, in.w, in.h);
    const int nx = m.steps(0), ny = m.steps(1), cols = nx ? nx : isValue(m.x) ? 32 : 1, rows = ny ? ny : isValue(m.y) ? 12 : 1;
    const int noteWay = m.x == TouchAxis::Notes ? 0 : m.y == TouchAxis::Notes ? 1 : -1;
    for (int j = 0; j < rows; ++j) {
      const auto b = stepBand(r, 1, rows, j);
      if (!overlaps(b, in)) continue;
      for (int i = 0; i < cols; ++i) {
        const auto a = stepBand(r, 0, cols, i);
        if (!overlaps(a, in)) continue;
        const bool on = noteWay >= 0 && ((lit >> (noteWay ? j : i)) & 1u);
        const float u = nx ? (i + 0.5f) / nx : cols > 1 ? i / (cols - 1.0f) : 0, v = ny ? (j + 0.5f) / ny : rows > 1 ? j / (rows - 1.0f) : 0;
        d.fillRect(a.x, b.y, a.w, b.h, col(groundAt(m, wayTint, u, v, on, s)));
      }
    }
    // steps told apart by a line of the ground between them
    for (int i = 1; i < nx; ++i) d.fillRect(stepBand(r, 0, nx, i).x - 2, r.y, 4, r.h, col(face.look.face));
    for (int j = 1; j < ny; ++j) d.fillRect(r.x, stepBand(r, 1, ny, j - 1).y - 2, r.w, 4, col(face.look.face));
    // the motion's way
    const uint16_t soft = col(tones::QUIET);
    for (int i = 0; i < s.pad.pathN; ++i) {
      const uint8_t *a = s.pad.path[i], *b = s.pad.path[(i + 1) % s.pad.pathN];
      if (a[0] > 127) continue;
      const int ax = padPlace(r, 0, nx, a[0]), ay = padPlace(r, 1, ny, a[1]);
      const bool ends = b[0] > 127;
      const int bx = ends ? ax : padPlace(r, 0, nx, b[0]), by = ends ? ay : padPlace(r, 1, ny, b[1]);
      if (!overlaps({std::min(ax, bx) - 2, std::min(ay, by) - 2, std::abs(ax - bx) + 5, std::abs(ay - by) + 5}, in)) continue;
      if (ends) d.fillRect(ax - 2, ay - 2, 5, 5, soft);
      else d.drawLine(ax, ay, bx, by, soft), d.drawLine(ax, ay + 1, bx, by + 1, soft);
    }
    // each way's names: its steps', or the value's at the end where it is most
    auto say = [&](const char* t, int x, int y, int room, int px, uint32_t rgb, decltype(middle_center) at) {
      if (!overlaps({x - room, y - px, 2 * room, 2 * px}, in)) return;
      d.setTextDatum(at);
      d.setTextColor(col(rgb), col(rgb));
      fit(t, x, y, room, px);
    };
    const uint32_t ink = face.look.ink;
    for (int way = 0; way < 2; ++way) {
      const TouchAxis a = way ? m.y : m.x;
      if (a == TouchAxis::Notes || a == TouchAxis::Chords) {
        const int n = m.steps(way);
        for (int k = 0; k < n; ++k) {
          const auto b = stepBand(r, way, n, k);
          char name[12];
          if (a == TouchAxis::Chords) std::snprintf(name, sizeof(name), "%s", s.drums ? "" : mc::keys::CHORDS[static_cast<uint8_t>(m.kind) % 3][k].name);
          else if (s.drums) std::snprintf(name, sizeof(name), "%s", mc::gm::DRUM_PAD_NAMES[(k + 8) % 16]);
          else noteName(m.notes.notes[k], name, sizeof(name));
          const bool root = a == TouchAxis::Chords || (!s.drums && m.notes.notes[k] % 12 == m.root % 12);
          if (way) say(name, r.x + 12, nx ? b.y + 16 : b.y + b.h / 2, 90, 18, root ? ink : tones::QUIET, middle_left);
          else say(name, b.x + b.w / 2, r.y + r.h - 18, b.w - 8, 18, root ? ink : tones::QUIET, middle_center);
        }
        continue;
      }
      if (a == TouchAxis::Off) continue;
      const uint32_t rgb = mc::color::mix(wayTint[way], ink, 0.55f);
      if (a == TouchAxis::Roll) {
        for (int q = 0; q < 4; ++q) {
          if (way) say(TOUCH_ROLLS[q], r.x + 12, padPlace(r, 1, 0, q * 32 + 16), 90, 18, rgb, middle_left);
          else say(TOUCH_ROLLS[q], padPlace(r, 0, 0, q * 32 + 16), r.y + r.h - 18, 120, 18, rgb, middle_center);
        }
        continue;
      }
      const char* name = TOUCH_AXES[static_cast<int>(a)];
      if (way) {
        d.fillTriangle(r.x + 12, r.y + 26, r.x + 28, r.y + 26, r.x + 20, r.y + 12, col(rgb));
        say(name, r.x + 36, r.y + 20, 190, 18, rgb, middle_left);
      } else {
        const int x1 = r.x + r.w, y1 = r.y + r.h;
        d.fillTriangle(x1 - 26, y1 - 28, x1 - 26, y1 - 12, x1 - 12, y1 - 20, col(rgb));
        say(name, x1 - 36, y1 - 20, 190, 18, rgb, middle_right);
      }
    }
    if (m.x == TouchAxis::Off && m.y == TouchAxis::Off) say("Choose what each way sets", r.x + r.w / 2, r.y + r.h / 2, 400, 24, tones::QUIET, middle_center);
    d.clearClipRect();
  }

  // The surface: its ground where it changed (a note sounding lights its step), and over it a ring at each
  // finger and each note Hold keeps, a line through each value in its way's colour and a tick at the edge
  // where it goes back to, and what the finger that moved last plays and sets, clear of it. True when
  // anything was drawn.
  bool drawPad(PlacedNode& n, const FaceState& s) {
    using namespace mc::brain;
    auto& d = gfx();
    const auto& r = n.r;
    const auto m = touchMap(s);
    const int steps[2] = {m.steps(0), m.steps(1)};
    const int noteWay = m.x == TouchAxis::Notes ? 0 : m.y == TouchAxis::Notes ? 1 : -1;
    uint32_t ground = mix(mix(mix(mix(2166136261u, static_cast<uint32_t>(m.x) | static_cast<uint32_t>(m.y) << 8), s.drums | m.root << 1), static_cast<uint32_t>(m.kind)), m.notes.count);
    for (int i = 0; i < m.notes.count; ++i) ground = mix(ground, m.notes.notes[i]);
    for (int i = 0; i < s.pad.pathN; ++i) ground = mix(ground, s.pad.path[i][0] << 8 | s.pad.path[i][1]);
    ground = mix(ground, s.pad.pathN);
    uint32_t lit = 0;
    const StepView* playing = lightingStep(s);
    if (noteWay >= 0)
      for (int i = 0; i < m.notes.count; ++i)
        if (s.keyHeld(m.notes.notes[i]) || (playing && (playing->flags & StepView::ACTIVE) && playing->sounds(m.notes.notes[i]))) lit |= 1u << i;
    const PadFinger* f = padLast >= 0 && pfingers[padLast].id >= 0 ? &pfingers[padLast] : nullptr;
    const bool on = f || s.pad.on;
    const int at[2] = {f ? f->x : s.pad.at[0], f ? f->y : s.pad.at[1]};
    uint32_t over = mix(mix(2166136261u, on | (f != nullptr) << 1), s.pad.channel);
    if (on) over = mix(mix(over, at[0] + 1), at[1] + 1);
    for (int i = 0; i < 2; ++i) over = mix(mix(over, s.pad.home[i]), s.pad.reaches[i]);
    for (int i = 0; i < FaceState::Pad::FINGERS; ++i)
      over = mix(mix(over, pfingers[i].id >= 0 ? pfingers[i].x << 7 | pfingers[i].y : 0xFFFF), s.pad.held[i][0] << 8 | s.pad.held[i][1]);
    const bool all = full || n.drawn != 0 || ground != padGround;  // `drawn` changed under it (uncover)
    if (!all && lit == padLit && over == padOver) return false;
    n.drawn = 0;
    if (all) {
      drawGround(r, r, m, lit, s);
      if (!full) dirty.push_back(r);
    } else {
      for (int i = 0; i < overN; ++i) drawGround(r, overs[i], m, lit, s), dirty.push_back(overs[i]);
      for (int i = 0; i < m.notes.count; ++i)
        if (((lit ^ padLit) >> i) & 1u) {
          const auto b = stepBand(r, noteWay, m.notes.count, i);
          drawGround(r, b, m, lit, s);
          dirty.push_back(b);
        }
    }
    padGround = ground, padLit = lit, padOver = over;
    overN = 0;
    auto covers = [&](mc::ui::Rect a) {
      const int x1 = std::min(a.x + a.w, r.x + r.w), y1 = std::min(a.y + a.h, r.y + r.h);
      a.x = std::max(a.x, r.x), a.y = std::max(a.y, r.y);
      a.w = x1 - a.x, a.h = y1 - a.y;
      if (a.w <= 0 || a.h <= 0 || overN >= OVER_MAX) return;
      overs[overN++] = a;
      if (!all) dirty.push_back(a);
    };
    const uint16_t ink = col(face.look.ink), quiet = col(tones::QUIET);
    const int px = padPlace(r, 0, steps[0], at[0]), py = padPlace(r, 1, steps[1], at[1]);
    for (int way = 0; way < 2; ++way) {
      const TouchAxis a = way ? m.y : m.x;
      if (!isValue(a)) continue;
      const uint16_t line = col(mc::color::mix(wayTint[way], face.look.ink, f ? 0.6f : 0.3f)), mark = col(mc::color::mix(wayTint[way], face.look.ink, 0.35f));
      const int h = padPlace(r, way, 0, s.pad.home[way]);
      if (way) d.fillTriangle(r.x, h - 9, r.x, h + 9, r.x + 14, h, mark), covers({r.x, h - 9, 15, 19});
      else d.fillTriangle(h - 9, r.y + r.h - 1, h + 9, r.y + r.h - 1, h, r.y + r.h - 15, mark), covers({h - 9, r.y + r.h - 15, 19, 15});
      if (!on) continue;
      const mc::ui::Rect l = way ? mc::ui::Rect{r.x, py - 1, r.w, 3} : mc::ui::Rect{px - 1, r.y, 3, r.h};
      d.fillRect(l.x, l.y, l.w, l.h, line);
      covers(l);
    }
    const int room = std::min(steps[0] ? r.w / steps[0] : r.w, steps[1] ? r.h / steps[1] : r.h), rad = std::max(12, std::min(26, room / 2 - 6));
    auto ring = [&](int x, int y, uint16_t c) {
      x = std::max(r.x + rad + 2, std::min(r.x + r.w - rad - 3, x)), y = std::max(r.y + rad + 2, std::min(r.y + r.h - rad - 3, y));
      for (int w = 0; w < 4; ++w) d.drawCircle(x, y, rad - w, c);
      d.fillCircle(x, y, 6, c);
      covers({x - rad - 1, y - rad - 1, 2 * rad + 3, 2 * rad + 3});
    };
    for (int i = 0; i < FaceState::Pad::FINGERS; ++i) {
      const auto& p = pfingers[i];
      if (p.id >= 0) ring(padPlace(r, 0, steps[0], p.x), padPlace(r, 1, steps[1], p.y), ink);
      else if (s.pad.held[i][0] < 128) ring(padPlace(r, 0, steps[0], s.pad.held[i][0]), padPlace(r, 1, steps[1], s.pad.held[i][1]), quiet);
    }
    if (on && !f) ring(px, py, quiet);
    if (!on) return true;
    // what it plays and sets, clear of the finger
    char words[2][48] = {"", ""};
    uint32_t tint[2] = {face.look.ink, face.look.ink};
    int rows = 0;
    if (m.plays() && m.notes.count) {
      uint8_t notes[mc::keys::CHORD_NOTES];
      const uint8_t count = m.at(static_cast<uint8_t>(at[0]), static_cast<uint8_t>(at[1]), notes);
      const int zone = m.zoneAt(static_cast<uint8_t>(at[0]), static_cast<uint8_t>(at[1]));
      if (s.drums) {
        const int way = m.y == TouchAxis::Notes, k = noteWay < 0 ? 0 : TouchMap::stepAt(static_cast<uint8_t>(at[way]), m.notes.count);
        std::snprintf(words[0], sizeof(words[0]), "%s", mc::gm::DRUM_PAD_NAMES[(k + 8) % 16]);
      } else {
        char name[8];
        noteName(m.noteAt(static_cast<uint8_t>(at[0]), static_cast<uint8_t>(at[1])), name, sizeof(name));
        std::snprintf(words[0], sizeof(words[0]), zone < 0 ? "%s" : "%s %s", name, zone < 0 ? "" : mc::keys::CHORDS[static_cast<uint8_t>(m.kind) % 3][zone].name);
        if (zone >= 0 && noteWay >= 0)  // its notes, where no value has the line
          for (uint8_t i = 0; i < count; ++i) {
            noteName(notes[i], name, sizeof(name));
            const size_t have = std::strlen(words[1]);
            std::snprintf(words[1] + have, sizeof(words[1]) - have, i ? "  %s" : "%s", name);
          }
      }
      rows = words[1][0] ? 2 : 1;
    }
    for (int way = 0; way < 2 && rows < 2; ++way) {
      const TouchAxis a = way ? m.y : m.x;
      if (!isValue(a)) continue;
      tint[rows] = s.pad.reaches[way] ? mc::color::mix(wayTint[way], face.look.ink, 0.45f) : tones::QUIET;
      valueWords(a, at[way], s, way, words[rows], sizeof(words[rows]));
      ++rows;
    }
    if (!rows) return true;
    const int w = 250, h = 8 + 32 * rows, off = 44;
    auto b = mc::ui::inside({px - w / 2, py - off - h, w, h}, r);
    if (py - off - h < r.y) b.x = px - off - w >= r.x ? px - off - w : px + off, b.y = std::max(r.y + 4, py - h / 2);  // no room above: beside it
    const uint16_t well = col(mc::ui::theme::well());
    d.fillRoundRect(b.x, b.y, b.w, b.h, 8, well);
    d.drawRoundRect(b.x, b.y, b.w, b.h, 8, col(face.look.line));
    d.setTextDatum(middle_center);
    for (int i = 0; i < rows; ++i) {
      d.setTextColor(col(tint[i]), well);
      fit(words[i], b.x + b.w / 2, b.y + 20 + i * 32, b.w - 16, 24, 12);
    }
    covers(b);
    return true;
  }
  static void valueWords(TouchAxis a, int v, const FaceState& s, int way, char* out, size_t n) {
    const char* name = mc::brain::TOUCH_AXES[static_cast<int>(a)];
    if (a == TouchAxis::Roll) std::snprintf(out, n, "Roll %s", mc::brain::TOUCH_ROLLS[mc::brain::touchRoll(static_cast<uint8_t>(v))]);
    else if (!s.pad.reaches[way]) std::snprintf(out, n, a == TouchAxis::Macro1 || a == TouchAxis::Macro2 ? "%s: external tracks only" : a == TouchAxis::Volume ? "%s: muted" : "%s: no FX track", name);
    else if (a == TouchAxis::Aux1 || a == TouchAxis::Aux2) std::snprintf(out, n, "Ch %u %s %d", s.pad.channel + 1u, name, v);
    else if (a == TouchAxis::Pan && v != 64) std::snprintf(out, n, "Pan %c%d", v < 64 ? 'L' : 'R', v < 64 ? 64 - v : v - 64);
    else if (a == TouchAxis::Pan) std::snprintf(out, n, "Pan C");
    else std::snprintf(out, n, "%s %d", name, v);
  }

  // ---- magnify: the control a finger works on, large while it does (how, by its node: magnify.h), and
  // gone when the finger lifts. A ring lies round the finger; a track is the very way the finger slides
  // (mc::ui::Slide), so both its ends are where the finger can reach them; words stand clear of the
  // finger: a step's note and gate, an encoder's or a lock's value.

  enum class HelperKind : uint8_t { None, Ring, Track, Words, Step };
  struct Helper {
    HelperKind kind = HelperKind::None;
    mc::ui::Rect r{0, 0, 0, 0};
    int mid = 0;            // a track's middle, across it
    bool wordsFirst = true; // a track's words above it, or left of it
    int lock = -1;          // the lock of a step's details turned, instead of a control
  };
  static constexpr uint32_t HELPER_MS = 150;  // a tap shows none
  static constexpr int WORDS_W = 360, WORDS_H = 180;
  static bool same(const mc::ui::Rect& a, const mc::ui::Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
  static bool overlaps(const mc::ui::Rect& a, const mc::ui::Rect& b) {
    return a.w > 0 && b.w > 0 && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
  }
  Helper helperWanted(const FaceState& s) const {
    Helper h;
    if (detailsDrawn)
      for (const auto& f : dfingers)
        if (f.id >= 0 && f.enc >= 0 && f.turning) {
          h.kind = HelperKind::Words;
          h.lock = f.enc;
          h.r = mc::ui::clearOf(f.x0, f.y0, WORDS_W, WORDS_H, bounds);
          return h;
        }
    if (!target || !press.isDown()) return h;
    const auto& n = *target->node;
    // a track's key waits for its hold, so choosing a track slowly shows nothing
    const bool shown = press.dragged() || (n.type == mc::ui::NodeType::Tracks ? press.held() : millis() - pressMs >= HELPER_MS);
    const int sx = press.startX(), sy = press.startY();
    switch (mc::ui::magnifyOf(n)) {
      case mc::ui::Magnify::Ring:
        if (!shown || dragIndex < 0) return h;
        h.kind = HelperKind::Ring;
        h.r = mc::ui::inside({sx - 150, sy - 215, 300, 330}, bounds);  // the ring's middle under the finger
        return h;
      case mc::ui::Magnify::Track:
        if (!shown || dragIndex < 0) return h;
        return trackHelper(sx, sy);
      case mc::ui::Magnify::Words:
        if (n.type == mc::ui::NodeType::Steps) {
          if (!press.dragged() || heldStep < 0 || !stepDragAxis) return h;
          h.kind = HelperKind::Step;
        } else {
          // a tap on a spinner or a segment shows none, a hold that steps it does
          if (!press.dragged() && !(spin && press.held())) return h;
          if (n.type == mc::ui::NodeType::Encoder && !encValue(n, s)) return h;
          h.kind = HelperKind::Words;
        }
        h.r = mc::ui::clearOf(sx, sy, WORDS_W, WORDS_H, bounds);
        return h;
      default: return h;
    }
  }
  // The magnified track: along the way the finger slides, from the value's one end to its other (as
  // far as the screen shows them), its words on the side with room.
  static constexpr int TRACK_W = 72, TRACK_PAD = 16, TRACK_END = 34, TRACK_WORDS = 56, TRACK_ASIDE = 170;
  Helper trackHelper(int sx, int sy) const {
    Helper h;
    h.kind = HelperKind::Track;
    const auto& c = table.at(static_cast<uint16_t>(dragIndex));
    const bool across = slide.across();
    const int a = std::min(slide.where(c.lo), slide.where(c.hi)) - TRACK_END, b = std::max(slide.where(c.lo), slide.where(c.hi)) + TRACK_END;
    const int thick = TRACK_W + 2 * TRACK_PAD;
    if (across) {
      const int x0 = std::max(bounds.x + 4, a), x1 = std::min(bounds.x + bounds.w - 4, b), w = std::max(320, x1 - x0);
      h.mid = std::max(bounds.y + 4 + thick / 2, std::min(sy, bounds.y + bounds.h - 4 - thick / 2));
      h.wordsFirst = h.mid - thick / 2 - TRACK_WORDS >= bounds.y + 4;
      h.r = mc::ui::inside({x0, h.mid - thick / 2 - (h.wordsFirst ? TRACK_WORDS : 0), w, thick + TRACK_WORDS}, bounds);
    } else {
      const int y0 = std::max(bounds.y + 4, a), y1 = std::min(bounds.y + bounds.h - 4, b), ht = std::max(160, y1 - y0);
      h.mid = std::max(bounds.x + 4 + thick / 2, std::min(sx, bounds.x + bounds.w - 4 - thick / 2));
      h.wordsFirst = h.mid + thick / 2 + TRACK_ASIDE > bounds.x + bounds.w - 4;  // right of it, else left
      h.r = mc::ui::inside({h.mid - thick / 2 - (h.wordsFirst ? TRACK_ASIDE : 0), y0, thick + TRACK_ASIDE, ht}, bounds);
    }
    return h;
  }
  // An encoder's value as the controller's screen says it, nullptr when it turns nothing now.
  static const char* encValue(const mc::ui::Node& n, const FaceState& s) {
    const int b = encBank(n);
    return b < 0 || (b == ENC_STEP && s.step == 0xFF) ? nullptr : s.enc[b][n.enc & 7];
  }
  uint32_t helperKey(const Helper& h, const FaceState& s) const {
    uint32_t k = mix(mix(2166136261u, static_cast<uint32_t>(h.kind)), static_cast<uint32_t>(h.r.x) | static_cast<uint32_t>(h.r.y) << 16);
    if (h.lock >= 0) return mixText(mix(k, h.lock), s.enc[ENC_STEP][h.lock & 7]);
    k = mix(k, stateKey(*target, s));
    if (h.kind == HelperKind::Track) k = mix(k, static_cast<uint32_t>(slide.where(shownValue())));
    return mix(k, static_cast<uint32_t>(press.dragged()) << 16 | static_cast<uint32_t>(holdShown(*target) * 12) | static_cast<uint32_t>(stepDragAxis) << 8);
  }
  // The value under the finger, as it will be sent.
  float shownValue() const {
    if (dragIndex < 0) return slide.value();
    return table.at(static_cast<uint16_t>(dragIndex)).type == mc::CtlType::Float ? slide.value() : std::round(slide.value());
  }
  // What the helper covered drawn again: the face's ground, the frames and every control under it.
  void uncover(const mc::ui::Rect& r) {
    auto& d = gfx();
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    for (auto& a : placed) {
      if (!overlaps(a.r, r)) continue;
      a.stale = true;
      for (auto& n : a.nodes)
        if (overlaps(n.r, r)) n.drawn = ~n.drawn;
    }
    dirty.push_back(r);
    helperDrawn = false;
  }

  void drawHelper(const Helper& h, const FaceState& s) {
    auto& d = gfx();
    const auto& r = h.r;
    static const mc::ui::Node NONE;
    const auto& n = h.lock >= 0 ? NONE : *target->node;
    const int track = h.lock < 0 && n.type == mc::ui::NodeType::Tracks ? std::max(0, pressCell) : -1;  // its volume slid
    const uint32_t tint = track >= 0 ? tones::route(s.tracks[track].route) : tintOf(n);
    const uint16_t bg = col(tones::WELL), ink = col(face.look.ink), acc = col(tint), line = col(face.look.line);
    d.fillRoundRect(r.x, r.y, r.w, r.h, 18, bg);
    d.drawRoundRect(r.x, r.y, r.w, r.h, 18, acc);
    d.drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 17, acc);
    // its name and its value
    char val[32], label[40];
    std::snprintf(label, sizeof(label), "%s", h.lock >= 0 ? LOCK_NAMES[h.lock & 7] : n.label.c_str());
    if (track >= 0) {
      // held and not slid yet: what letting go does
      const int m = holdControl(n, track);
      if (press.dragged() || m < 0) std::snprintf(label, sizeof(label), "%s vol", s.tracks[track].label);
      else std::snprintf(label, sizeof(label), "Let go: %s%s", s.values[m] >= 0.5f ? "un" : "", holdOf(n).c_str());
    }
    const int i = h.lock >= 0 ? -1 : track >= 0 ? dragIndex : indexOf(n, s);
    if (h.lock >= 0) std::snprintf(val, sizeof(val), "%s", s.enc[ENC_STEP][h.lock & 7]);
    else if (n.type == mc::ui::NodeType::Encoder) std::snprintf(val, sizeof(val), "%s", encValue(n, s));
    else valueText(n, i, s, val, sizeof(val));
    d.setTextDatum(top_center);
    d.setTextColor(col(tones::SOFT), bg);
    if (h.kind == HelperKind::Ring) {
      fit(label, r.x + r.w / 2, r.y + 14, r.w - 24, 24, 18);
      d.setTextColor(ink, bg);
      fit(val, r.x + r.w / 2, r.y + 44, r.w - 24, 40, 24);
      const int cx = r.x + r.w / 2, cy = r.y + 215, rad = 100;
      const float v = norm(i, s);
      d.fillArc(cx, cy, rad, rad - 22, 135, 405, line);
      if (bipolar(n, i)) {
        const float a = 135 + 270 * v;
        if (std::fabs(a - 270) >= 1) d.fillArc(cx, cy, rad, rad - 22, std::min(a, 270.0f), std::max(a, 270.0f), acc);
        d.fillRect(cx - 2, cy - rad - 4, 4, 10, ink);
      } else if (v > 0) {
        d.fillArc(cx, cy, rad, rad - 22, 135, 135 + 270 * v, acc);
      }
      // where the value is: a dot on the ring
      const float a = (135 + 270 * v) * 3.14159265f / 180;
      d.fillCircle(cx + static_cast<int>(std::cos(a) * (rad - 11)), cy + static_cast<int>(std::sin(a) * (rad - 11)), 14, ink);
      d.setTextDatum(bottom_center);
      d.setTextColor(col(tones::QUIET), bg);
      fit("up or right: more", cx, r.y + r.h - 6, r.w - 24, 18, 12);
    } else if (h.kind == HelperKind::Track) {
      drawTrack(h, label, val, tint);
    } else if (h.kind == HelperKind::Words) {
      fit(label, r.x + r.w / 2, r.y + 16, r.w - 24, 24, 18);
      d.setTextColor(ink, bg);
      fit(val, r.x + r.w / 2, r.y + 62, r.w - 24, 40, 24);
      d.setTextColor(col(tones::QUIET), bg);
      d.setTextDatum(bottom_center);
      if (n.view != "segments") fit("up or right: more", r.x + r.w / 2, r.y + r.h - 12, r.w - 24, 18, 12);
    } else if (h.kind == HelperKind::Step) {
      const auto& v = s.stepViews[heldStep & 31];
      std::snprintf(label, sizeof(label), "Step %d", heldStep + 1);
      fit(label, r.x + r.w / 2, r.y + 12, r.w - 24, 18, 12);
      // the step's note (a drum step's velocity) big, its gate under it; the way the finger moves lit
      if (s.drums) std::snprintf(val, sizeof(val), "Vel %u", v.vel);
      else noteName(v.note, val, sizeof(val));
      if (!s.drums && v.notes > 1) {
        const size_t len = std::strlen(val);
        std::snprintf(val + len, sizeof(val) - len, " +%u", v.notes - 1u);
      }
      d.setTextColor(stepDragAxis == 2 ? acc : ink, bg);
      fit(val, r.x + r.w / 2, r.y + 38, r.w - 24, 40, 24);
      gateText(v, label, sizeof(label));
      d.setTextColor(stepDragAxis == 1 ? acc : ink, bg);
      fit(label, r.x + r.w / 2, r.y + 92, r.w - 24, 24, 18);
      d.setTextColor(col(tones::QUIET), bg);
      d.setTextDatum(bottom_center);
      fit(s.drums ? "left, right: gate and ties   up, down: velocity" : "left, right: gate and ties   up, down: note", r.x + r.w / 2,
          r.y + r.h - 12, r.w - 24, 18, 12);
    }
    const float p = h.lock >= 0 ? 0 : holdShown(*target);
    if (p > 0 && h.kind == HelperKind::Ring) {
      d.fillRoundRect(r.x + 30, r.y + r.h - 34, r.w - 60, 6, 3, line);
      d.fillRoundRect(r.x + 30, r.y + r.h - 34, static_cast<int>((r.w - 60) * p), 6, 3, ink);
    }
  }
  // The magnified track's inside: the way the finger slides, filled up to the value, a notch at its
  // default, the cap under the finger; its words away from the hand.
  void drawTrack(const Helper& h, const char* label, const char* val, uint32_t tint) {
    auto& d = gfx();
    const auto& r = h.r;
    const auto& c = table.at(static_cast<uint16_t>(dragIndex));
    const bool across = slide.across();
    const uint16_t bg = col(tones::WELL), ink = col(face.look.ink), acc = col(tint), line = col(face.look.line);
    const int r0 = (across ? r.x : r.y) + 12, r1 = (across ? r.x + r.w : r.y + r.h) - 12;
    auto at = [&](float v) { return std::max(r0, std::min(r1, slide.where(v))); };
    const int lo = at(c.lo), hi = at(c.hi), cap = at(shownValue()), def = at(c.def), t0 = h.mid - TRACK_W / 2;
    // `from` to `to` along the track, the whole of its width or less
    auto bar = [&](int from, int to, int inset, int round, uint16_t colour) {
      const int a = std::min(from, to), len = std::abs(to - from), w = TRACK_W - 2 * inset;
      if (len < 1) return;
      if (across) d.fillRoundRect(a, t0 + inset, len, w, std::min(round, len / 2), colour);
      else d.fillRoundRect(t0 + inset, a, w, len, std::min(round, len / 2), colour);
    };
    const int out = across ? 12 : -12;  // the track a little past its ends, so the cap at one is on it
    bar(lo - out, hi + out, 0, 12, line);
    bar(lo - out, cap, 0, 12, acc);
    bar(def - 1, def + 2, 0, 0, col(tones::QUIET));
    bar(cap - 7, cap + 7, -8, 6, ink);
    if (across) {
      // at the end of the box away from the finger
      const bool right = press.startX() < r.x + r.w / 2;
      const int y = h.wordsFirst ? r.y + 8 + 24 : r.y + r.h - 8 - 24, x = right ? r.x + r.w - 24 : r.x + 24;
      d.setTextDatum(right ? middle_right : middle_left);
      d.setTextColor(ink, bg);
      fit(val, x, y, r.w / 2 - 30, 40, 24);
      const int vw = d.textWidth(val) + 18;
      d.setTextColor(col(tones::SOFT), bg);
      fit(label, right ? x - vw : x + vw, y, r.w - 60 - vw, 24, 18);
    } else {
      const int x = h.wordsFirst ? r.x + TRACK_ASIDE / 2 + 8 : r.x + r.w - TRACK_ASIDE / 2 - 8;
      d.setTextDatum(top_center);
      d.setTextColor(col(tones::SOFT), bg);
      fit(label, x, r.y + 20, TRACK_ASIDE - 16, 24, 18);
      d.setTextColor(ink, bg);
      fit(val, x, r.y + 54, TRACK_ASIDE - 16, 40, 24);
    }
  }
  static void gateText(const StepView& v, char* out, size_t n) {
    if (v.tie > 1) std::snprintf(out, n, "Tied over %u steps", v.tie);
    else if (v.gate >= 100) std::snprintf(out, n, "Legato");
    else std::snprintf(out, n, "Gate %u%%", v.gate);
  }

  // ---- a step's details: over the controls below the steps, when a step was held and let go
  // without its notes toggled, until DETAILS_MS (brain_mode.h) pass with nothing done to it. Its notes
  // on keys of their own (a drum step's on the drum pads), a key toggling its note as the keys do
  // while a step is edited; beside them two rows of cells, each as large as a finger needs: its locks as
  // the controller's held-step encoders, slid up or right for more; its name, its locks or the whole step
  // cleared, Done. Its name is its switch: on or off, keeping what it holds; off, all of it is shown
  // grey and can still be set. While they show, a tap on another step opens that one's, a tap on this
  // one switches it, and a step slid or held is opened too. The time left a line along the top.

  static constexpr const char* LOCK_NAMES[8] = {"Pitch", "Velocity", "Gate", "Prob", "Cutoff", "Reso", "FX send", "Ratchet"};
  static constexpr const char* DETAIL_BUTTONS[3][2] = {{"Done", ""}, {"Clear", "step"}, {"Clear", "locks"}};

  const PlacedNode* stepsNode() const {
    for (const auto& a : placed)
      for (const auto& n : a.nodes)
        if (n.node->type == mc::ui::NodeType::Steps) return &n;
    return nullptr;
  }
  bool detailsWanted(const FaceState& s) const { return s.step < 32 && !s.stepHeld && stepsNode(); }
  // below the steps, to the bottom of their panel
  mc::ui::Rect detailsArea() const {
    const PlacedNode* n = stepsNode();
    if (!n) return {0, 0, 0, 0};
    int bottom = n->r.y + n->r.h;
    for (const auto& a : placed)
      for (const auto& pn : a.nodes)
        if (&pn == n) bottom = a.r.y + a.r.h - PAD;
    const int top = n->r.y + n->r.h + GAP;
    return {n->r.x, top, n->r.w, std::max(0, bottom - top)};
  }
  // the keys' reach: two octaves from the C below the step's lowest note (three when it spans more)
  void openDetails(const FaceState& s) {
    const bool from = detailsFor >= 0;
    detailsFor = s.step;
    const auto& v = s.stepViews[s.step & 31];
    if (!v.chord) {
      // nothing in it: the keys stay where the step before had them
      if (!from) detailsLo = 48, detailsHi = 71;
      return;
    }
    detailsLo = v.chordNotes[0] / 12 * 12;
    detailsHi = detailsLo + 23;
    if (v.chordNotes[v.chord - 1] > detailsHi) detailsHi = detailsLo + 35;
    if (detailsHi > 127) detailsHi = 127, detailsLo = 127 - 35;
  }

  struct DetailsLayout {
    mc::ui::Rect keys, cells;
    // two rows of six: the locks' four by two, then its name and Done over the two that clear
    mc::ui::Rect cell(int col, int row) const {
      const int w = (cells.w - 5 * 6) / 6, h = (cells.h - 6) / 2;
      return {cells.x + col * (w + 6), cells.y + row * (h + 6), w, h};
    }
    mc::ui::Rect lock(int k) const { return cell(k % 4, k / 4); }
    // Done, Clear step, Clear locks, and its name, which switches it
    mc::ui::Rect button(int b) const { return b == 0 ? cell(5, 0) : b == 3 ? cell(4, 0) : cell(3 + b, 1); }
  };
  DetailsLayout detailsLayout() const {
    const auto& r = detailsRect;
    const mc::ui::Rect in{r.x + 10, r.y + 10, r.w - 20, r.h - 20};
    DetailsLayout l;
    l.keys = {in.x, in.y, in.w * 57 / 100, in.h};
    const int x = l.keys.x + l.keys.w + 12;
    l.cells = {x, in.y, in.x + in.w - x, in.h};
    return l;
  }
  // What a finger at (x, y) on the details means: a button (0 to 2, its switch 3), a lock (10 on), a key's note
  // (100 on), -1 for nothing.
  int detailsCell(int x, int y, const FaceState& s) const {
    const auto l = detailsLayout();
    if (x < l.cells.x - 6) {
      mc::ui::onto(l.keys, x, y);
      const int note = detailsNoteAt(l.keys, x, y, s);
      return note < 0 ? -1 : 100 + note;
    }
    const int k = mc::ui::nearest(12, [&](int i) { return i < 8 ? l.lock(i) : l.button(i - 8); }, x, y, 14);
    return k < 0 ? -1 : k < 8 ? 10 + k : k - 8;
  }
  // The note under (x, y) on the details' keys (a drum pad's on a drum track); -1 for none.
  int detailsNoteAt(const mc::ui::Rect& kr, int x, int y, const FaceState& s) const {
    if (s.drums) {
      const int l = cellOf(16, [&](int k) { return padCell(kr, k); }, x, y);
      return l < 0 ? -1 : mc::gm::DRUM_PAD_NOTES[l];
    }
    const int whites = whiteCount(detailsLo, detailsHi);
    if (!whites || !kr.contains(x, y)) return -1;
    const float ww = static_cast<float>(kr.w) / whites;
    const int wi = static_cast<int>((x - kr.x) / ww);
    int note = detailsLo, seen = -1;
    for (; note <= detailsHi; ++note)
      if (!isBlack(note) && ++seen == wi) break;
    if (note > detailsHi) return -1;
    if (y < kr.y + kr.h * 3 / 5) {
      const float within = (x - kr.x) / ww - wi;
      if (within < 0.3f && note - 1 >= detailsLo && isBlack(note - 1)) return note - 1;
      if (within > 0.7f && note + 1 <= detailsHi && isBlack(note + 1)) return note + 1;
    }
    return note;
  }
  bool detailsFingerOn(int note) const {
    for (const auto& f : dfingers)
      if (f.id >= 0 && f.note == note) return true;
    return false;
  }

  uint32_t detailsKey(const FaceState& s) const {
    const auto& v = s.stepViews[s.step & 31];
    uint32_t h = mix(mix(mix(mix(2166136261u, s.step), s.stepLeft), s.drums), detailsLo | detailsHi << 8);
    h = mix(mix(h, v.flags | v.vel << 8 | v.gate << 16), v.tie);
    for (uint8_t k = 0; k < v.chord; ++k) h = mix(h, v.chordNotes[k]);
    for (const auto& e : s.enc[ENC_STEP]) h = mixText(h, e);
    for (const auto& f : dfingers) h = mix(h, static_cast<uint32_t>(f.note + 1) | static_cast<uint32_t>(f.enc + 1) << 8 | static_cast<uint32_t>(f.button + 1) << 12);
    for (uint8_t n = 0; n < 128; ++n)
      if (s.keyHeld(n)) h = mix(h, n);
    return h;
  }

  void drawDetails(const FaceState& s) {
    auto& d = gfx();
    const auto& r = detailsRect;
    const auto l = detailsLayout();
    const auto& v = s.stepViews[s.step & 31];
    const uint32_t tint = accent();
    const uint16_t bg = col(tones::WELL), ink = col(face.look.ink), key = col(face.look.key);
    d.fillRect(r.x, r.y, r.w, r.h, col(face.look.face));
    d.fillRoundRect(r.x, r.y, r.w, r.h, 14, bg);
    d.drawRoundRect(r.x, r.y, r.w, r.h, 14, col(tint));
    d.drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 13, col(tint));
    // the time they have left
    d.fillRect(r.x + 14, r.y + 4, r.w - 28, 3, col(tones::LINE));
    d.fillRect(r.x + 14, r.y + 4, (r.w - 28) * s.stepLeft / 10, 3, col(tint));
    // its name, its switch: lit while the step is on
    char buf[24];
    const bool playsOn = v.flags & StepView::ACTIVE;
    {
      const auto b = l.button(3);
      const uint16_t fill = playsOn ? col(deep(tint, 60)) : key;
      d.fillRoundRect(b.x, b.y, b.w, b.h, 8, fill);
      d.fillRoundRect(b.x + b.w / 2 - 18, b.y + 8, 36, 6, 3, playsOn ? col(tint) : col(tones::LINE));
      d.setTextDatum(middle_center);
      d.setTextColor(playsOn ? ink : col(tones::SOFT), fill);
      std::snprintf(buf, sizeof(buf), "Step %u", s.step + 1u);
      fit(buf, b.x + b.w / 2, b.y + b.h / 2 - 8, b.w - 8, 18, 12);
      fit(playsOn ? "On" : v.chord ? "Off" : "Rest", b.x + b.w / 2, b.y + b.h / 2 + 14, b.w - 8, 18, 12);
    }
    // Done, Clear step, Clear locks
    for (int i = 0; i < 3; ++i) {
      const auto b = l.button(i);
      bool pressed = false;
      for (const auto& f : dfingers) pressed = pressed || (f.id >= 0 && f.button == i);
      const uint32_t on = i == 0 ? tint : tones::WARN;
      const uint16_t fill = pressed ? col(on) : key;
      d.fillRoundRect(b.x, b.y, b.w, b.h, 8, fill);
      if (i > 0 && !pressed) d.drawRoundRect(b.x, b.y, b.w, b.h, 8, col(mc::ui::theme::sunk(tones::WARN, 0.4f)));
      d.setTextColor(pressed ? col(face.look.face) : ink, fill);
      const bool two = DETAIL_BUTTONS[i][1][0];
      fit(DETAIL_BUTTONS[i][0], b.x + b.w / 2, b.y + b.h / 2 - (two ? 11 : 0), b.w - 8, 18, 12);
      if (two) fit(DETAIL_BUTTONS[i][1], b.x + b.w / 2, b.y + b.h / 2 + 11, b.w - 8, 18, 12);
    }
    // its notes on keys (a drum step's drums on pads): a key lit is a note it plays
    const auto& kr = l.keys;
    if (s.drums) {
      d.setTextDatum(middle_center);
      for (int ln = 0; ln < 16; ++ln) {
        const auto c = padCell(kr, ln);
        const int note = mc::gm::DRUM_PAD_NOTES[ln];
        const bool on = v.sounds(note);
        const uint16_t lc = col(drumColour(static_cast<uint8_t>(ln)));
        const uint16_t fill = on ? (playsOn ? lc : col(tones::DIM)) : key;
        d.fillRoundRect(c.x, c.y, c.w, c.h, 6, fill);
        if (!on) d.fillRect(c.x + 6, c.y + c.h - 7, c.w - 12, 3, lc);
        if (detailsFingerOn(note)) d.drawRoundRect(c.x, c.y, c.w, c.h, 6, ink);
        d.setTextColor(on && playsOn ? col(face.look.face) : ink, fill);
        fit(mc::gm::DRUM_PAD_NAMES[ln], c.x + c.w / 2, c.y + c.h / 2, c.w - 8, 12, 12);
      }
    } else {
      const int whites = whiteCount(detailsLo, detailsHi);
      const float ww = static_cast<float>(kr.w) / std::max(1, whites);
      auto lit = [&](int k) { return v.sounds(k) || detailsFingerOn(k) || s.keyHeld(k); };
      auto litAs = [&](int k) { return playsOn || detailsFingerOn(k) || s.keyHeld(k) ? col(mc::ui::theme::note(k)) : col(tones::DIM); };
      int wi = 0;
      for (int k = detailsLo; k <= detailsHi; ++k) {
        if (isBlack(k)) continue;
        const int kx = kr.x + static_cast<int>(wi * ww);
        const uint16_t fill = lit(k) ? litAs(k) : col(tones::WHITE_KEY);
        d.fillRoundRect(kx + 1, kr.y, static_cast<int>(ww) - 2, kr.h, 5, fill);
        if (!lit(k)) d.fillRect(kx + 5, kr.y + kr.h - 20, static_cast<int>(ww) - 10, 3, col(mc::ui::theme::noteHint(k)));
        if (k % 12 == 0) {
          noteName(k, buf, sizeof(buf));
          d.setFont(&fonts::DejaVu12);
          d.setTextDatum(bottom_center);
          d.setTextColor(col(tones::KEY_LABEL), fill);
          d.drawString(buf, kx + static_cast<int>(ww / 2), kr.y + kr.h - 4);
        }
        ++wi;
      }
      wi = 0;
      for (int k = detailsLo; k <= detailsHi; ++k) {
        if (!isBlack(k)) {
          ++wi;
          continue;
        }
        const int kx = kr.x + static_cast<int>(wi * ww - ww * 0.3f), bw = static_cast<int>(ww * 0.6f);
        d.fillRoundRect(kx, kr.y, bw, kr.h * 3 / 5, 3, lit(k) ? litAs(k) : col(tones::BLACK_KEY));
        if (!lit(k)) d.fillRect(kx + 3, kr.y + kr.h * 3 / 5 - 8, bw - 6, 2, col(mc::ui::theme::noteHint(k)));
      }
    }
    // its locks: each slid by a finger, up or right for more
    for (int k = 0; k < 8; ++k) {
      const auto c = l.lock(k);
      bool turning = false;
      for (const auto& f : dfingers) turning = turning || (f.id >= 0 && f.enc == k && f.turning);
      const uint16_t fill = turning ? col(tones::RAISED) : key;
      d.fillRoundRect(c.x, c.y, c.w, c.h, 8, fill);
      if (turning) d.drawRoundRect(c.x, c.y, c.w, c.h, 8, col(tint));
      d.setTextDatum(top_center);
      d.setTextColor(col(tones::SOFT), fill);
      fit(LOCK_NAMES[k], c.x + c.w / 2, c.y + 6, c.w - 8, 12, 12);
      d.setTextDatum(middle_center);
      d.setTextColor(playsOn || turning ? ink : col(tones::QUIET), fill);
      fit(s.enc[ENC_STEP][k], c.x + c.w / 2, c.y + c.h / 2 + 8, c.w - 8, 24, 18);
      // a hint it turns: a notch above and below
      d.fillTriangle(c.x + c.w - 12, c.y + 8, c.x + c.w - 4, c.y + 8, c.x + c.w - 8, c.y + 3, col(tones::LINE));
      d.fillTriangle(c.x + c.w - 12, c.y + c.h - 8, c.x + c.w - 4, c.y + c.h - 8, c.x + c.w - 8, c.y + c.h - 3, col(tones::LINE));
    }
  }

  // The step whose details show switched on or off.
  void switchStep(const FaceState& s) {
    emit({FaceAction::Kind::StepOn, s.step, s.stepViews[s.step & 31].flags & StepView::ACTIVE ? 0.0f : 1.0f});
  }

  DetailsFinger* detailsFinger(int id) {
    for (auto& f : dfingers)
      if (f.id == id) return &f;
    return nullptr;
  }
  bool detailsTouch(int id) {
    for (auto& f : dfingers)
      if (f.id == id) return true;
    return false;
  }
  // A finger down on the details: a key toggles its note (sounding while held), a lock starts to
  // turn, a button does its thing; any of it keeps the details a while longer.
  void detailsPress(int id, int x, int y, const FaceState& s) {
    if (s.step >= 32) return;
    const uint16_t step = s.step;
    emit({FaceAction::Kind::SelectStep, step, FaceAction::STEP_STAY});
    DetailsFinger* f = detailsFinger(-1);
    if (!f) return;
    *f = DetailsFinger{};
    f->id = id;
    f->x0 = x, f->y0 = y;
    const int c = detailsCell(x, y, s);
    if (c < 0) return;
    if (c < 10) {
      f->button = c;
      if (c == 0) emit({FaceAction::Kind::SelectStep, 0xFF, 0});
      else if (c == 3) switchStep(s);
      else emit({FaceAction::Kind::ClearStep, step, c == 1 ? 1.0f : 0.0f});
      return;
    }
    if (c < 100) {
      f->enc = c - 10;
      return;
    }
    f->note = c - 100;
    f->drum = s.drums;
    emit({FaceAction::Kind::Key, static_cast<uint16_t>(f->note | (s.drums ? FaceAction::KEY_DRUM : 0)), 100});
  }
  // A lock turned a detent every ENC_PX, up or right for more, whichever way the finger went first.
  void detailsMove(int id, int x, int y) {
    DetailsFinger* f = detailsFinger(id);
    if (!f || f->enc < 0) return;
    if (!f->turning) {
      const int dx = std::abs(x - f->x0), dy = std::abs(y - f->y0);
      if (std::max(dx, dy) < 6) return;
      f->turning = true;
      f->slide.begin(along(mc::ui::Slide::Way{}, dx > dy), dx > dy ? f->x0 : f->y0, 0, millis());
    }
    const int steps = detents(f->slide, x, y, f->sent);
    if (steps) emit({FaceAction::Kind::Turn, static_cast<uint16_t>(ENC_STEP << 8 | f->enc), static_cast<float>(steps)});
  }
  void detailsUp(int id) {
    DetailsFinger* f = detailsFinger(id);
    if (!f) return;
    if (f->note >= 0) emit({FaceAction::Kind::Key, static_cast<uint16_t>(f->note | (f->drum ? FaceAction::KEY_DRUM : 0)), 0});
    *f = DetailsFinger{};
  }

  // ---- touch

  // The key of a key area under (x, y), -1 for none.
  static int keyAt(const Area& a, int x, int y) {
    const int n = static_cast<int>(a.cell->keys.size()), cols = a.cell->columns ? a.cell->columns : 1, rows = (n + cols - 1) / cols;
    if (!n) return -1;
    const int kh = std::min(a.cell->tall ? 160 : 80, (a.r.h - GAP * (rows - 1)) / rows), kw = (a.r.w - GAP * (cols - 1)) / cols;
    return cellOf(n, [&](int i) { return mc::ui::Rect{a.r.x + (i % cols) * (kw + GAP), a.r.y + (i / cols) * (kh + GAP), kw, kh}; }, x, y);
  }
  void pressKey(const Area& a, int x, int y, const FaceState& s) {
    const int i = keyAt(a, x, y);
    if (i < 0) return;
    const auto& k = a.cell->keys[i];
    if (k.choice.empty() || k.choice == chosen) return;
    // the step being edited is let go with its page: the keys play again
    if (s.step != 0xFF) emit({FaceAction::Kind::SelectStep, 0xFF, 0});
    choose(k.choice);
  }

  void emit(const FaceAction& a) {
    if (a.kind != FaceAction::Kind::None && outN < OUT_MAX) out_[outN++] = a;
  }
  void set(int index, float v) { emit({FaceAction::Kind::Set, static_cast<uint16_t>(index), v}); }

  static bool spins(const mc::ui::Node& n) { return n.view == "spinner" || n.view == "upright"; }

  // How long a finger waits before a control takes it as a hold, and how far it may wander.
  static mc::ui::Press::Timing timingOf(const mc::ui::Node& n) {
    mc::ui::Press::Timing t;
    switch (n.type) {
      case mc::ui::NodeType::Steps: t.holdMs = 400; break;
      case mc::ui::NodeType::Fader: t.stillPx = 6; break;
      case mc::ui::NodeType::Knob:
        if (spins(n)) t.holdMs = 380, t.stillPx = 8;
        else if (n.view == "slider") t.stillPx = 6;
        else t.holdMs = 650;  // a hold that resets: long enough not to by accident
        break;
      case mc::ui::NodeType::Curve: t.holdMs = 650, t.stillPx = 4; break;
      default: t.holdMs = 550; break;
    }
    return t;
  }

  // What holding a control does: its own `hold`, else its kind's (a knob's value back to its
  // default, a step chosen for editing).
  static std::string holdOf(const mc::ui::Node& n) {
    if (!n.hold.empty()) return n.hold;
    if (n.type == mc::ui::NodeType::Knob) return n.view == "slider" ? "none" : "reset";
    return "none";
  }
  bool waitsForHold(const PlacedNode& n) const {
    const std::string h = holdOf(*n.node);
    if (n.node->type == mc::ui::NodeType::Euclid && pressCell >= LANE_STEP) return false;  // its lanes alone
    if (n.node->type == mc::ui::NodeType::Song) return songPressed >= 0 && (n.node->view == "order" || n.node->view == "scenes");
    return n.node->type == mc::ui::NodeType::Steps || (h != "none" && !(spins(*n.node) && spin));
  }

  // ---- a value slid by a finger (mc::ui::Slide): from where it is, up or right for more, whichever
  // way the finger goes first (a fader and a slider along their own track), every value in reach
  // however near the screen's edge the finger came down.

  // A way along the screen, across it or up it.
  mc::ui::Slide::Way along(mc::ui::Slide::Way w, bool across) const {
    w.across = across;
    w.from = across ? bounds.x : bounds.y;
    w.to = across ? bounds.x + bounds.w : bounds.y + bounds.h;
    return w;
  }
  // How far a finger moves a control: a ring's sweep 300 px, a fader's 360, a slider's 900 (or 24 px
  // a step), a spinner ENC_PX a step; at the edge a sweep takes 1.5 s, a spinner's 3 s.
  mc::ui::Slide::Way wayOf(const mc::ui::Node& n, const mc::Control& c) const {
    mc::ui::Slide::Way w;
    const float span = std::max(1.0f, c.hi - c.lo);
    w.lo = c.lo, w.hi = c.hi, w.perS = span / 1.5f;
    if (n.type == mc::ui::NodeType::Fader || n.type == mc::ui::NodeType::Tracks) w.pxPer = 360 / span;
    else if (n.view == "slider") w.pxPer = std::min(900 / span, 24.0f);
    else if (spins(n)) w.pxPer = ENC_PX, w.shortest = 1, w.perS = std::max(12.0f, span / 3);
    else w.pxPer = 300 / span;
    return w;
  }
  void startSlide(const PlacedNode& n, float v, int x, int y, bool across) {
    slide.begin(along(wayOf(*n.node, table.at(static_cast<uint16_t>(dragIndex))), across), across ? x : y, v, millis());
  }
  // The detents a slide moved on by with the finger at (x, y).
  static int detents(mc::ui::Slide& sl, int x, int y, int& sent) {
    const int at = static_cast<int>(sl.move(sl.across() ? x : y, millis())), d = at - sent;
    sent = at;
    return d;
  }

  void startDrag(PlacedNode& n, int i, int x, int y, const FaceState& s) {
    dragIndex = i;
    dragSent = s.values[i];
    dragOwed = false;
    startSlide(n, dragSent, x, y, n.node->view == "slider");
  }

  // Lifted: what a hold left to let go, a tap's own doing, the value a drag still owes.
  void letGo(const FaceState& s, uint32_t now) {
    const auto ev = press.up();
    PlacedNode* t = target;
    target = nullptr;
    const int side = spin;
    spin = 0;
    if (held) {
      held = nullptr;
      emit(heldRelease);
      heldRelease = FaceAction{};
    }
    if (t && ev == mc::ui::Press::Event::Tap) tapNode(*t, s, now, side);
    // an entry of the song's order slid to another's place
    if (t && t->node->type == mc::ui::NodeType::Song && songTo >= 0 && songTo != songPressed && songPressed < s.song.entries && songTo < s.song.entries)
      emit({FaceAction::Kind::SongEdit, FaceAction::SONG_MOVE, static_cast<float>(songPressed * 256 + songTo)});
    songPressed = songTo = -1;
    // a step held let go: its details, unless the keys toggled its notes while it was held
    if (t && t->node->type == mc::ui::NodeType::Steps && stepHolding && heldStep >= 0)
      emit({FaceAction::Kind::SelectStep, static_cast<uint16_t>(heldStep), FaceAction::STEP_LET_GO});
    stepHolding = false;
    // a track's key held and let go where it was: muted (its `hold`), or let sound
    if (t && t->node->type == mc::ui::NodeType::Tracks && press.held() && !press.dragged()) {
      const int i = holdControl(*t->node, pressCell);
      if (i >= 0) set(i, s.values[i] >= 0.5f ? 0 : 1);
    }
    if (dragOwed) set(dragIndex, dragPending);
    dragOwed = false;
    dragIndex = -1;
    if (curveOwed) sendCurve(true);
  }

  // A tap (down and up, short and still).
  void tapNode(PlacedNode& n, const FaceState& s, uint32_t now, int side) {
    switch (n.node->type) {
      case mc::ui::NodeType::Song: tapSong(n, s); break;
      case mc::ui::NodeType::Steps:
        if (heldStep < 0) break;
        if (!stepBrowsing) emit({FaceAction::Kind::ToggleStep, static_cast<uint16_t>(heldStep), 0});
        else if (heldStep == s.step) switchStep(s);
        else emit({FaceAction::Kind::SelectStep, static_cast<uint16_t>(heldStep), FaceAction::STEP_OPEN});
        break;
      case mc::ui::NodeType::Tracks:
        if (n.node->view == "one") emit({FaceAction::Kind::SelectTrack, static_cast<uint16_t>((s.track + (pressCell ? 1 : 7)) % 8), 0});
        else if (pressCell >= 0) emit({FaceAction::Kind::SelectTrack, static_cast<uint16_t>(pressCell), 0});
        break;
      case mc::ui::NodeType::Action:
        // an action that asks for a hold says so for a moment
        if (holdOf(*n.node) == "confirm") hint = &n, hintUntil = now + HINT_MS;
        break;
      case mc::ui::NodeType::Knob:
        if (n.node->view == "presets") {
          if (pressCell >= 0 && indexOf(*n.node, s) >= 0) set(indexOf(*n.node, s), static_cast<float>(pressCell + 1));
        } else if (spins(*n.node)) spinBy(n, s, side);
        else if (n.node->view == "slider") spinBy(n, s, pressCell ? 1 : -1);
        break;
      case mc::ui::NodeType::Fader: {
        // to where the finger tapped its track
        const int i = indexOf(*n.node, s);
        if (i < 0) return;
        const auto& c = table.at(static_cast<uint16_t>(i));
        const auto tr = faderTrack(n.r);
        const float v = mc::clampControl(c, c.lo + (c.hi - c.lo) * (tr.y + tr.h - press.startY()) / static_cast<float>(std::max(1, tr.h)));
        set(i, c.type == mc::CtlType::Float ? v : std::round(v));
        break;
      }
      default: break;
    }
  }

  // Held, still, long enough.
  void holdNode(PlacedNode& n, const FaceState& s) {
    const std::string h = holdOf(*n.node);
    switch (n.node->type) {
      case mc::ui::NodeType::Song:
        if (waitsForHold(n)) emit({FaceAction::Kind::SongMenu, static_cast<uint16_t>(n.node->view == "order"), static_cast<float>(songPressed)});
        return;
      case mc::ui::NodeType::Steps:
        // held: the keys (the screen's, the controller's) toggle its notes until it is let go
        if (heldStep >= 0) {
          emit({FaceAction::Kind::SelectStep, static_cast<uint16_t>(heldStep), FaceAction::STEP_HOLD});
          stepHolding = true;
        }
        return;
      case mc::ui::NodeType::Action:
        if (h == "confirm") {
          FaceAction a;
          if (toolOf(n.node->id, s, a)) emit(a);
          hint = nullptr;
        }
        return;
      case mc::ui::NodeType::Tracks: return;  // its volume shows, to be slid; let go still, it is muted (letGo)
      case mc::ui::NodeType::Euclid:
        if (h == "mute" && pressCell >= 0 && pressCell < LANE_STEP) emit({FaceAction::Kind::EuclidMute, static_cast<uint16_t>(pressCell), 0});
        return;
      default: break;
    }
    if (n.node->view == "presets" && pressCell >= 0) return emit({FaceAction::Kind::TouchPreset, static_cast<uint16_t>(pressCell), 0});
    if (h != "reset") return;
    // every control it binds back to its default
    for (const auto& b : n.node->bind) {
      const int i = table.indexOfNrpn(static_cast<uint16_t>(b.nrpn + (b.follow ? s.track * TRACK_STRIDE : 0)));
      if (i >= 0) set(i, table.at(static_cast<uint16_t>(i)).def);
    }
    dragOwed = curveOwed = false;
    // the finger goes on from there
    if (dragIndex >= 0) dragSent = table.at(static_cast<uint16_t>(dragIndex)).def, startSlide(n, dragSent, press.startX(), press.startY(), slide.across());
  }

  // The control a track's key switches when held and let go (its `hold`: mute, solo), -1 for none.
  int holdControl(const mc::ui::Node& n, int track) const {
    const std::string h = holdOf(n);
    if (track < 0 || (h != "mute" && h != "solo")) return -1;
    char id[16];
    std::snprintf(id, sizeof(id), "t%d.%s", track + 1, h.c_str());
    return indexOfId(id);
  }

  int indexOfId(const char* id) const {
    for (uint16_t i = 0; i < table.size(); ++i)
      if (std::strcmp(table.at(i).id, id) == 0) return i;
    return -1;
  }

  // A spinner's step (-1 or +1) from its value as it was pressed, so repeats outrun the brain.
  void spinBy(PlacedNode& n, const FaceState& s, int dir) {
    const int i = indexOf(*n.node, s);
    if (i < 0) return;
    const auto& c = table.at(static_cast<uint16_t>(i));
    const int every = press.repeats() > 24 ? 4 : press.repeats() > 10 ? 2 : 1;  // faster the longer
    float v = spinValue;
    for (int k = 0; k < every; ++k) v = offered(*n.node, c, v, dir, false);
    if (v == spinValue) return;
    spinValue = v;
    set(i, v);
  }

  // The value `dir` (-1, +1) from `from` among those the node offers (`values`), else its range's next; at an end
  // round to the other when `wrap`, else stay.
  static float offered(const mc::ui::Node& node, const mc::Control& c, float from, int dir, bool wrap) {
    if (node.values.empty()) {
      const float v = from + dir;
      return v > c.hi ? (wrap ? c.lo : c.hi) : v < c.lo ? (wrap ? c.hi : c.lo) : v;
    }
    const int n = static_cast<int>(node.values.size()), at = static_cast<int>(std::lround(from));
    int k = -1;  // where it is, or (not offered) the first offered past it
    for (int j = 0; j < n && k < 0; ++j)
      if (node.values[j] == at) k = j;
    if (k < 0) {
      for (int j = 0; j < n; ++j)
        if (dir > 0 ? node.values[j] > at : node.values[j] < at) { k = j; if (dir > 0) break; }
      return k < 0 ? static_cast<float>(node.values[dir > 0 ? (wrap ? 0 : n - 1) : (wrap ? n - 1 : 0)]) : static_cast<float>(node.values[k]);
    }
    k += dir;
    if (k >= n) k = wrap ? 0 : n - 1;
    if (k < 0) k = wrap ? n - 1 : 0;
    return static_cast<float>(node.values[k]);
  }

  // The offered value nearest `v` (a knob slid over values it does not offer lands on one it does).
  static float nearestOffered(const mc::ui::Node& node, float v) {
    if (node.values.empty()) return v;
    float best = static_cast<float>(node.values[0]);
    for (int o : node.values)
      if (std::fabs(o - v) < std::fabs(best - v)) best = static_cast<float>(o);
    return best;
  }

  // A segment of a segmented knob at x, its option's value.
  float segmentAt(const PlacedNode& n, const mc::Control& c, int x) const {
    const auto r = segmentsArea(n.r);
    const int count = static_cast<int>(c.hi - c.lo) + 1;
    int k = (x - r.x) * count / std::max(1, r.w);
    k = std::max(0, std::min(count - 1, k));
    return c.lo + k;
  }

  void pressNode(PlacedNode& n, int x, int y, const FaceState& s) {
    const int cell = pressCell = cellAt(n, x, y, s);
    sliding = false;
    switch (n.node->type) {
      case mc::ui::NodeType::Switch: {
        const int i = indexOf(*n.node, s);
        if (i < 0) return;
        const auto& c = table.at(static_cast<uint16_t>(i));
        set(i, norm(i, s) >= 0.5f ? c.lo : c.hi);
        return;
      }
      case mc::ui::NodeType::Button: {
        // pressed: the control at its top; let go: back at its bottom (a trigger fires once)
        const int i = indexOf(*n.node, s);
        if (i < 0) return;
        const auto& c = table.at(static_cast<uint16_t>(i));
        held = &n;
        heldRelease = c.type == mc::CtlType::Trigger ? FaceAction{} : FaceAction{FaceAction::Kind::Set, static_cast<uint16_t>(i), c.lo};
        set(i, c.hi);
        return;
      }
      case mc::ui::NodeType::Knob: {
        const int i = indexOf(*n.node, s);
        if (i < 0) return;
        if (n.node->view == "presets") return;  // let go, it is recalled; held, written over
        if (n.node->view == "cycle") return set(i, offered(*n.node, table.at(static_cast<uint16_t>(i)), s.values[i], 1, true));
        startDrag(n, i, x, y, s);
        if (spins(*n.node)) {
          // a tap on the minus steps down, on the plus up (held: again and again, faster); a drag from
          // anywhere on it slides the value
          spin = cell - 1;
          spinValue = s.values[i];
        } else if (n.node->view == "slider") {
          spinValue = s.values[i];
        } else if (n.node->view == "segments") {
          const float v = segmentAt(n, table.at(static_cast<uint16_t>(i)), x);
          if (v != s.values[i]) set(i, v);
          dragSent = v;
        }
        return;
      }
      case mc::ui::NodeType::Fader: {
        const int i = indexOf(*n.node, s);
        if (i < 0) return;
        startDrag(n, i, x, y, s);
        return;
      }
      case mc::ui::NodeType::Xy:
        dragNode(n, x, y, s);
        return;
      case mc::ui::NodeType::Curve:
        curveHandle = nearestHandle(n, s, x, y);
        return;
      case mc::ui::NodeType::Tracks: {
        // a tap chooses it (on release), so its volume slides without the track changing
        const int i = cell >= 0 && n.node->view != "one" ? volumeOf(cell) : -1;
        if (i >= 0) startDrag(n, i, x, y, s);
        return;
      }
      case mc::ui::NodeType::Steps: {
        // a tap toggles it (on release), holding it edits it (the keys toggle its notes)
        heldStep = cell;
        stepHolding = false;
        stepDragAxis = 0;
        stepBrowsing = detailsDrawn && s.step < 32;
        if (stepBrowsing) emit({FaceAction::Kind::SelectStep, s.step, FaceAction::STEP_STAY});
        return;
      }
      case mc::ui::NodeType::Encoder: return;
      case mc::ui::NodeType::Song: return pressSong(n, cell, s);
      case mc::ui::NodeType::Action: {
        if (holdOf(*n.node) == "confirm") return;  // a hold fires it
        FaceAction a;
        if (!toolOf(n.node->id, s, a)) return;
        held = &n;
        heldRelease = FaceAction{};
        emit(a);
        return;
      }
      case mc::ui::NodeType::Drums:
        if (cell >= 0) emit({FaceAction::Kind::DrumLane, static_cast<uint16_t>(cell), 0});
        return;
      case mc::ui::NodeType::Euclid:
        if (cell < 0) return;
        if (cell >= LANE_STEP) return emit({FaceAction::Kind::EuclidFlip, static_cast<uint16_t>(cell - LANE_STEP), 0});
        return emit({FaceAction::Kind::EuclidLane, static_cast<uint16_t>(cell), 0});
      case mc::ui::NodeType::Cells: {
        if (cell < 0) return;
        const uint16_t bar = static_cast<uint16_t>(firstBar(s) + cell);
        held = &n;
        heldRelease = {FaceAction::Kind::CellsBar, bar, 0};
        return emit({FaceAction::Kind::CellsBar, bar, 1});
      }
      case mc::ui::NodeType::Program: return pressProgram(n, cell, s);
      case mc::ui::NodeType::Perform: {
        if (cell < 0) return;
        const uint16_t pad = static_cast<uint16_t>(static_cast<uint8_t>(mc::brain::ux::Bank::FxMaster) << 8 | cell);
        held = &n;
        heldRelease = {FaceAction::Kind::Pad, pad, 0};
        return emit({FaceAction::Kind::Pad, pad, 1});
      }
      default: return;
    }
  }

  static int trackAt(const mc::ui::Rect& r, int x) {
    const int w = (r.w - 7 * 6) / 8;
    const int t = (x - r.x) / (w + 6);
    return t >= 0 && t <= 7 ? t : -1;
  }

  void pressProgram(PlacedNode& n, int cell, const FaceState& s) {
    const auto& t = s.tracks[s.track];
    const int prog = indexOf(*n.node, s);
    if (prog < 0 || cell < 0) return;
    auto setTo = [&](int index, int v) {
      const auto& c = table.at(static_cast<uint16_t>(index));
      set(index, static_cast<float>(std::min<int>(c.hi, std::max<int>(c.lo, v))));
    };
    switch (programMode(t)) {
      case ProgramMode::Gm:
        // a family's first, as the Family encoder; or one of the family's eight
        return setTo(prog, cell < 16 ? cell * 8 : (t.program & 127) / 8 * 8 + cell - 16);
      case ProgramMode::Kits: return setTo(prog, mc::gm::DRUM_KITS[cell]);
      case ProgramMode::Chip:
      case ProgramMode::ChipKits: return setTo(prog, cell);
      case ProgramMode::Cells: {
        int shown[8];
        bool more = false;
        if (cell <= cells::FAMILY_COUNT) {
          // a family shown; its first played, as a GM family's (the card's first slot, where it has one)
          cellsBrowse = cell, cellsBrowseTrack = s.track, cardPage = 0;
          if (cellsShown(s, cell, 0, shown, &more) > 0) setTo(prog, shown[0]);
          return;
        }
        const int fam = cellsFamily(s), k = cell - cells::FAMILY_COUNT - 1;
        const int count = cellsShown(s, fam, cardPage, shown, &more);
        if (k == count && more) return void(++cardPage);
        if (k < count) setTo(prog, shown[k]);
        return;
      }
      case ProgramMode::Numbers: {
        const bool bank = cell >= 4;
        const int index = bank ? indexBeside(*n.node, s, 1) : prog;  // the bank is beside the program
        if (index >= 0) setTo(index, (bank ? t.bank : t.program) + STEP_BY[cell % 4]);
        return;
      }
    }
  }

  // Sends the value a drag reached, no more often than DRAG_MS.
  void sendDrag(float v) {
    if (v == dragSent) {
      dragOwed = false;
      return;
    }
    const uint32_t now = millis();
    if (now - dragSentMs < DRAG_MS) {
      dragPending = v;
      dragOwed = true;
      return;
    }
    dragSent = v;
    dragSentMs = now;
    dragOwed = false;
    set(dragIndex, v);
  }

  // The finger moved: a value slides with it (a segmented knob's is the segment under it), a curve's
  // handle follows it, a step's gate or note does.
  void dragNode(PlacedNode& n, int x, int y, const FaceState& s) {
    if (n.node->type == mc::ui::NodeType::Song) {
      if (n.node->view != "order" || songPressed < 0 || press.held()) return;
      const int k = songCellAt(n, x, y, s);
      if (k >= 0 && k < SONG_MORE) songTo = orderFirst(s) + k;
      return;
    }
    if (!sliding) {
      sliding = true;
      dragFrom(n, x, y, s);
    }
    switch (n.node->type) {
      case mc::ui::NodeType::Encoder: {
        const int steps = detents(slide, x, y, slideSent), b = encBank(*n.node);
        if (!steps || !encValue(*n.node, s)) return;
        return emit({FaceAction::Kind::Turn, static_cast<uint16_t>(b << 8 | (n.node->enc & 7)), static_cast<float>(steps)});
      }
      case mc::ui::NodeType::Knob:
      case mc::ui::NodeType::Tracks:
      case mc::ui::NodeType::Fader: {
        if (dragIndex < 0 || spin) return;
        const auto& c = table.at(static_cast<uint16_t>(dragIndex));
        if (n.node->view == "segments") return sendDrag(segmentAt(n, c, x));
        slide.move(slide.across() ? x : y, millis());
        return sendDrag(nearestOffered(*n.node, mc::clampControl(c, shownValue())));
      }
      case mc::ui::NodeType::Xy: {
        // both axes, absolute
        const auto& r = n.r;
        const float fx = std::min(1.0f, std::max(0.0f, (x - r.x - 6) / float(r.w - 12)));
        const float fy = std::min(1.0f, std::max(0.0f, (r.y + r.h - 6 - y) / float(r.h - 12)));
        for (char axis : {'x', 'y'}) {
          const int i = indexOf(*n.node, s, axis);
          if (i < 0) continue;
          const auto& c = table.at(static_cast<uint16_t>(i));
          set(i, c.lo + (axis == 'x' ? fx : fy) * (c.hi - c.lo));
        }
        return;
      }
      case mc::ui::NodeType::Curve: return dragCurve(n, x, y, s);
      case mc::ui::NodeType::Steps: return dragStep(x, y, s);
      default: return;
    }
  }

  // A step dragged: across its gate (shorter to the left; past legato, tied over the rests after it),
  // up and down its notes a semitone at a time (a drum step's velocity), whichever way the finger
  // went first. A step that does not play is left alone.
  static constexpr float STEP_GATE_PX = 24, STEP_NOTE_PX = 18;
  static constexpr int STEP_AXIS_PX = 14;
  void dragStep(int x, int y, const FaceState& s) {
    if (heldStep < 0) return;
    const auto& v = s.stepViews[heldStep & 31];
    const bool plays = s.drums ? (v.flags & StepView::LANE) : (v.flags & StepView::ACTIVE);
    if (!plays) return;
    const int dx = x - press.startX(), dy = press.startY() - y;
    if (!stepDragAxis) {
      if (std::abs(dx) < STEP_AXIS_PX && std::abs(dy) < STEP_AXIS_PX) return;
      stepDragAxis = std::abs(dx) >= std::abs(dy) ? 1 : 2;
      mc::ui::Slide::Way w;
      w.pxPer = stepDragAxis == 1 ? STEP_GATE_PX : STEP_NOTE_PX;
      w.perS = 6;
      slideSent = 0;
      slide.begin(along(w, stepDragAxis == 1), stepDragAxis == 1 ? press.startX() : press.startY(), 0, millis());
    }
    const int d = detents(slide, x, y, slideSent);
    if (!d) return;
    const uint16_t step = static_cast<uint16_t>(heldStep);
    if (stepDragAxis == 1) emit({FaceAction::Kind::StepLock, static_cast<uint16_t>(2 << 8 | step), static_cast<float>(d)});
    else if (s.drums) emit({FaceAction::Kind::StepLock, static_cast<uint16_t>(1 << 8 | step), static_cast<float>(d * 2)});
    else emit({FaceAction::Kind::StepNote, step, static_cast<float>(d)});
  }

  // The slide as the finger starts to move: from the value as it is now, the way the finger went first.
  void dragFrom(PlacedNode& n, int x, int y, const FaceState& s) {
    const bool across = std::abs(x - press.startX()) > std::abs(y - press.startY());
    if (n.node->type == mc::ui::NodeType::Steps) {
      // with details showing they follow the step worked on
      if (stepBrowsing && !stepHolding && heldStep >= 0 && heldStep != s.step)
        emit({FaceAction::Kind::SelectStep, static_cast<uint16_t>(heldStep), FaceAction::STEP_OPEN});
    } else if (n.node->type == mc::ui::NodeType::Encoder) {
      slideSent = 0;
      slide.begin(along(mc::ui::Slide::Way{}, across), across ? x : y, 0, millis());
    } else if (dragIndex >= 0) {
      if (!press.held()) spin = 0;  // a spinner's side pressed, then slid: the value slides
      dragSent = s.values[dragIndex];
      startSlide(n, dragSent, x, y, n.node->type == mc::ui::NodeType::Fader ? false : n.node->view == "slider" || across);
    }
  }
};

}  // namespace fifth
