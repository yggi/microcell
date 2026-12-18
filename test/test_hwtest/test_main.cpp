#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include <microcell/hwtest/suite.h>

using namespace mc::hwtest;

void setUp() {}
void tearDown() {}

// A screen that keeps what was written on it, as text.
struct FakeGfx {
  std::vector<std::string> strings;
  int fills = 0;
  void fillRect(int, int, int, int, uint16_t) { ++fills; }
  void fillRoundRect(int, int, int, int, int, uint16_t) { ++fills; }
  void setTextColor(uint16_t, uint16_t) {}
  void setTextDatum(uint8_t) {}
  void drawString(const char* s, int, int) { strings.emplace_back(s); }
  int textWidth(const char* s) { return static_cast<int>(std::strlen(s)) * 6; }
  bool drew(const char* s) const {
    for (const auto& x : strings)
      if (x.find(s) != std::string::npos) return true;
    return false;
  }
};

static std::vector<std::string> printed;
static void printTo(const char* l) { printed.emplace_back(l); }
static bool left = false;
static void leaveTest() { left = true; }

struct Probe : Check<FakeGfx> {
  using Check::Check;
  int starts = 0, opens = 0, closes = 0, polls = 0, acted = -1, touches = 0, lastX = -1, lastY = -1;
  bool firstTouch = false;
  void clear() { starts = opens = closes = polls = touches = 0, acted = lastX = lastY = -1, firstTouch = false; }
  void start(Suite<FakeGfx>&) override { ++starts; }
  void open(Suite<FakeGfx>&) override { ++opens; }
  void close(Suite<FakeGfx>&) override { ++closes; }
  void poll(Suite<FakeGfx>&, uint32_t) override { ++polls; }
  uint8_t actions() const override { return 2; }
  const char* actionLabel(uint8_t i) const override { return i ? "Again" : "Play"; }
  void action(Suite<FakeGfx>&, uint8_t i) override { acted = i; }
  void touch(Suite<FakeGfx>&, int x, int y, bool first) override {
    ++touches, lastX = x, lastY = y, firstTouch = first;
  }
};

static Probe chip({"chip", "Chip", "the chip and its memory", Verdict::Auto});
static Probe speaker({"speaker", "Speaker", "a tone on the speaker", Verdict::Yours});
static Probe sd({"sd", "microSD", "a card mounts", Verdict::Auto});
static Check<FakeGfx>* const CHECKS[] = {&chip, &speaker, &sd};

static Host<FakeGfx> host() {
  Host<FakeGfx> h;
  h.device = "pocketcell";
  h.title = "pocketcell test";
  h.headline = "pocketcell hardware test 0.0.1, board CYD";
  h.print = printTo;
  h.leave = leaveTest;
  return h;
}

static void reset() {
  printed.clear();
  left = false;
  for (Probe* p : {&chip, &speaker, &sd}) p->clear();
}

// ---------------------------------------------------------------- layout

void test_wide_layout_is_fifths_spike_at_720() {
  Layout L(1280, 720);
  TEST_ASSERT_TRUE(L.wide);
  TEST_ASSERT_EQUAL_INT(56, L.head);
  TEST_ASSERT_EQUAL_INT(440, L.listW);
  TEST_ASSERT_EQUAL_INT(456, L.panel.x);
  TEST_ASSERT_EQUAL_INT(64, L.panel.y);
  TEST_ASSERT_EQUAL_INT(1280 - 456 - 8, L.panel.w);
  TEST_ASSERT_EQUAL_INT(560, L.panel.h);
  TEST_ASSERT_EQUAL_INT(640, L.buttonRow.y);
  const Rect b1 = L.button(1, 4);
  TEST_ASSERT_EQUAL_INT(456 + 190 + 12, b1.x);
  TEST_ASSERT_EQUAL_INT(190, b1.w);
  // five buttons don't fit at 190 px: shared out
  TEST_ASSERT_TRUE(L.button(4, 5).x + L.button(4, 5).w <= L.buttonRow.x + L.buttonRow.w);
  TEST_ASSERT_EQUAL_INT(64 + 2 * 36, L.row(2).y);
}

