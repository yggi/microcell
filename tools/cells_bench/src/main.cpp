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

// Core 0's side of a piece played live: the windows laid each millisecond until core 1 is done.
struct Laying {
  Live* live;
  volatile bool stopped;
};
void layTask(void* arg) {
  auto* l = static_cast<Laying*>(arg);
  auto clock = [] { return esp_timer_get_time(); };
  while (!l->live->done()) {
    l->live->lay(clock);
    vTaskDelay(1);
  }
  l->stopped = true;
  vTaskDelete(nullptr);
}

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
  char l[256];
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
      auto* live = new Live();
      if (live->begin(PIECES[i], &r, st == 1)) {
        Laying laying{live, false};
        xTaskCreatePinnedToCore(layTask, "lay", 16384, &laying, configMAX_PRIORITIES - 3, nullptr, 0);
        live->play(LIVE_SECONDS, clock, wait, &r);
        while (!laying.stopped) vTaskDelay(1);
        live->finish(&r);
      }
      delete live;
      liveLine(l, sizeof(l), r);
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
