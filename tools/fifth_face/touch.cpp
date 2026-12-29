// fifth's face played by a finger on the computer (tools/fifth_face/touch.sh): face_view.h as the
// device runs it, a tap, a hold, a drag on each kind of control, and what each asks of the brain.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "controls.h"
#include "face_view.h"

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
    for (const auto& pn : mc::ui::layoutPanel(*p, inner, 8))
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
  {  // a route: + goes past A+C to bus D, and no further
    const auto r = where(f, "routes", "t3_route");
    auto fg = fresh();
    fg.down(r.x + r.w - 10, r.y + r.h / 2);
    fg.hold(2000);
    fg.up();
    check(s.values[route3] == 4, "route: the last one is bus D");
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
    fg.up();
    check(s.values[mute5] == 1, "tracks: a hold mutes it");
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
    const int top = r.y + r.h + 8;           // the details, below the steps
    const int keysY = top + 64 + 50;          // their keys' lower half (white keys)
    auto fg = fresh();
    fg.down(r.x + 14 + 4, keysY);             // the first white key: C of the step's lowest note's octave
    fg.up();
    check(fg.count(Kind::Key, 60) == 2 && fg.count(Kind::SelectStep, 3) == 1, "details: their first key is C4, on and off, and keeps them");
    const int lockX = r.x + 14 + (r.w - 28) * 56 / 100 + 14 + 20;  // the first lock: Pitch
    fg.down(lockX, top + 64 + 20);
    fg.hold(200, lockX, top + 64 + 20 - 3 * 14 - 4);
    fg.up();
    int turned = 0;
    for (const auto& a : fg.asked)
      if (a.kind == Kind::Turn && a.index == (fifth::ENC_STEP << 8 | 0)) turned += static_cast<int>(a.value);
    check(turned == 3, "details: the pitch lock dragged up three detents");
    fg.down(r.x + r.w - 14 - 50, top + 8 + 20);  // Done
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
  return failures ? 1 : 0;
}
