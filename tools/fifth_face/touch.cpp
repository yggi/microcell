// fifth's face played by a finger on the computer (tools/fifth_face/touch.sh): face_view.h as the
// device runs it, a tap, a hold, a drag on each kind of control, and what each asks of the brain.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "controls.h"
#include "face_view.h"
#include "header_view.h"
#include "library_view.h"

using fifth::FaceAction;
using Kind = FaceAction::Kind;

static mc::ControlTable table(fifth::FIFTH);
static int failures = 0;
static void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++failures;
}

struct Finger {
  fifth::FaceView& v;
  fifth::FaceState& s;
  std::vector<FaceAction> asked;
  int x = 0, y = 0;
  void take(int n) {
    for (int i = 0; i < n; ++i) {
      const auto& a = v.action(i);
      asked.push_back(a);
      if (a.kind == Kind::Set) s.values[a.index] = a.value;  // the brain applies it
    }
  }
  void down(int px, int py) {
    x = px, y = py;
    take(v.touch(x, y, true, false, s));
  }
  // down in the middle of what a finger finds by that name (FaceView::targetAt)
  void at(const std::string& name) {
    int x0 = 1280, x1 = -1, y0 = 720, y1 = -1;
    for (int py = 64; py < 720; py += 4)
      for (int px = 0; px < 1280; px += 4)
        if (v.targetAt(px, py, s) == name) x0 = std::min(x0, px), x1 = std::max(x1, px), y0 = std::min(y0, py), y1 = std::max(y1, py);
    if (x1 < 0) std::fprintf(stderr, "no %s\n", name.c_str()), std::exit(1);
    down((x0 + x1) / 2, (y0 + y1) / 2);
  }
  // held for `ms`, a frame every 16 ms, moving to (tx, ty) along the way
  void hold(uint32_t ms, int tx = -1, int ty = -1) {
    const int x0 = x, y0 = y;
    if (tx < 0) tx = x0, ty = y0;
    for (uint32_t t = 0; t < ms; t += 16) {
      stubMillis += 16;
      x = x0 + (tx - x0) * static_cast<int>(t + 16) / static_cast<int>(ms);
      y = y0 + (ty - y0) * static_cast<int>(t + 16) / static_cast<int>(ms);
      take(v.touch(x, y, false, false, s));
    }
  }
  void up() {
    stubMillis += 16;
    take(v.touch(x, y, false, true, s));
  }
  int count(Kind k, int index = -1) const {
    int n = 0;
    for (const auto& a : asked) n += a.kind == k && (index < 0 || a.index == index);
    return n;
  }
};

// The middle of the control `id` on the page as laid out: found by drawing nothing, laying out alone.
static mc::ui::Rect where(const mc::ui::Face& f, const std::string& page, const std::string& id) {
  const auto areas = mc::ui::layoutFace(f, mc::ui::Rect{0, 64, 1280, 656}, 8, [](const mc::ui::Cell& c) {
    return c.kind == mc::ui::Cell::Kind::Keys ? c.columns * 150 + (c.columns - 1) * 8 : 0;
  });
  for (const auto& a : areas) {
    const auto* c = f.cell(a.name);
    if (!c || c->kind != mc::ui::Cell::Kind::Part) continue;
    const auto* p = f.part(mc::ui::partFor(c->part, page));
    if (!p) continue;
    const mc::ui::Rect inner{a.r.x + 10, a.r.y + 10, a.r.w - 20, a.r.h - 20};
    auto shown = [](const mc::ui::Node& n) {  // as the page is at first
      for (const auto& w : n.when)
        for (int k : w.values) if (k == static_cast<int>(table.at(static_cast<uint16_t>(table.indexOfNrpn(w.nrpn))).def)) return true;
      return n.when.empty();
    };
    for (const auto& pn : mc::ui::layoutPanel(*p, inner, 8, shown))
      if (pn.node->id == id) return pn.r;
  }
  std::fprintf(stderr, "no %s on %s\n", id.c_str(), page.c_str());
  std::exit(1);
}

// The middle of step i's column on a melodic track's piano roll (face_view.h's rollColumn), 16 steps.
static int stepX(const mc::ui::Rect& r, int i) {
  const int x0 = r.x + 44 + 6;
  const float w = static_cast<float>(r.x + r.w - x0 + 6) / 16;
  return x0 + static_cast<int>(i * w + w / 2) - 3;
}

