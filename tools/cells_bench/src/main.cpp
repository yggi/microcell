// The cells bench on a bare ESP32-S3 (README.md): every standalone seed instrument timed on core 1, with nothing else
// running on the board, then the planner laying the examples of profile 1 or less, then each piece the renderer plays
// played live: the planner on core 0, the renderer on core 1, 10 s each in mono and again in stereo, paced to the
// clock. No display, no radio, no sound out. The table goes to the serial port, at boot and again for each line sent
// to it.
//
// Where a board has PSRAM (the psram build), each instrument is timed twice: once with its wave tables and delay lines
// in internal RAM, then once with them in PSRAM. The gap between the two is PSRAM's own cost, with no panel reading it.
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <new>

#include "bench.h"

// microcell's cells library's wave tables and delay lines (render.h MC_CELLS_HOT_MALLOC, set in platformio.ini): in
// internal RAM, or in PSRAM where the run asks for it. Counted for the table.
static volatile bool hotInPsram = false;
static size_t hotInternal = 0, hotPsram = 0, hotFailed = 0;
void* bench_hot_malloc(size_t bytes) {
  if (hotInPsram)
    if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return hotPsram += bytes, p;
  if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) return hotInternal += bytes, p;
  if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) return hotPsram += bytes, p;
  hotFailed += bytes;
  return nullptr;
}
void bench_hot_free(void* p) { heap_caps_free(p); }

