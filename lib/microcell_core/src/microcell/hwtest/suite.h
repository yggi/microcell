#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "../ui/widgets.h"
#include "checks.h"
#include "layout.h"

// A device's hardware test: its checks, each opened on the screen one by one, decided by itself or by
// your Pass or Fail, with a report on whatever serial the device has. Lifted from fifth's spike
// (devices/fifth/src/main.cpp @ 7eb0874, 17 checks run on a Tab5 on 2026-12-14) so that any microcell
// device with a screen gets the same test: it declares its checks as Check objects, hands over its
// display, a way to print and a font picker, and feeds taps in.
//
// Gfx is the drawing type, LovyanGFX's API (lgfx::LovyanGFX for both a display and a canvas, M5GFX
// alike): fillRect, fillRoundRect, setTextColor(fg, bg), setTextDatum(uint8_t), drawString, textWidth. Pure
// otherwise, so the navigation is tested on the computer with a fake (test/test_hwtest).
namespace mc::hwtest {

template <class Gfx> class Suite;

// One check. A device subclasses it per part it tests; every hook is optional.
template <class Gfx> class Check {
public:
  explicit Check(const CheckDecl& d) : decl(d) {}
  virtual ~Check() = default;
  const CheckDecl decl;

  virtual void start(Suite<Gfx>&) {}           // once, at boot, before anything is drawn
  virtual void open(Suite<Gfx>&) {}            // its panel opens
  virtual void close(Suite<Gfx>&) {}           // its panel closes (another opens, or the list shows)
  virtual void poll(Suite<Gfx>&, uint32_t) {}  // every loop, open or not
  virtual uint8_t actions() const { return 0; }  // its own buttons, up to MAX_ACTIONS
  virtual const char* actionLabel(uint8_t) const { return nullptr; }
  virtual void action(Suite<Gfx>&, uint8_t) {}
  // A touch in its panel, from the panel's corner; `first` on the tap's first moment.
  virtual void touch(Suite<Gfx>&, int, int, bool) {}
  // Its own view, in `view` (below the lines every check has: what it proves, status, detail).
  virtual void draw(Suite<Gfx>&, Gfx&, const Rect&, uint32_t) {}
  virtual uint16_t frameMs() const { return 100; }  // how often its panel redraws while open; 0: every loop
  virtual bool direct() const { return false; }     // draws on the display itself, not on the panel canvas
};

enum class Role : uint8_t { Small, Body, Title };

// The test's colours (RGB565); mc::ui's palette unless the device has its own.
struct Palette {
  uint16_t bg = mc::ui::pal::BG, surface = mc::ui::pal::SURFACE, border = mc::ui::pal::BORDER,
           text = mc::ui::pal::TEXT, muted = mc::ui::pal::MUTED, dim = mc::ui::pal::DIM,
           green = mc::ui::pal::GREEN, red = mc::ui::pal::RED, amber = mc::ui::pal::AMBER,
           cyan = mc::ui::pal::CYAN;
};

template <class Gfx> struct Host {
  const char* device = "device";  // the report's first word: "chipcell check ..."
  const char* title = "hardware test";  // the header
  const char* headline = nullptr;  // the report's first line ("fifth hardware test 0.1, board Tab5")
  void (*print)(const char* line) = nullptr;
  void (*font)(Gfx&, Role) = nullptr;
  // The panel canvas onto the display at `at`; null when the panel is drawn on the display itself.
  void (*pushPanel)(const Rect& at) = nullptr;
  // The header's left: leaves the test (another mode of the firmware). Null: the test is the firmware.
  void (*leave)() = nullptr;
  const char* leaveHint = "tap here to leave";
  Palette pal;
};

namespace detail {
inline uint16_t statusColour(const Palette& p, Status s) {
  switch (s) {
    case Status::Pass: return p.green;
    case Status::Fail: return p.red;
    case Status::Running: return p.amber;
    case Status::Skipped: return p.muted;
    default: return p.dim;
  }
}
// text datums as LovyanGFX numbers them (lgfx::textdatum_t)
static constexpr uint8_t TOP_LEFT = 0, MIDDLE_LEFT = 4, MIDDLE_CENTER = 5, MIDDLE_RIGHT = 6;
}  // namespace detail

template <class Gfx> class Suite {
public:
  enum class Button : uint8_t { Pass, Fail, Skip, Action };

  Suite(const Host<Gfx>& host, Check<Gfx>* const* checks, uint8_t count, CheckState* states, Gfx& display,
        Gfx* panelCanvas, int width, int height)
      : host_(host), checks_(checks), count_(count), states_(states), display_(display), canvas_(panelCanvas),
        layout_(width, height) {}

  // Every check started, the first opened (wide) or the list shown (compact), the whole report printed.
  void begin(uint32_t now) {
    now_ = now;
    for (uint8_t i = 0; i < count_; ++i) checks_[i]->start(*this);
    if (layout_.wide) open(0);
    dirtyAll_ = true;
    reportAll();
  }

  // Every check polled; whatever changed redrawn.
  void loop(uint32_t now) {
    now_ = now;
    for (uint8_t i = 0; i < count_; ++i) checks_[i]->poll(*this, now);
    redraw(now);
  }

  // A tap's first moment, at screen coordinates.
  void press(int x, int y) {
    const Tap t = layout_.tap(x, y, inCheck_, count_, buttonCount());
    switch (t.what) {
      case Hit::Leave:
        if (host_.leave) {
          print("%s leaving the hardware test", host_.device);
          host_.leave();
        }
        break;
      case Hit::Report:
        reportAll();
        showReport_ = true;
        inCheck_ = true;
        dirtyAll_ = true;
        break;
      case Hit::Back: back(); break;
      case Hit::Row: open(static_cast<uint8_t>(t.index)); break;
      case Hit::Button: button(static_cast<uint8_t>(t.index)); break;
      case Hit::Panel:
        if (!showReport_) checks_[selected_]->touch(*this, t.x, t.y, true);
        break;
      default: break;
    }
  }

  // A touch held (after its first moment): only the open check's panel follows it.
  void hold(int x, int y) {
    if (showReport_ || !inCheck_) return;
    const Rect& p = layout_.panel;
    if (p.contains(x, y)) checks_[selected_]->touch(*this, x - p.x, y - p.y, false);
  }

  // A check's status; a change (other than to running) prints its report line.
  void set(uint8_t i, Status s, const char* detail) {
    if (i >= count_) return;
    if (setStatus(states_[i], s, detail, now_)) {
      dirtyList_ = true;
      if (s != Status::Running) report(i);
    }
  }
  void set(const Check<Gfx>& c, Status s, const char* detail) { set(indexOf(c), s, detail); }

  // A live reading as the detail; an untested check becomes running.
  void detail(uint8_t i, const char* fmt, ...) {
    if (i >= count_) return;
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (states_[i].status == Status::Untested) set(i, Status::Running, buf);
    else if (setDetail(states_[i], buf)) dirtyList_ = true;
  }
  template <class... A> void detail(const Check<Gfx>& c, const char* fmt, A... a) { detail(indexOf(c), fmt, a...); }

  Status status(uint8_t i) const { return i < count_ ? states_[i].status : Status::Untested; }
  Status status(const Check<Gfx>& c) const { return status(indexOf(c)); }
  const CheckState& state(uint8_t i) const { return states_[i < count_ ? i : 0]; }
  uint8_t indexOf(const Check<Gfx>& c) const {
    for (uint8_t i = 0; i < count_; ++i)
      if (checks_[i] == &c) return i;
    return count_;
  }
  bool isOpen(const Check<Gfx>& c) const { return inCheck_ && !showReport_ && checks_[selected_] == &c; }
  uint8_t selected() const { return selected_; }
  bool inCheck() const { return inCheck_; }
  bool reportShown() const { return showReport_; }
  uint8_t count() const { return count_; }
  const Layout& layout() const { return layout_; }
  uint32_t now() const { return now_; }
  Tally totals() const { return tally(states_, count_); }

  // The buttons redrawn (a check's labels changed).
  void buttonsChanged() { dirtyButtons_ = true; }
  // Everything redrawn (something else drew over the screen).
  void invalidate() { dirtyAll_ = true; }

  void open(uint8_t i) {
    if (i >= count_) return;
    if (inCheck_ && !showReport_ && i != selected_) checks_[selected_]->close(*this);
    const bool reopen = inCheck_ && !showReport_ && i == selected_;
    selected_ = i;
    showReport_ = false;
    if (!layout_.wide && !inCheck_) dirtyAll_ = true;
    inCheck_ = true;
    if (states_[i].status == Status::Untested) set(i, Status::Running, "");
    if (!reopen) checks_[i]->open(*this);
    dirtyList_ = dirtyButtons_ = dirtyHeader_ = true;
    lastFrame_ = 0;
    framed_ = false;
  }

  // compact: back to the list
  void back() {
    if (layout_.wide) {
      showReport_ = false;
      return;
    }
    if (inCheck_ && !showReport_) checks_[selected_]->close(*this);
    inCheck_ = false;
    showReport_ = false;
    dirtyAll_ = true;
  }

  void print(const char* fmt, ...) {
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (host_.print) host_.print(line);
  }

  void report(uint8_t i) {
    char line[200];
    reportLine(line, sizeof(line), host_.device, checks_[i]->decl, states_[i]);
    if (host_.print) host_.print(line);
  }

  void reportAll() {
    char line[200];
    if (host_.headline) print("%s", host_.headline);
    for (uint8_t i = 0; i < count_; ++i) report(i);
    summaryLine(line, sizeof(line), host_.device, totals());
    if (host_.print) host_.print(line);
  }

  // The buttons the open check shows now, and what each is.
  uint8_t buttonCount() const {
    Button b[MAX_BUTTONS];
    uint8_t a[MAX_BUTTONS];
    return buttons(b, a);
  }

private:
  uint8_t buttons(Button* kind, uint8_t* action) const {
    if (showReport_ || !inCheck_) return 0;
    const Check<Gfx>& c = *checks_[selected_];
    uint8_t n = 0;
    if (c.decl.verdict == Verdict::Yours) {
      kind[n] = Button::Pass, action[n++] = 0;
      kind[n] = Button::Fail, action[n++] = 0;
    }
    kind[n] = Button::Skip, action[n++] = 0;
    const uint8_t acts = c.actions() < MAX_ACTIONS ? c.actions() : MAX_ACTIONS;
    for (uint8_t i = 0; i < acts; ++i)
      if (c.actionLabel(i)) kind[n] = Button::Action, action[n++] = i;
    return n;
  }

  void button(uint8_t b) {
    Button kind[MAX_BUTTONS];
    uint8_t act[MAX_BUTTONS];
    const uint8_t n = buttons(kind, act);
    if (b >= n) return;
    switch (kind[b]) {
      case Button::Pass: set(selected_, Status::Pass, nullptr); break;
      case Button::Fail: set(selected_, Status::Fail, nullptr); break;
      case Button::Skip: set(selected_, Status::Skipped, nullptr); break;
      case Button::Action: checks_[selected_]->action(*this, act[b]); break;
    }
    dirtyButtons_ = true;
  }

  void font(Gfx& g, Role r) {
    if (host_.font) host_.font(g, r);
  }

  void redraw(uint32_t now) {
    const Palette& pal = host_.pal;
    if (dirtyAll_) {
      display_.fillRect(0, 0, layout_.w, layout_.h, pal.bg);
      dirtyAll_ = false;
      dirtyHeader_ = dirtyList_ = dirtyButtons_ = true;
      framed_ = false;
    }
    const bool listShown = layout_.wide || !inCheck_;
    if (dirtyList_) {
      dirtyList_ = false;
      dirtyHeader_ = true;
      if (listShown) drawList();
    }
    if (dirtyHeader_) {
      dirtyHeader_ = false;
      drawHeader();
    }
    if (!inCheck_) return;
    if (dirtyButtons_) {
      dirtyButtons_ = false;
      drawButtons();
    }
    const uint16_t every = showReport_ ? 500 : checks_[selected_]->frameMs();
    if (!framed_ || now - lastFrame_ >= every) {
      framed_ = true;
      lastFrame_ = now;
      drawPanel(now);
    }
  }

  void drawHeader() {
    const Palette& pal = host_.pal;
    Gfx& d = display_;
    const Layout& L = layout_;
    d.fillRect(0, 0, L.w, L.head, pal.surface);
    font(d, Role::Title);
    d.setTextColor(pal.text, pal.surface);
    d.setTextDatum(detail::MIDDLE_LEFT);
    const Tally t = totals();
    char s[96];
    if (L.wide) {
      d.drawString(host_.title, 16, L.head / 2);
      const int titleW = d.textWidth(host_.title) + d.textWidth("  ");
      if (host_.leave) {
        font(d, Role::Small);
        d.setTextColor(pal.muted, pal.surface);
        d.drawString(host_.leaveHint, 16 + titleW, L.head / 2);
      }
      std::snprintf(s, sizeof(s), "%u pass  %u fail  %u skipped  %u open", t.pass, t.fail, t.skipped, t.open);
      font(d, Role::Body);
      d.setTextColor(pal.muted, pal.surface);
      d.setTextDatum(detail::MIDDLE_RIGHT);
      d.drawString(s, L.w - L.reportW - 32, L.head / 2);
    } else {
      if (inCheck_) {
        std::snprintf(s, sizeof(s), "< %s", showReport_ ? "Report" : checks_[selected_]->decl.label);
        d.drawString(s, 6 * L.s, L.head / 2);
      } else {
        d.drawString(host_.title, 6 * L.s, L.head / 2);
      }
      std::snprintf(s, sizeof(s), "%u/%u", t.pass, static_cast<unsigned>(count_));
      font(d, Role::Small);
      d.setTextColor(t.fail ? pal.red : pal.muted, pal.surface);
      d.setTextDatum(detail::MIDDLE_RIGHT);
      d.drawString(s, L.reportButton().x - 6 * L.s, L.head / 2);
    }
    const Rect rb = L.reportButton();
    const uint16_t bg = showReport_ ? pal.border : pal.bg;
    d.fillRoundRect(rb.x, rb.y, rb.w, rb.h, L.wide ? 8 : 4 * L.s, bg);
    font(d, L.wide ? Role::Body : Role::Small);
    d.setTextDatum(detail::MIDDLE_CENTER);
    d.setTextColor(pal.text, bg);
    d.drawString("Report", rb.x + rb.w / 2, rb.y + rb.h / 2);
  }

  void drawList() {
    const Palette& pal = host_.pal;
    Gfx& d = display_;
    const Layout& L = layout_;
    font(d, Role::Body);
    const int dot = L.wide ? 16 : 10 * L.s;
    for (uint8_t i = 0; i < count_ && i < L.capacity(); ++i) {
      const Rect r = L.row(i);
      const bool sel = L.wide && i == selected_;
      const uint16_t bg = sel ? pal.border : pal.bg;
      const uint16_t c = detail::statusColour(host_.pal, states_[i].status);
      d.fillRect(r.x, r.y, r.w, r.h, bg);
      d.fillRoundRect(r.x + (L.wide ? 12 : 6 * L.s), r.y + (r.h - dot) / 2, dot, dot, L.wide ? 4 : 2 * L.s, c);
      d.setTextColor(pal.text, bg);
      d.setTextDatum(detail::MIDDLE_LEFT);
      d.drawString(checks_[i]->decl.label, r.x + (L.wide ? 40 : 22 * L.s), r.y + r.h / 2);
      if (L.wide) {
        d.setTextColor(c, bg);
        d.setTextDatum(detail::MIDDLE_RIGHT);
        d.drawString(statusWord(states_[i].status), r.x + r.w - 12, r.y + r.h / 2);
      }
    }
  }

  void drawButtons() {
    const Palette& pal = host_.pal;
    Gfx& d = display_;
    const Layout& L = layout_;
    d.fillRect(L.buttonRow.x, L.buttonRow.y, L.buttonRow.w, L.buttonRow.h, pal.bg);
    Button kind[MAX_BUTTONS];
    uint8_t act[MAX_BUTTONS];
    const uint8_t n = buttons(kind, act);
    font(d, L.wide ? Role::Title : Role::Small);
    d.setTextDatum(detail::MIDDLE_CENTER);
    for (uint8_t b = 0; b < n; ++b) {
      const Rect r = L.button(b, n);
      const char* label = "";
      uint16_t fill = pal.cyan;
      switch (kind[b]) {
        case Button::Pass: label = "Pass", fill = pal.green; break;
        case Button::Fail: label = "Fail", fill = pal.red; break;
        case Button::Skip: label = "Skip", fill = pal.dim; break;
        case Button::Action: label = checks_[selected_]->actionLabel(act[b]); break;
      }
      d.fillRoundRect(r.x, r.y, r.w, r.h, L.wide ? 10 : 4 * L.s, fill);
      d.setTextColor(pal.bg, fill);
      d.drawString(label ? label : "", r.x + r.w / 2, r.y + r.h / 2);
    }
  }

  void drawPanel(uint32_t now) {
    const Palette& pal = host_.pal;
    const Layout& L = layout_;
    const Check<Gfx>& c = *checks_[selected_];
    const bool direct = !canvas_ || (!showReport_ && c.direct());
    Gfx& g = direct ? display_ : *canvas_;
    const Rect box = direct ? L.panel : Rect{0, 0, L.panel.w, L.panel.h};
    g.fillRect(box.x, box.y, box.w, box.h, pal.surface);
    g.setTextDatum(detail::TOP_LEFT);
    if (showReport_) {
      drawReport(g, box);
    } else {
      const CheckState& st = states_[selected_];
      const int k = L.s;  // compact's size
      const int m = L.wide ? 24 : 6 * k;
      int y = box.y + (L.wide ? 20 : 4 * k);
      if (L.wide) {
        font(g, Role::Title);
        g.setTextColor(pal.text, pal.surface);
        g.drawString(c.decl.label, box.x + m, y);
        y += 56;
      }
      font(g, Role::Small);
      g.setTextColor(pal.muted, pal.surface);
      g.drawString(c.decl.what, box.x + m, y);
      y += L.wide ? 40 : 14 * k;
      font(g, L.wide ? Role::Title : Role::Small);
      g.setTextColor(detail::statusColour(host_.pal, st.status), pal.surface);
      g.drawString(statusWord(st.status), box.x + m, y);
      y += L.wide ? 36 : 0;
      g.setTextColor(pal.text, pal.surface);
      g.drawString(st.detail, box.x + m + (L.wide ? 0 : 52 * k), y);
      y += L.wide ? 48 : 16 * k;
      const Rect view{box.x + m, y, box.w - 2 * m, box.y + box.h - y - (L.wide ? 16 : 4 * k)};
      checks_[selected_]->draw(*this, g, view, now);
    }
    if (!direct && host_.pushPanel) host_.pushPanel(L.panel);
  }

  // The report as it went out, on the screen too: it needs neither a terminal nor a cable.
  void drawReport(Gfx& g, const Rect& box) {
    const Palette& pal = host_.pal;
    const bool wide = layout_.wide;
    const int k = layout_.s;
    const int m = wide ? 24 : 4 * k;
    int y = box.y + (wide ? 16 : 2 * k);
    if (wide) {
      font(g, Role::Title);
      g.setTextColor(pal.text, pal.surface);
      g.drawString("Report", box.x + m, y);
      y += 34;
      font(g, Role::Small);
      g.setTextColor(pal.muted, pal.surface);
      g.drawString("also sent to the serial ports; tap a check to go back", box.x + m, y);
      y += 30;
    }
    font(g, Role::Small);
    char line[200];
    const int step = wide ? 24 : 12 * k;
    for (uint8_t i = 0; i < count_; ++i, y += step) {
      // compact: the device's name left off, the line is long enough
      if (wide) reportLine(line, sizeof(line), host_.device, checks_[i]->decl, states_[i]);
      else std::snprintf(line, sizeof(line), "%s %s%s%s", checks_[i]->decl.id, statusWord(states_[i].status),
                         states_[i].detail[0] ? ": " : "", states_[i].detail);
      g.setTextColor(detail::statusColour(host_.pal, states_[i].status), pal.surface);
      g.drawString(line, box.x + m, y);
    }
    summaryLine(line, sizeof(line), host_.device, totals());
    g.setTextColor(pal.text, pal.surface);
    g.drawString(line, box.x + m, y + (wide ? 8 : 2 * k));
  }

  Host<Gfx> host_;
  Check<Gfx>* const* checks_;
  uint8_t count_;
  CheckState* states_;
  Gfx& display_;
  Gfx* canvas_;
  Layout layout_;
  uint8_t selected_ = 0;
  bool inCheck_ = false;
  bool showReport_ = false;
  bool dirtyAll_ = true, dirtyHeader_ = true, dirtyList_ = true, dirtyButtons_ = true;
  bool framed_ = false;
  uint32_t lastFrame_ = 0;
  uint32_t now_ = 0;
};

}  // namespace mc::hwtest