int main(int argc, char** argv) {
  (void)argc;
  mc::ui::Face f;
  std::string err;
  if (!mc::ui::readFace(std::string(fifth::FACE_JSON), f, err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
  (void)argv;
  fifth::FaceView v(table, f);
  v.setBounds(mc::ui::Rect{0, 64, 1280, 656});
  fifth::FaceState s;
  for (uint16_t i = 0; i < table.size(); ++i) s.values[i] = table.at(i).def;
  s.length = 16;
  auto fresh = [&]() { return Finger{v, s, {}}; };
  const int ch2 = table.indexOfNrpn(0x121), prog1 = table.indexOfNrpn(0x102), route3 = table.indexOfNrpn(0x140);

  v.choose("routes");
  v.draw(s);
  {  // a spinner: a tap on plus steps once, a hold on it again and again
    const auto r = where(f, "routes", "t2_channel");
    auto fg = fresh();
    fg.down(r.x + r.w - 10, r.y + r.h / 2);
    fg.up();
    check(s.values[ch2] == 2, "spinner: a tap on + steps once");
    fg.down(r.x + r.w - 10, r.y + r.h / 2);
    fg.hold(2000);
    fg.up();
    check(s.values[ch2] == 16, "spinner: holding + runs to the top");
    fg.down(r.x + 10, r.y + r.h / 2);
    fg.up();
    check(s.values[ch2] == 15, "spinner: a tap on - steps down");
    // the value in the middle, dragged up three steps
    const auto rp = where(f, "routes", "t1_program");
    fg.down(rp.x + rp.w / 2, rp.y + rp.h / 2);
    fg.hold(200, rp.x + rp.w / 2, rp.y + rp.h / 2 - 3 * 14 - 12);
    fg.up();
    check(s.values[prog1] >= 2 && s.values[prog1] <= 4, "spinner: dragging the value steps it");
  }
  {  // a route: + goes past A+C, bus D and the Cells route to the Chip route, and no further
    const auto r = where(f, "routes", "t3_route");
    auto fg = fresh();
    fg.down(r.x + r.w - 10, r.y + r.h / 2);
    fg.hold(2000);
    fg.up();
    check(s.values[route3] == 6, "route: the last one is the Chip route");
  }
  {  // the Sound page: the Engine key the active track's route, one more a tap; a Cells track's families and the card's
     // slots; a Chip track's presets by name
    const int route1 = table.indexOfNrpn(0x100), prog = table.indexOfNrpn(0x102);
    const char* names[32] = {};
    for (auto& n : names) n = "x";
    s.cellsNames = names, s.cellsCount = 32;
    for (int k = 0; k < 9; ++k) std::snprintf(s.cardNames[k * 3], sizeof(s.cardNames[0]), "slot_%d", k);  // nine, two pages
    v.choose("sound");
    s.track = 0, s.tracks[0].route = 4, s.values[route1] = 4;
    v.draw(s);
    auto fg = fresh();
    fg.at("engine");
    fg.up();
    check(s.values[route1] == 5, "sound: Engine, a tap: the next route (Cells)");
    s.tracks[0].route = 5, s.tracks[0].channel = 1, s.tracks[0].program = 0;
    v.draw(s);
    fg.at("program 3");  // Pad
    fg.up();
    check(s.values[prog] == 13, "sound: a cells family, its first instrument");
    s.tracks[0].program = 13;
    fg.at("program 8");  // the card
    fg.up();
    check(s.values[prog] == 64, "sound: the card, its first filled slot");
    s.tracks[0].program = 64;
    v.draw(s);
    fg.at("program 16");  // "More ..": the eighth key of a card of nine
    fg.up();
    v.draw(s);
    fg.at("program 9");
    fg.up();
    check(s.values[prog] == 64 + 7 * 3, "sound: the card's second page");
    fg.at("program 13");  // (past the second page's two: nothing)
    fg.up();
    check(s.values[prog] == 64 + 7 * 3, "sound: a key past the card's slots chooses none");
    s.tracks[0].route = 6, s.values[route1] = 6;
    v.draw(s);
    fg.at("program 4");
    fg.up();
    check(s.values[prog] == 4, "sound: a chip preset by its key");
    fg.at("engine");
    fg.up();
    check(s.values[route1] == 0, "sound: Engine, past the last route: the first");
    s.tracks[0].route = 0, s.values[route1] = 0, s.values[prog] = 0, s.tracks[0].program = 0;
    for (auto& n : s.cardNames) n[0] = 0;
  }
  v.choose("keys");
  v.draw(s);
  {  // segments: the one touched
    const int quantize = table.indexOfNrpn(0x013);
    const auto r = where(f, "keys", "keys_quantize");
    auto fg = fresh();
    fg.down(r.x + r.w - 12, r.y + r.h - 12);
    fg.up();
    check(s.values[quantize] == 2, "segments: the last one touched is chosen");
  }
  v.choose("sound");
  v.draw(s);
  const int vol = table.indexOfNrpn(0x104), cut = table.indexOfNrpn(0x108), res = table.indexOfNrpn(0x109);
  {  // a knob: dragged up changes it, held still puts it back
    const auto r = where(f, "sound", "volume");
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.hold(300, r.x + r.w / 2, r.y + r.h / 2 + 60);
    fg.up();
    check(s.values[vol] < 105, "knob: a drag down turns it down");
    const float turned = s.values[vol];
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.hold(300);
    fg.up();
    check(s.values[vol] == turned, "knob: a short still touch changes nothing");
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.hold(800);
    fg.up();
    check(s.values[vol] == 105, "knob: a hold puts it back to its default");
  }
  {  // the filter curve: its handle dragged moves cutoff and resonance together
    const auto r = where(f, "sound", "filter");
    auto fg = fresh();
    const int hx = r.x + 14 + (r.w - 28) * 64 / 127, hy = r.y + 42 + (r.h - 56) - (r.h - 56) * 64 / 127;
    fg.down(hx, hy);
    fg.hold(200, r.x + r.w - 20, r.y + 44);
    fg.up();
    check(s.values[cut] > 110 && s.values[res] > 110, "curve: the low-pass's handle moves cutoff and resonance");
  }
  {  // the tracks: a tap chooses one, a hold mutes it
    const auto r = where(f, "sound", "tracks");
    const int mute5 = table.indexOfNrpn(0x100 + 4 * 0x20 + 0x0d);
    auto fg = fresh();
    const int x5 = r.x + 4 * ((r.w - 42) / 8 + 6) + 20;
    fg.down(x5, r.y + r.h / 2);
    fg.up();
    check(fg.count(Kind::SelectTrack, 4) == 1 && s.values[mute5] == 0, "tracks: a tap chooses, mutes nothing");
    fg.down(x5, r.y + r.h / 2);
    fg.hold(700);
    v.draw(s);
    check(s.values[mute5] == 0 && v.helperShown(), "tracks: held, its volume shows, nothing muted yet");
    fg.up();
    check(s.values[mute5] == 1 && fg.count(Kind::SelectTrack) == 1, "tracks: let go where it was, it is muted, not chosen");
    // held then slid, and slid at once: its volume, to both ends
    const int vol5 = table.indexOfNrpn(0x104 + 4 * 0x20);
    for (uint32_t wait : {700u, 0u}) {
      s.values[vol5] = 100;
      auto sl = fresh();
      sl.down(x5, r.y + r.h / 2);
      sl.hold(wait);
      check(s.values[vol5] == 100, "tracks: a finger down moves no volume");
      sl.hold(400, x5, 716);
      check(s.values[vol5] == 0, "tracks: slid down, its volume at its least");
      sl.hold(600, x5, 70);
      check(s.values[vol5] == 127, "tracks: slid up, at its most");
      sl.up();
      check(s.values[mute5] == 1 && sl.count(Kind::SelectTrack) == 0, "tracks: slid, it is neither muted nor chosen");
    }
  }
  v.choose("steps");
  v.draw(s);
  {  // a step: a tap toggles it; a hold edits it (held, then let go), toggling nothing
    const auto r = where(f, "steps", "steps");
    auto fg = fresh();
    fg.down(stepX(r, 2), r.y + 20);
    fg.up();
    check(fg.count(Kind::ToggleStep, 2) == 1, "steps: a tap toggles");
    fg.down(stepX(r, 2), r.y + r.h - 20);
    fg.hold(600);
    check(fg.asked.back().kind == Kind::SelectStep && fg.asked.back().index == 2 && fg.asked.back().value == FaceAction::STEP_HOLD,
          "steps: a hold holds it for the keys");
    fg.up();
    check(fg.asked.back().kind == Kind::SelectStep && fg.asked.back().index == 2 && fg.asked.back().value == FaceAction::STEP_LET_GO,
          "steps: let go, it says so (the brain decides on the details)");
    check(fg.count(Kind::ToggleStep) == 1, "steps: a hold toggles nothing");
  }
  {  // note-edit: a step held, a second finger's key goes to the brain as a key (it toggles the note)
    v.choose("play");
    v.draw(s);
    const auto r = where(f, "play", "steps");
    const auto kr = where(f, "play", "keys");
    auto fg = fresh();
    fg.down(stepX(r, 6), r.y + r.h / 2);
    fg.hold(600);
    s.step = 6, s.stepHeld = true;  // the brain took the hold
    v.draw(s);
    std::vector<FaceAction> keys;
    int n = v.touchKey(2, kr.x + 104 + 4, kr.y + kr.h - 20, true, false, s);
    for (int i = 0; i < n; ++i) keys.push_back(v.action(i));
    n = v.touchKey(2, 0, 0, false, true, s);
    for (int i = 0; i < n; ++i) keys.push_back(v.action(i));
    check(keys.size() == 2 && keys[0].kind == Kind::Key && keys[0].index == 48 && keys[0].value > 0 && keys[1].value == 0,
          "note-edit: a key played while a step is held goes as a key, on and off");
    fg.up();
    check(fg.asked.back().kind == Kind::SelectStep && fg.asked.back().value == FaceAction::STEP_LET_GO, "note-edit: the step let go");
    s.step = 0xFF, s.stepHeld = false;  // the keys toggled notes: the brain let it go, no details
    v.draw(s);
    v.choose("steps");
    v.draw(s);
  }
  {  // the details: shown once the step is let go; a key in them sounds as a key, a lock turns, Done
    // lets the step go; any touch on them keeps them
    s.step = 3, s.stepHeld = false, s.stepLeft = 10;
    s.stepViews[3].flags = fifth::StepView::ACTIVE;
    s.stepViews[3].chord = 1, s.stepViews[3].chordNotes[0] = 62;
    v.draw(s);
    const auto r = where(f, "steps", "steps");
    auto fg = fresh();
    fg.at("details key 60");  // the first white key: C of the step's lowest note's octave
    fg.up();
    check(fg.count(Kind::Key, 60) == 2 && fg.count(Kind::SelectStep, 3) == 1, "details: their first key is C4, on and off, and keeps them");
    fg.at("details lock 0");  // Pitch
    fg.hold(200, fg.x, fg.y - 3 * 14 - 2);
    v.draw(s);
    check(v.helperShown(), "details: a lock turned is magnified");
    fg.up();
    int turned = 0;
    for (const auto& a : fg.asked)
      if (a.kind == Kind::Turn && a.index == (fifth::ENC_STEP << 8 | 0)) turned += static_cast<int>(a.value);
    check(turned == 3, "details: the pitch lock dragged up three detents");
    // while they show: a tap on another step opens it, on this one switches it, as its name does
    auto tap = [&](int i) {
      auto t = fresh();
      t.down(stepX(r, i), r.y + 20);
      t.up();
      check(t.count(Kind::ToggleStep) == 0, "details: a tap on a step toggles nothing");
      return t.asked.back();
    };
    const auto other = tap(9), same = tap(3);
    check(other.kind == Kind::SelectStep && other.index == 9 && other.value == FaceAction::STEP_OPEN, "details: a tap on another step opens it");
    check(same.kind == Kind::StepOn && same.index == 3 && same.value == 0, "details: a tap on their step switches it off");
    s.stepViews[3].flags = 0;  // off, its note kept
    v.draw(s);
    auto sw = fresh();
    sw.at("details button 3");
    sw.up();
    check(sw.count(Kind::StepOn, 3) == 1 && sw.asked.back().value == 1, "details: its name switches it on again");
    auto slid = fresh();
    s.stepViews[9].flags = fifth::StepView::ACTIVE;
    slid.down(stepX(r, 9), r.y + r.h / 2);
    slid.hold(200, stepX(r, 9) + 60, r.y + r.h / 2);
    slid.up();
    check(slid.count(Kind::SelectStep, 9) == 1 && slid.count(Kind::StepLock, 2 << 8 | 9) > 0, "details: a step slid is opened and slides");
    s.stepViews[9] = fifth::StepView{};
    fg.at("details button 0");  // Done
    fg.up();
    check(fg.count(Kind::SelectStep, 0xFF) == 1, "details: Done lets the step go");
    s.step = 0xFF;
    s.stepViews[3] = fifth::StepView{};
    v.draw(s);
  }
  {  // an action that cannot be undone: a tap does nothing, a hold does it
    const auto r = where(f, "steps", "clear_pattern");
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.up();
    check(fg.count(Kind::Tool) == 0, "confirm: a tap on Clear all clears nothing");
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.hold(700);
    fg.up();
    check(fg.count(Kind::Tool) == 1, "confirm: a hold on Clear all clears");
    const auto rl = where(f, "steps", "rotate_left");
    fg.down(rl.x + rl.w / 2, rl.y + rl.h / 2);
    fg.up();
    check(fg.count(Kind::Tool) == 2, "action: Rotate left goes at a touch");
  }
  {  // a step dragged: across its gate, up its note; neither toggles it
    const auto r = where(f, "steps", "steps");
    s.stepViews[3].flags = fifth::StepView::ACTIVE;
    s.stepViews[3].note = 60;
    auto fg = fresh();
    const int x = stepX(r, 3), y = r.y + r.h / 2;
    fg.down(x, y);
    fg.hold(200, x + 80, y);
    v.draw(s);
    check(v.helperShown(), "step drag: the helper shows while it drags");
    fg.up();
    v.draw(s);
    check(!v.helperShown(), "step drag: the helper goes with the finger");
    int gate = 0;
    for (const auto& a : fg.asked)
      if (a.kind == Kind::StepLock && (a.index & 0xFF) == 3 && (a.index >> 8) == 2) gate += static_cast<int>(a.value);
    check(gate == 3 && fg.count(Kind::ToggleStep) == 0, "step drag: right lengthens its gate three detents, toggles nothing");
    auto up = fresh();
    up.down(x, y);
    up.hold(200, x, y - 40);
    up.up();
    int notes = 0;
    for (const auto& a : up.asked)
      if (a.kind == Kind::StepNote && a.index == 3) notes += static_cast<int>(a.value);
    check(notes == 2 && up.count(Kind::StepLock) == 0, "step drag: up raises its notes two semitones");
    auto rest = fresh();
    const int xr = stepX(r, 9);
    rest.down(xr, y);
    rest.hold(200, xr + 80, y);
    rest.up();
    check(rest.count(Kind::StepLock) == 0 && rest.count(Kind::ToggleStep) == 0, "step drag: a rest is left alone");
  }
  {  // the Patterns key opens the Patterns screen
    const auto r = where(f, "steps", "patterns");
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.up();
    check(fg.count(Kind::Open, 0) == 1 && fg.count(Kind::Tool) == 0, "patterns: its key opens the Patterns screen");
  }
  v.choose("sound");
  v.draw(s);
  {  // the Patches key opens the Patches screen
    const auto r = where(f, "sound", "patches");
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.up();
    check(fg.count(Kind::Open, 1) == 1 && fg.count(Kind::Set) == 0, "patches: its key opens the Patches screen");
  }
  {  // the touch helper: on a knob held, not on a tap
    const auto r = where(f, "sound", "volume");
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    stubMillis += 50;
    v.draw(s);
    check(!v.helperShown(), "helper: not at once (a tap shows none)");
    fg.hold(200, r.x + r.w / 2, r.y + r.h / 2 - 30);
    v.draw(s);
    check(v.helperShown(), "helper: a knob held shows it");
    fg.up();
    v.draw(s);
    check(!v.helperShown(), "helper: gone when the finger lifts");
  }
  v.choose("euclid");
  s.drums = true, s.laneCount = 16, s.laneLen = 16;
  v.draw(s);
  {  // Euclid's sixteen lanes: a tap chooses one, a hold mutes it; its steps flip
    auto fg = fresh();
    fg.at("euclid 10");
    fg.up();
    check(fg.count(Kind::EuclidLane, 10) == 1 && fg.count(Kind::EuclidMute) == 0, "euclid: a tap on a lane chooses it");
    fg.at("euclid 10");
    fg.hold(700);
    fg.up();
    check(fg.count(Kind::EuclidMute, 10) == 1, "euclid: a hold on a lane mutes it");
    fg.at("euclid 115");
    fg.hold(700);
    fg.up();
    check(fg.count(Kind::EuclidFlip, 15) == 1 && fg.count(Kind::EuclidMute) == 1, "euclid: a step flips, mutes nothing");
  }
  {  // an encoder at the very bottom of the screen: down goes on turning at the edge, and so does left
    const auto r = where(f, "euclid", "lanes_1");
    auto turned = [](const Finger& fg) {
      int n = 0;
      for (const auto& a : fg.asked)
        if (a.kind == Kind::Turn) n += static_cast<int>(a.value);
      return n;
    };
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h - 20);
    fg.hold(200, r.x + r.w / 2, 718);
    fg.hold(2000);
    v.draw(s);
    check(v.helperShown(), "encoder: turned, it is magnified");
    fg.up();
    check(turned(fg) <= -20, "encoder: held at the bottom edge it keeps turning down");
    auto across = fresh();
    across.down(r.x + r.w / 2, r.y + r.h / 2);
    across.hold(300, r.x + r.w / 2 + 14 * 14, r.y + r.h / 2);
    across.up();
    check(turned(across) >= 12, "encoder: a finger to the right turns it up");
  }
  s.drums = false, s.laneCount = 8;
  v.choose("mixer");
  v.draw(s);
  {  // a fader: a touch moves nothing, a tap goes there, a drag slides it from where it is to both ends
    const int vol1 = table.indexOfNrpn(0x104);
    const auto r = where(f, "mixer", "t1_volume");
    s.values[vol1] = 100;
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h - 40);
    check(s.values[vol1] == 100, "fader: a finger down moves nothing");
    fg.hold(200, r.x + r.w / 2, r.y + r.h - 50);
    check(s.values[vol1] >= 98 && s.values[vol1] <= 106, "fader: a drag begins where it was");
    fg.hold(400, r.x + r.w / 2, 80);
    check(s.values[vol1] == 127, "fader: up to its top");
    fg.hold(400, r.x + r.w / 2, 712);
    fg.up();
    check(s.values[vol1] == 0, "fader: and down to its bottom");
    fg.down(r.x + r.w / 2, r.y + 40);
    fg.up();
    check(s.values[vol1] > 118, "fader: a tap goes there");
  }
  {  // a knob in the bottom row's corner and one in the top row, each to both ends without lifting
    v.choose("steps");
    v.draw(s);
    const int gate = table.indexOfNrpn(0x11B);
    const auto r = where(f, "steps", "gate");
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.hold(300, r.x + r.w / 2, 716);
    fg.hold(1600);
    check(s.values[gate] == table.at(gate).lo, "knob: down to its least at the bottom edge");
    fg.hold(500, r.x + r.w / 2, 70);
    fg.hold(1600);
    fg.up();
    check(s.values[gate] == table.at(gate).hi, "knob: and up to its most");
  }
  v.choose("play");
  v.draw(s);
  {  // the transport: Play is the light and the key
    const auto r = where(f, "play", "play");
    const int play = table.indexOfNrpn(1);
    auto fg = fresh();
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.up();
    check(s.values[play] == 1, "transport: a tap on Play plays");
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.up();
    check(s.values[play] == 0, "transport: a tap on it playing stops");
  }
  {  // the tempo's slider: a tap is one step, a drag reaches both ends though it sits near the corner
    const int bpm = table.indexOfNrpn(0);
    const auto r = where(f, "play", "bpm");
    auto fg = fresh();
    fg.down(r.x + r.w - 20, r.y + r.h / 2);
    fg.up();
    check(s.values[bpm] == 121, "tempo: a tap on its right half is one more");
    fg.down(r.x + 20, r.y + r.h / 2);
    fg.up();
    check(s.values[bpm] == 120, "tempo: on its left half one less");
    fg.down(r.x + r.w / 2, r.y + r.h / 2);
    fg.hold(900);
    v.draw(s);
    check(s.values[bpm] == 120 && v.helperShown(), "tempo: held still it is magnified and stays");
    fg.hold(400, 1262, r.y + r.h / 2);
    fg.hold(100);
    check(s.values[bpm] == 240, "tempo: to its most at the screen's right edge");
    fg.hold(900, 26, r.y + r.h / 2);
    fg.hold(1500);
    fg.up();
    check(s.values[bpm] == 40, "tempo: and to its least at the left");
    s.values[bpm] = 120;
  }
  {  // a finger beside a control finds it: between two keys, on the frame round them
    const auto r = where(f, "play", "panic");
    auto fg = fresh();
    fg.down(r.x + r.w + 8, r.y - 8);
    fg.up();
    check(fg.count(Kind::Set, table.indexOfNrpn(4)) == 1, "reach: the frame beside Panic is Panic's");
  }
  {  // the keys: an octave up, then a key; two fingers, two keys, each let go by its own
    const auto r = where(f, "play", "keys");
    auto fg = fresh();
    fg.down(r.x + 40, r.y + 20);  // the octave up key
    fg.up();
    const int x0 = r.x + 104 + 4;  // the first white key: C3 (48), an octave up C4 (60)
    fg.down(x0, r.y + r.h - 20);
    check(fg.count(Kind::Key, 60) == 1, "keys: an octave up plays C4 where C3 was");
    std::vector<FaceAction> second;
    const int n = v.touchKey(3, x0 + 3 * ((r.w - 104) / 15), r.y + r.h - 20, true, false, s);
    for (int i = 0; i < n; ++i) second.push_back(v.action(i));
    check(n == 1 && second[0].kind == Kind::Key && second[0].index == 65 && second[0].value > 0, "keys: a second finger plays its own key");
    fg.up();
    check(fg.asked.back().kind == Kind::Key && fg.asked.back().index == 60 && fg.asked.back().value == 0, "keys: the first finger lifted lets its key go");
    const int m = v.touchKey(3, 0, 0, false, true, s);
    check(m == 1 && v.action(0).index == 65 && v.action(0).value == 0, "keys: the second lifted lets its own go");
    fg.down(r.x + 40, r.y + r.h - 20);  // the octave down key: back
    fg.up();
  }
  {  // a drum track: the keys are the drum pads, on channel 10
    s.drums = true;
    v.draw(s);
    const auto r = where(f, "play", "keys");
    auto fg = fresh();
    const int pw = (r.w - 42) / 8, ph = (r.h - 6) / 2;
    fg.down(r.x + pw / 2, r.y + ph + 6 + ph / 2);  // the bottom row's first: Kick 1
    fg.up();
    check(fg.count(Kind::Key, FaceAction::KEY_DRUM | 36) == 2, "pads: a drum track's first bottom pad is the kick, on channel 10");
    s.drums = false;
  }
  {  // the touch surface: each finger a place across and up, another finger on the controls meanwhile
    using mc::brain::TouchMap;
    auto put = [&](uint16_t n, float to) { s.values[table.indexOfNrpn(n)] = to; };
    auto get = [&](uint16_t n) { return static_cast<int>(s.values[table.indexOfNrpn(n)]); };
    for (int i = 0; i < 12; ++i) s.pad.ways[i][0] = 20, s.pad.ways[i][1] = 1, std::snprintf(s.pad.presets[i], 13, "P%d", i + 1);
    const auto r = where(f, "touch", "pad");
    v.choose("touch");
    v.draw(s);
    check(v.onPad(r.x + 5, r.y + 5), "touch: the surface knows a finger on it");
    auto say = [&](int n) { return n == 1 ? v.action(0) : FaceAction{}; };
    auto across = [](const FaceAction& a) { return a.index >> 7; };
    auto up = [](const FaceAction& a) { return a.index & 127; };
    const int w = r.w / 15;  // C major, two octaves
    auto a = say(v.touchKey(2, r.x + w / 2, r.y + r.h - 1, true, false, s));
    check(a.kind == Kind::Touch && across(a) == TouchMap::middle(0, 15) && up(a) == 0 && a.value == 0, "touch: the bottom left corner is the first note's column at 0");
    a = say(v.touchKey(4, r.x + r.w - w / 2, r.y + 1, true, false, s));
    check(a.kind == Kind::Touch && across(a) == TouchMap::middle(14, 15) && up(a) == 127 && a.value == 1, "touch: a second finger at the top right, the last at 127");
    check(v.touchKey(2, r.x + w / 2 + 3, r.y + r.h - 1, false, false, s) == 0, "touch: a finger moved within its column asks nothing");
    a = say(v.touchKey(2, r.x + w + w / 2, r.y + r.h / 2, false, false, s));
    check(across(a) == TouchMap::middle(1, 15) && up(a) >= 62 && up(a) <= 65, "touch: slid on, the next note, half way up");
    a = say(v.touchKey(2, r.x + w + w / 2, r.y + r.h + 200, false, false, s));
    check(across(a) == TouchMap::middle(1, 15) && up(a) == 0, "touch: slid off the surface it stays at its edge");
    auto fg = fresh();
    const auto k = where(f, "touch", "touch_beat");
    fg.down(k.x + k.w - 15, k.y + k.h / 2);
    fg.up();
    check(get(0x53) == 1, "touch: another finger works a control meanwhile");
    v.choose("play");
    a = say(v.touchKey(2, 0, 0, false, true, s));
    check(a.kind == Kind::TouchEnd && a.index == 0 && !v.playsKey(2), "touch: a finger lifted on another page still lets go");
    a = say(v.touchKey(4, 0, 0, false, true, s));
    check(a.kind == Kind::TouchEnd && a.index == 1, "touch: and the other");
    put(0x53, 0);

    // what a way sets is chosen beside it, and its setting takes the place of the last one's, a finger held on
    v.choose("touch");
    v.draw(s);
    check(v.targetAt(r.x + 40, r.y + r.h + 40, s).rfind("touch_x", 0) == 0, "ways: across is set under the surface");
    const auto y = where(f, "touch", "touch_y");
    fg.down(y.x + y.w / 2, y.y + 20);
    fg.up();
    check(get(0x5A) == 2, "ways: up is set at its left, a tap above for more");
    fg.down(y.x + y.w / 2, y.y + y.h - 20);
    fg.hold(1500);
    fg.up();
    v.draw(s);
    check(get(0x5A) == 0 && v.targetAt(y.x + 20, y.y + y.h + 60, s) == "touch_none_y", "ways: held below, down to nothing, which has no setting");
    const auto x = where(f, "touch", "touch_x");
    fg.down(x.x + x.w - 15, x.y + x.h / 2);
    fg.up();
    v.draw(s);
    check(get(0x59) == 21 && v.targetAt(x.x + x.w + 60, x.y + 40, s).rfind("touch_chords", 0) == 0, "ways: chords across, their kind beside it");
    fg.down(x.x + 15, x.y + x.h / 2);
    fg.hold(2600);
    fg.up();
    v.draw(s);
    check(get(0x59) == 0, "ways: a hold runs on through settings that come and go");
    put(0x59, 1), put(0x5A, 2);
    v.draw(s);
    check(v.targetAt(k.x + 20, k.y + 20, s).empty(), "ways: no notes, no beat");

    // two values: one finger
    a = say(v.touchKey(3, r.x, r.y + r.h - 1, true, false, s));
    check(a.kind == Kind::Touch && a.index == 0, "values: the bottom left corner is none of either");
    a = say(v.touchKey(3, r.x + r.w + 60, r.y - 30, false, false, s));
    check(a.index == (127 << 7 | 127), "values: past the top right corner, all of both");
    check(v.touchKey(4, r.x + 100, r.y + 60, true, false, s) == 0 && !v.playsKey(4), "values: a second finger does nothing");
    v.touchKey(3, r.x + r.w / 2, r.y + r.h / 2, false, false, s);
    check(std::abs(across(v.action(0)) - 63) <= 1 && std::abs(up(v.action(0)) - 63) <= 1, "values: the middle is half of both");
    v.draw(s);
    // a motion's path over the surface, its place moving on it: drawn once, then only what moves
    s.pad.pathN = 96;
    for (int i = 0; i < 96; ++i) s.pad.path[i][0] = static_cast<uint8_t>(i), s.pad.path[i][1] = 40;
    s.pad.on = true, s.pad.at[0] = 10, s.pad.at[1] = 40;
    a = say(v.touchKey(3, 0, 0, false, true, s));
    check(a.kind == Kind::TouchEnd, "values: lifted, it lets go");
    v.draw(s);
    check(v.dirtyArea() >= r.w * r.h, "motion: its path is drawn when it goes round");
    s.pad.at[0] = 12;
    v.draw(s);
    check(v.dirtyArea() > 0 && v.dirtyArea() < r.w * r.h / 3, "motion: then only where it moves");
    s.pad.pathN = 0, s.pad.on = false;
    v.draw(s);

    // the presets: a tap recalls, a hold asks to write it over and recalls nothing
    const auto p = where(f, "touch", "touch_preset");
    const int fourth = p.x + p.w * 7 / 24;
    fg.asked.clear();
    fg.down(fourth, p.y + 30);
    check(get(0x61) == 1, "presets: nothing yet while the finger is down");
    fg.up();
    check(get(0x61) == 4, "presets: a tap recalls the fourth");
    fg.down(fourth + 100, p.y + 30);
    fg.hold(800);
    fg.up();
    check(fg.count(Kind::TouchPreset, 4) == 1 && get(0x61) == 4, "presets: held, the fifth asks to be written over");
    const auto t = where(f, "touch", "track");
    s.track = 0;
    fg.down(t.x + 20, t.y + 30), fg.up();
    check(fg.count(Kind::SelectTrack, 7) == 1, "track: the one before the first is the last");
    fg.down(t.x + t.w - 20, t.y + 30), fg.up();
    check(fg.count(Kind::SelectTrack) == 2, "track: and the one after");
    const auto b = where(f, "touch", "touch_bars");
    for (int i = 1; i < 4; ++i) fg.down(b.x + 20, b.y + 30), fg.up(), check(get(0x5E) == i % 3, "loop: a tap is the next length");
  }
  {
    // the song: a tap on an entry or a scene goes there, the key at the end of each turns its page
    fifth::FaceState s;
    fifth::FaceView v(table, f);
    v.setBounds(mc::ui::Rect{0, 64, 1280, 656});
    v.choose("song");
    Finger fg{v, s};
    v.draw(s);
    check(v.targetAt(300, 680, s).empty(), "song: none, nothing to touch but the tracks");
    auto& g = s.song;
    g.on = true, g.entries = 24, g.scenes = 12, g.entry = 11;
    for (int i = 0; i < 24; ++i) g.order[i] = {static_cast<uint8_t>(i % 12), 1};
    for (int i = 0; i < 12; ++i) g.scene[i].bars = 4, g.scene[i].entry = static_cast<uint16_t>(12 + i);
    g.scene[10].entry = mc::brain::SongView::NONE;
    v.draw(s);
    fg.at("song_order 1");
    check(fg.asked.empty(), "song: an entry waits for the finger to lift");
    fg.up();
    check(fg.count(Kind::SongGo, 10) == 1, "song: an entry of the page the song is on");
    fg.at("song_order 100"), fg.up();
    v.draw(s);
    fg.at("song_order 1"), fg.up();
    check(fg.count(Kind::SongGo, 19) == 1, "song: More, and one of the next page");
    fg.at("song_scenes 0"), fg.up();
    check(fg.count(Kind::SongGo, 19) == 2, "song: a scene is where the order plays it next");
    fg.at("song_scenes 3"), fg.up();
    check(fg.count(Kind::SongGo, 0x8000 | 10) == 1, "song: a scene the order never plays, by itself");
    g.entry = 12;
    v.draw(s);
    fg.at("song_order 0"), fg.up();
    check(fg.count(Kind::SongGo, 9) == 1, "song: as it goes on, the pages are the song's again");
    // slid along the strip, or held
    const auto to = where(f, "song", "song_order");
    fg.at("song_order 2"), fg.hold(200, to.x + 40, to.y + 30), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_MOVE) == 1 && fg.asked.back().value == 11 * 256 + 9, "song: an entry slid to another's place");
    fg.at("song_order 2"), fg.hold(700), fg.up();
    check(fg.count(Kind::SongMenu, 1) == 1 && fg.asked.back().value == 11, "song: an entry held asks what to do with it");
    fg.at("song_scenes 2"), fg.hold(700), fg.up();
    check(fg.count(Kind::SongMenu, 0) == 1 && fg.asked.back().value == 2 && fg.count(Kind::SongGo) == 5, "song: a scene held too, and it isn't gone to");
    fg.at("song_order 101"), fg.up();
    fg.at("song_scenes 101"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_ADD) == 1 && fg.count(Kind::SongEdit, fifth::FaceAction::SONG_NEW) == 1, "song: the plus, and a new scene");
    fg.at("song_onward 0"), fg.up();
    g.held = true;
    fg.at("song_onward 0"), fg.up();
    check(fg.count(Kind::SongHold) == 2 && fg.asked[fg.asked.size() - 2].value == 1 && fg.asked.back().value == 0, "song: the scene held, and let go on");
    fg.at("song_bars 1"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_BARS) == 1 && fg.asked.back().value == 1, "song: a bar more");
    fg.at("song_times 0"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_TIMES) == 1 && fg.asked.back().value == -1, "song: once less");
    g.entry = 0x8000 | 3;
    v.draw(s);
    fg.at("song_times 0"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_TIMES) == 1, "song: a scene by itself has no repeats");
    fg.at("song_cut 0"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_CUT) == 0, "song: not cut in its first bar");
    g.canCut = true;
    fg.at("song_cut 0"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_CUT) == 1, "song: cut");
    fg.at("song_clips 4"), fg.up();
    check(fg.count(Kind::SelectTrack, 4) == 1, "song: a track's name chooses the track");
    fg.at("song_clips 12"), fg.up();
    check(fg.count(Kind::SongEdit, fifth::FaceAction::SONG_CLIP) == 1 && fg.asked.back().value == 4, "song: its notes, the next of its clips");
  }
  {  // the Library: every place found by where a finger lands, none smaller than one
    namespace lib = fifth::library;
    using Ask = lib::View::Ask;
    lib::View l;
    l.setBounds({0, 64, 1280, 656});
    l.tabs({"Songs", "Scenes", "Patterns", "Instruments", "Touch"});
    std::vector<lib::Item> all;
    for (int i = 0; i < 8; ++i) all.push_back({"song " + std::to_string(i + 1), "", i != 1});
    l.show(0, all, "Playing: song 3");
    for (uint8_t k = 0; k < lib::KEYS; ++k) l.key(static_cast<lib::Key>(k), "Key", k != static_cast<uint8_t>(lib::Key::PutBack));
    // what a tap does at each place, by its columns and rows of 4 pixels: how wide and high each thing is
    std::map<std::string, std::array<int, 4>> found;
    for (int y = 64; y < 720; y += 4)
      for (int x = 0; x < 1280; x += 4) {
        lib::View one = l;
        const Ask a = one.tap(x, y);
        std::string what;
        if (a == Ask::Close) what = "close";
        if (a == Ask::Tab) what = "tab " + std::to_string(one.tapped());
        if (a == Ask::Key) what = "key " + std::to_string(static_cast<int>(one.asked()));
        if (a == Ask::Choose) what = one.item()->name;
        if (what.empty()) continue;
        auto [at, fresh_] = found.try_emplace(what, std::array<int, 4>{x, y, x, y});
        at->second = {std::min(at->second[0], x), std::min(at->second[1], y), std::max(at->second[2], x), std::max(at->second[3], y)};
      }
    bool wide = true;
    for (const auto& [name, r] : found) wide = wide && r[2] - r[0] + 4 >= fifth::FINGER && r[3] - r[1] + 4 >= std::min(fifth::FINGER, 60);
    check(found.size() == 1 + 4 + 4 + 6 && !found.count("key 2") && !found.count("tab 0"), "library: a tab, a key that does something, six of a list and Close");
    check(wide, "library: each as large as a finger");
    const auto more = [&] { return l.tap(300, 680); };
    check(more() == Ask::None && l.tap(100, 180) == Ask::Choose && l.item()->name == "song 7", "library: More shows the next six");
    l.show(0, all, "");
    check(l.item()->name == "song 7", "library: the choice stays by its name");
    all.erase(all.begin() + 6);
    l.show(0, all, "");
    check(l.item()->name == "song 1", "library: gone, the first is chosen");
    l.choose("song 2", true);
    check(l.item()->name == "song 1", "library: one of the card's own by a name, not a preset");
    check(fifth::header::tapped(1000) == fifth::header::Tap::Library && fifth::header::tapped(1200) == fifth::header::Tap::Settings && fifth::header::tapped(700) == fifth::header::Tap::None, "header: its two keys");
  }
  return failures ? 1 : 0;
}