void test_compact_layout_has_two_columns_and_fits_the_screen() {
  Layout L(320, 240);
  TEST_ASSERT_FALSE(L.wide);
  TEST_ASSERT_EQUAL_INT(2, L.columns());
  TEST_ASSERT_TRUE(L.capacity() >= 14);
  const Rect last = L.row(L.capacity() - 1);
  TEST_ASSERT_EQUAL_INT(160, last.x);
  TEST_ASSERT_TRUE(last.y + last.h <= 240);
  TEST_ASSERT_EQUAL_INT(240, L.buttonRow.y + L.buttonRow.h);
  TEST_ASSERT_EQUAL_INT(L.buttonRow.y, L.panel.y + L.panel.h);
  const Rect b = L.button(4, 5);
  TEST_ASSERT_TRUE(b.x + b.w <= 320);
}

void test_compact_layout_doubles_on_a_square_480() {
  Layout small(320, 240);
  TEST_ASSERT_EQUAL_INT(1, small.s);
  Layout L(480, 480);  // vox-cell's 4-inch panel: compact, every size twice the CYD's
  TEST_ASSERT_FALSE(L.wide);
  TEST_ASSERT_EQUAL_INT(2, L.s);
  TEST_ASSERT_EQUAL_INT(48, L.head);
  TEST_ASSERT_EQUAL_INT(60, L.rowH);
  TEST_ASSERT_EQUAL_INT(72, L.buttonRow.h);
  TEST_ASSERT_EQUAL_INT(480, L.buttonRow.y + L.buttonRow.h);
  TEST_ASSERT_TRUE(L.capacity() >= 12);
  const Rect last = L.row(L.capacity() - 1);
  TEST_ASSERT_EQUAL_INT(240, last.x);
  TEST_ASSERT_TRUE(last.y + last.h <= 480);
  const Rect rb = L.reportButton();
  TEST_ASSERT_TRUE(rb.x + rb.w <= 480 && rb.y + rb.h <= L.head);
  TEST_ASSERT_EQUAL(Hit::Report, L.tap(470, 20, false, 12, 0).what);
  TEST_ASSERT_EQUAL(Hit::Row, L.tap(L.row(11).x + 5, L.row(11).y + 5, false, 12, 0).what);
}

void test_compact_taps() {
  Layout L(320, 240);
  // in the list: rows, the header's left leaves, its right half is Report
  Tap t = L.tap(L.row(8).x + 5, L.row(8).y + 5, false, 13, 0);
  TEST_ASSERT_EQUAL(Hit::Row, t.what);
  TEST_ASSERT_EQUAL_INT(8, t.index);
  TEST_ASSERT_EQUAL(Hit::Leave, L.tap(10, 10, false, 13, 0).what);
  TEST_ASSERT_EQUAL(Hit::Report, L.tap(300, 10, false, 13, 0).what);
  TEST_ASSERT_EQUAL(Hit::None, L.tap(L.row(13).x + 5, L.row(13).y + 5, false, 13, 0).what);
  // in a check: Back, the panel from its corner, the buttons
  TEST_ASSERT_EQUAL(Hit::Back, L.tap(10, 10, true, 13, 3).what);
  t = L.tap(100, 60, true, 13, 3);
  TEST_ASSERT_EQUAL(Hit::Panel, t.what);
  TEST_ASSERT_EQUAL_INT(100, t.x);
  TEST_ASSERT_EQUAL_INT(60 - L.panel.y, t.y);
  const Rect b2 = L.button(2, 3);
  t = L.tap(b2.x + 2, b2.y + 2, true, 13, 3);
  TEST_ASSERT_EQUAL(Hit::Button, t.what);
  TEST_ASSERT_EQUAL_INT(2, t.index);
}

void test_wide_taps_reach_list_and_panel_at_once() {
  Layout L(1280, 720);
  TEST_ASSERT_EQUAL(Hit::Row, L.tap(100, 64 + 36 * 3 + 5, true, 17, 4).what);
  TEST_ASSERT_EQUAL(Hit::Panel, L.tap(600, 300, true, 17, 4).what);
  TEST_ASSERT_EQUAL(Hit::Leave, L.tap(100, 20, true, 17, 4).what);  // never Back when wide
}

// ---------------------------------------------------------------- the suite