namespace {

using namespace cells_bench;

volatile bool asked = true;  // the first run, at boot

constexpr double LIVE_SECONDS = 10;  // a piece, mono and again stereo

// Core 0's side of a piece played live: the windows laid each millisecond until core 1 is done. One task for the whole
// run, made once at boot: a task made for each piece needs 16 KB of internal RAM in one piece each time, and where the
// pieces before have left none that large it is never made, and core 1 waits for it forever (the board fell silent
// after drumtrack, 2026-12-23).
Live* volatile laying = nullptr;  // (the piece core 0 lays now; core 0 sets it back to null once that piece is done)
void layTask(void*) {
  auto clock = [] { return esp_timer_get_time(); };
  for (;;) {
    Live* live = laying;
    if (!live) {
      vTaskDelay(1);
      continue;
    }
    while (!live->done()) {
      live->lay(clock);
      vTaskDelay(1);
    }
    laying = nullptr;
  }
}
TaskHandle_t layer = nullptr;

// A line to the serial port, and to the UART beside it where Serial is the S3's native USB (a DevKitC has both).
void say(const char* s) {
  Serial.println(s);
  Serial.flush();
#if ARDUINO_USB_CDC_ON_BOOT
  Serial0.println(s);
  Serial0.flush();
#endif
}

bool heard(Stream& s) {
  if (!s.available()) return false;
  while (s.available()) s.read();
  return true;
}

void run() {
  char l[384];
  const bool psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
  std::snprintf(l, sizeof(l), "cells bench: %s at %lu MHz, %u KB internal RAM free, %u KB PSRAM; %d instruments, %d Hz, blocks of %d, %d keys",
                CONFIG_IDF_TARGET, static_cast<unsigned long>(getCpuFrequencyMhz()),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                static_cast<unsigned>(heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024), COUNT, RATE, BLOCK, KEYS);
  say(l);
  say(HEAD);
  static Result results[2][COUNT];
  Summary sum[2];
  const char* memory[2] = {"internal", "psram"};
  auto clock = [] { return esp_timer_get_time(); };
  auto pause = [] { vTaskDelay(1); };
  for (int i = 0; i < COUNT; ++i) {
    for (int m = 0; m < (psram ? 2 : 1); ++m) {
      hotInPsram = m == 1;
      hotInternal = hotPsram = hotFailed = 0;
      results[m][i] = measure(ALL[i], clock, pause);
      const int n = line(l, sizeof(l), results[m][i], memory[m]);
      if (n > 0 && static_cast<size_t>(n) < sizeof(l))
        std::snprintf(l + n, sizeof(l) - n, "  hot %uK int %uK ps%s", static_cast<unsigned>(hotInternal / 1024), static_cast<unsigned>(hotPsram / 1024),
                      hotFailed ? " (out of memory)" : "");
      say(l);
      sum[m].add(results[m][i]);
    }
    if (i + 1 == VOXCELL) {
      for (int m = 0; m < (psram ? 2 : 1); ++m) {
        const int n = std::snprintf(l, sizeof(l), "vox-cell's three, ");
        sum[m].text(l + n, sizeof(l) - n, memory[m]);
        say(l);
      }
    }
  }
  for (int m = 0; m < (psram ? 2 : 1); ++m) {
    const int n = std::snprintf(l, sizeof(l), "all, ");
    sum[m].text(l + n, sizeof(l) - n, memory[m]);
    say(l);
  }
  // the planner, on this core as core 0 would run it (nothing else runs here)
  say(PIECE_HEAD);
  static PieceResult pieces[PIECE_COUNT];
  PieceSummary ps;
  for (int i = 0; i < PIECE_COUNT; ++i) {
    pieces[i] = measurePiece(PIECES[i], clock, pause);
    pieceLine(l, sizeof(l), pieces[i]);
    say(l);
    ps.add(pieces[i]);
  }
  ps.text(l, sizeof(l));
  say(l);
  // live: the planner on core 0 beside Arduino's loop, the renderer here on core 1, paced to the clock
  say(LIVE_HEAD);
  static LiveResult played[2][PIECE_COUNT];
  LiveSummary ls[2];
  ls[1].what = "live, stereo";
  auto wait = [](int64_t us) {
    const int64_t until = esp_timer_get_time() + us;
    if (us > 2000) vTaskDelay(pdMS_TO_TICKS(us / 1000 - 1));
    while (esp_timer_get_time() < until) {
    }
  };
  for (int i = 0; i < PIECE_COUNT; ++i)
    for (int st = 0; st < 2; ++st) {
      LiveResult& r = played[st][i];
      r = LiveResult{};
      auto* live = new (std::nothrow) Live();
      bool stuck = false;
      if (!live) r.piece = &PIECES[i], r.why = "no memory for it";
      else if (!layer) r.piece = &PIECES[i], r.why = "no task on core 0 to lay it";
      else if (live->begin(PIECES[i], &r, st == 1)) {
        laying = live;
        live->play(LIVE_SECONDS, clock, wait, &r);
        // (core 0 lays its window and sees it done within a few ms; a second longer is a planner that never returns)
        const int64_t until = esp_timer_get_time() + 1000000;
        while (laying && esp_timer_get_time() < until) vTaskDelay(1);
        stuck = laying != nullptr;
        live->finish(&r);
      }
      if (stuck) {
        // (left as it is, core 0 still in it; the run goes on to say so, and stops)
        r.ok = false, r.why = "core 0's planner never came back from its window";
        liveLine(l, sizeof(l), r);
        say(l);
        say("cells bench: stopped; reset the board to run it again");
        return;
      }
      delete live;
      const int n = liveLine(l, sizeof(l), r);
      if (n > 0 && static_cast<size_t>(n) < sizeof(l))
        std::snprintf(l + n, sizeof(l) - n, "  internal free %uK, largest %uK", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
      say(l);
      ls[st].add(r);
    }
  for (auto& x : ls) {
    x.text(l, sizeof(l));
    say(l);
  }
  say("cells bench: done; send any line to run it again");
}

// The bench's own task, on core 1, where nothing else runs: Arduino's loop and the system's events are on core 0.
void task(void*) {
  for (;;) {
    if (asked) {
      asked = false;
      run();
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial0.begin(115200);
#endif
  delay(3000);  // time for a monitor to open on native USB
  xTaskCreatePinnedToCore(layTask, "lay", 16384, nullptr, configMAX_PRIORITIES - 3, &layer, 0);
  xTaskCreatePinnedToCore(task, "bench", 16384, nullptr, configMAX_PRIORITIES - 2, nullptr, 1);
}

void loop() {
  bool any = heard(Serial);
#if ARDUINO_USB_CDC_ON_BOOT
  any = heard(Serial0) || any;
#endif
  if (any) asked = true;
  delay(20);
}