void test_begin_starts_every_check_and_prints_the_report() {
  reset();
  FakeGfx d;
  CheckState states[3];
  Suite<FakeGfx> s(host(), CHECKS, 3, states, d, nullptr, 320, 240);
  s.begin(0);
  TEST_ASSERT_EQUAL_INT(1, chip.starts);
  TEST_ASSERT_EQUAL_INT(1, sd.starts);
  TEST_ASSERT_FALSE(s.inCheck());  // compact starts on the list
  TEST_ASSERT_EQUAL_STRING("pocketcell hardware test 0.0.1, board CYD", printed[0].c_str());
  TEST_ASSERT_EQUAL_STRING("pocketcell check chip untested", printed[1].c_str());
  TEST_ASSERT_EQUAL_STRING("pocketcell summary 0 pass, 0 FAIL, 0 skipped, 3 open", printed.back().c_str());
  s.loop(10);
  TEST_ASSERT_TRUE(d.drew("pocketcell test"));
  TEST_ASSERT_TRUE(d.drew("microSD"));
  TEST_ASSERT_EQUAL_INT(1, sd.polls);
}

void test_wide_begin_opens_the_first_check() {
  reset();
  FakeGfx d;
  CheckState states[3];
  Suite<FakeGfx> s(host(), CHECKS, 3, states, d, nullptr, 1280, 720);
  s.begin(0);
  TEST_ASSERT_TRUE(s.inCheck());
  TEST_ASSERT_EQUAL_INT(1, chip.opens);
  TEST_ASSERT_EQUAL(Status::Running, s.status(0));
}

void test_your_verdict_skip_and_actions() {
  reset();
  FakeGfx d;
  CheckState states[3];
  Suite<FakeGfx> s(host(), CHECKS, 3, states, d, nullptr, 320, 240);
  s.begin(0);
  const Layout& L = s.layout();
  s.press(L.row(1).x + 4, L.row(1).y + 4);  // Speaker
  TEST_ASSERT_TRUE(s.inCheck());
  TEST_ASSERT_EQUAL_INT(1, s.selected());
  TEST_ASSERT_EQUAL_INT(1, speaker.opens);
  TEST_ASSERT_EQUAL_UINT8(5, s.buttonCount());  // Pass Fail Skip Play Again
  s.loop(20);
  TEST_ASSERT_TRUE(d.drew("< Speaker"));
  TEST_ASSERT_TRUE(d.drew("Again"));
  const Rect play = L.button(3, 5);
  s.press(play.x + 2, play.y + 2);
  TEST_ASSERT_EQUAL_INT(0, speaker.acted);
  printed.clear();
  const Rect pass = L.button(0, 5);
  s.press(pass.x + 2, pass.y + 2);
  TEST_ASSERT_EQUAL(Status::Pass, s.status(1));
  TEST_ASSERT_EQUAL_STRING("pocketcell check speaker pass", printed.back().c_str());

  // an auto check has no Pass or Fail: Skip, then its actions
  s.press(5, 5);  // Back
  TEST_ASSERT_FALSE(s.inCheck());
  TEST_ASSERT_EQUAL_INT(1, speaker.closes);
  s.press(L.row(2).x + 4, L.row(2).y + 4);
  TEST_ASSERT_EQUAL_UINT8(3, s.buttonCount());
  const Rect skip = L.button(0, 3);
  s.press(skip.x + 2, skip.y + 2);
  TEST_ASSERT_EQUAL(Status::Skipped, s.status(2));
}

void test_panel_touches_go_to_the_open_check_from_its_corner() {
  reset();
  FakeGfx d;
  CheckState states[3];
  Suite<FakeGfx> s(host(), CHECKS, 3, states, d, nullptr, 320, 240);
  s.begin(0);
  s.open(0);
  s.press(50, 100);
  TEST_ASSERT_EQUAL_INT(1, chip.touches);
  TEST_ASSERT_TRUE(chip.firstTouch);
  TEST_ASSERT_EQUAL_INT(100 - s.layout().panel.y, chip.lastY);
  s.hold(60, 110);
  TEST_ASSERT_EQUAL_INT(2, chip.touches);
  TEST_ASSERT_FALSE(chip.firstTouch);
  TEST_ASSERT_EQUAL_INT(60, chip.lastX);
}

void test_report_view_leave_and_details() {
  reset();
  FakeGfx d;
  CheckState states[3];
  Suite<FakeGfx> s(host(), CHECKS, 3, states, d, nullptr, 320, 240);
  s.begin(0);
  s.set(sd, Status::Fail, "no card");
  TEST_ASSERT_EQUAL_STRING("pocketcell check sd FAIL: no card", printed.back().c_str());
  s.detail(chip, "ESP32 rev %d, %u KB free", 3, 180u);
  TEST_ASSERT_EQUAL(Status::Running, s.status(chip));
  TEST_ASSERT_EQUAL_STRING("ESP32 rev 3, 180 KB free", s.state(0).detail);
  printed.clear();
  s.press(300, 10);  // Report
  TEST_ASSERT_TRUE(s.reportShown());
  TEST_ASSERT_EQUAL_STRING("pocketcell summary 0 pass, 1 FAIL, 0 skipped, 2 open", printed.back().c_str());
  s.loop(30);
  TEST_ASSERT_TRUE(d.drew("sd FAIL: no card"));
  TEST_ASSERT_EQUAL_UINT8(0, s.buttonCount());
  s.press(5, 5);  // Back from the report: the list
  TEST_ASSERT_FALSE(s.inCheck());
  s.press(5, 5);  // Leave
  TEST_ASSERT_TRUE(left);
}

// ---------------------------------------------------------------- the bookkeeping (from fifth's test_checks)

void test_status_moves_and_reports_changes() {
  CheckState st;
  TEST_ASSERT_TRUE(setStatus(st, Status::Running, "waiting", 10));
  TEST_ASSERT_FALSE(setStatus(st, Status::Running, "waiting", 20));
  TEST_ASSERT_EQUAL_UINT32(10, st.changedMs);
  TEST_ASSERT_TRUE(setStatus(st, Status::Running, "1 device", 30));
  TEST_ASSERT_TRUE(setStatus(st, Status::Pass, nullptr, 40));
  TEST_ASSERT_EQUAL_STRING("1 device", st.detail);
  TEST_ASSERT_FALSE(setDetail(st, "1 device"));
  TEST_ASSERT_TRUE(setDetail(st, "2 devices"));
  TEST_ASSERT_EQUAL(Status::Pass, st.status);
}

void test_detail_is_cut_not_overrun() {
  CheckState st;
  char longText[200];
  memset(longText, 'x', sizeof(longText) - 1);
  longText[sizeof(longText) - 1] = '\0';
  setStatus(st, Status::Fail, longText, 1);
  TEST_ASSERT_EQUAL_size_t(sizeof(st.detail) - 1, strlen(st.detail));
}

void test_report_lines_name_the_device() {
  const CheckDecl usb = {"usb_host", "USB-A host", "devices enumerate", Verdict::Auto};
  CheckState st;
  setStatus(st, Status::Pass, "2 devices, 1 MIDI", 1);
  char line[160];
  reportLine(line, sizeof(line), "fifth", usb, st);
  TEST_ASSERT_EQUAL_STRING("fifth check usb_host pass: 2 devices, 1 MIDI", line);
  CheckState bare;
  reportLine(line, sizeof(line), "fifth", usb, bare);
  TEST_ASSERT_EQUAL_STRING("fifth check usb_host untested", line);
}

void test_level_bar_and_jitter() {
  char bar[16];
  levelBar(bar, sizeof(bar), 0.5f, 10);
  TEST_ASSERT_EQUAL_STRING("[#####-----]", bar);
  levelBar(bar, sizeof(bar), 2.0f, 4);
  TEST_ASSERT_EQUAL_STRING("[####]", bar);
  levelBar(bar, 4, 0.5f, 10);
  TEST_ASSERT_EQUAL_STRING("", bar);
  JitterMeter j;
  j.reset(1000);
  j.tick(0);
  j.tick(1100);
  j.tick(2000);
  TEST_ASSERT_EQUAL_UINT32(100, j.worstUs());
  TEST_ASSERT_EQUAL_UINT32(100, j.meanUs());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_wide_layout_is_fifths_spike_at_720);
  RUN_TEST(test_compact_layout_has_two_columns_and_fits_the_screen);
  RUN_TEST(test_compact_layout_doubles_on_a_square_480);
  RUN_TEST(test_compact_taps);
  RUN_TEST(test_wide_taps_reach_list_and_panel_at_once);
  RUN_TEST(test_begin_starts_every_check_and_prints_the_report);
  RUN_TEST(test_wide_begin_opens_the_first_check);
  RUN_TEST(test_your_verdict_skip_and_actions);
  RUN_TEST(test_panel_touches_go_to_the_open_check_from_its_corner);
  RUN_TEST(test_report_view_leave_and_details);
  RUN_TEST(test_status_moves_and_reports_changes);
  RUN_TEST(test_detail_is_cut_not_overrun);
  RUN_TEST(test_report_lines_name_the_device);
  RUN_TEST(test_level_bar_and_jitter);
  return UNITY_END();
}
