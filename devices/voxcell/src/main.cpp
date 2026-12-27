// vox-cell: an ambient synth on the Guition ESP32-4848S040 (a 4-inch 480 x 480 touch panel on an
// ESP32-S3). It boots into the instrument (play.h: the field of the Game of Life as its score); the
// board's hardware and capabilities test (hardware_test.h, on mc::hwtest) is its other mode: the
// panel, five-finger touch, I2S sound to the speaker or a DAC on header H1, the synth bench, frames,
// steady sound, microSD, DIN MIDI on UART0 and Wi-Fi.
//
// Serial (115200, the CH340 on the USB-C): a console (lib microcell/rt/console.h); "help" lists its commands.
// Playing: the sound's and the screen's load ("load"), the optional parts on and off ("parts", "baseline",
// "only", "on", "off"), a fixture of steady notes ("fix N"), the governor ("gov"), measurement plans
// ("probes", "probe PLAN"), and the settings ("vol", "voice", "perc", "room", "test"). In the test, the report as
// checks change, "report" prints it all, "pclk N" (6-20) sets the panel's pixel clock and restarts. With MIDI
// on (the bottom-left ring's "midi"), UART0 is MIDI's at 31250 and the console is silent.
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_heap_caps.h>

#include <new>

#include <microcell/ota/tag.h>
#include <microcell/rt/arena.h>
#include <microcell/rt/console.h>
#include <microcell/rt/memory.h>
#include <microcell/rt/parts.h>
#include <microcell/rt/probe.h>
#include <microcell/rt/report.h>

#include "hardware_test.h"
#include "play.h"

#ifndef VOXCELL_VERSION
#define VOXCELL_VERSION "0.0.1-test"
#endif

MC_IMAGE_TAG("voxcell");
MC_RT_COUNT_ALLOCATIONS()

namespace {

using namespace voxcell;

Preferences prefs;
board::Display display;
mc::in::Gt911 touch;
Suite* suite = nullptr;
play::Play* player = nullptr;  // the instrument; null in the hardware test
// The open check's panel, drawn off screen and copied onto the frame in one go: drawn straight onto the
// frame the panel shows, it flickered as each area was cleared and drawn again (the first run)
lgfx::LGFX_Sprite* panel = nullptr;
static void pushPanel(const mc::hwtest::Rect& at) { panel->pushSprite(at.x, at.y); }
char headline[96];

void printLine(const char* line) {
  if (!hw.midiMode && !(player && player->midi)) Serial.println(line);
}

mc::rt::Console console("voxcell", printLine);
mc::rt::Parts parts;
mc::rt::Probe probe(console);
volatile bool touchOn = true;
TaskHandle_t loopTask = nullptr;
// The sound task's arena (lib microcell/rt/arena.h): one block of internal RAM reserved at boot, before anything
// fragments the heap; the voice's notes allocate from it (memory::install, in the task). `mem` says how much it holds.
mc::rt::Arena soundArena;
constexpr size_t ARENA_BYTES = 14 * 1024;
mc::rt::Memory memSeen, probeMem;  // the memory at the last "mem", and as a probe's span began
bool memRead = false;

mc::rt::Memory readMemory() {
  const TaskHandle_t tasks[] = {player ? player->soundTask : nullptr, loopTask};
  return mc::rt::memory::read(tasks, 2);
}
uint32_t keptPclk = 12000000;  // the pixel clock prefs keep ("pclk"); the parts' "scan" off lowers it
static constexpr uint32_t SCAN_OFF_HZ = 2000000;

// small: Font2 (16 px), body and titles: Font4 (26 px); twice the CYD's, as the layout is
void font(Gfx& g, mc::hwtest::Role r) {
  g.setTextSize(1);
  g.setFont(r == mc::hwtest::Role::Small ? static_cast<const lgfx::IFont*>(&fonts::Font2) : &fonts::Font4);
}

void pollCommands() {
  if (hw.midiMode || (player && player->midi)) return;  // UART0 is MIDI's
  while (Serial.available()) console.feed(Serial.read());
}

void waitABit() { vTaskDelay(1); }

// The sound's report (from its task) and the screen's (this loop's own)
void takeReports(mc::rt::Report& sound, mc::rt::Report& screen) {
  player->sound.take(sound, waitABit, 50);
  screen = player->loopTime.takeNow();
}

void printLoad() {
  mc::rt::Report s, f;
  takeReports(s, f);
  mc::rt::printReport(console, s);
  mc::rt::printReport(console, f);
  const mc::rt::Memory m = readMemory();
  console.printf("memory: internal %lu B free (at least %lu, largest block %lu), psram %lu B free; stalls: %lu (stalls lists them)",
                 static_cast<unsigned long>(m.internal.freeB), static_cast<unsigned long>(m.internal.minFreeB),
                 static_cast<unsigned long>(m.internal.largestB), static_cast<unsigned long>(m.psram.freeB),
                 static_cast<unsigned long>(player->sound.stallCount()));
  mc::rt::printGovernor(console, player->gov);
  char l[160];
  parts.describe(l, sizeof(l));
  console.printf("parts: %s; fixture %d notes; pixel clock %lu MHz", l, player->fixWanted,
                 static_cast<unsigned long>(display.panel.pclkHz / 1000000));
  {
    const auto dn = player->drawnSince;
    player->drawnSince = {};
    const unsigned long fr = dn.frames ? dn.frames : 1;
    console.printf("screen frames since the last load: %lu (%lu of them the dream's, drawn whole); a frame %lu tiles whole and %lu cells alone, pushed in %lu us",
                   static_cast<unsigned long>(dn.frames), static_cast<unsigned long>(dn.dream), static_cast<unsigned long>(dn.tiles / fr),
                   static_cast<unsigned long>(dn.cells / fr), static_cast<unsigned long>(dn.pushUs / fr));
  }
  const Engine& e = *player->engine;
  static uint32_t pressSeen = 0, pressUsSeen = 0, releaseSeen = 0, releaseUsSeen = 0;
  const uint32_t p = e.presses() - pressSeen, r = e.releases() - releaseSeen;
  console.printf("voice notes since the last load: %lu pressed, %lu us each; %lu let go, %lu us each", static_cast<unsigned long>(p),
                 static_cast<unsigned long>(p ? (e.pressUs() - pressUsSeen) / p : 0), static_cast<unsigned long>(r),
                 static_cast<unsigned long>(r ? (e.releaseUs() - releaseUsSeen) / r : 0));
  pressSeen = e.presses(), pressUsSeen = e.pressUs(), releaseSeen = e.releases(), releaseUsSeen = e.releaseUs();
  if (player->voiceWhy) console.printf("no voice: %s", player->voiceWhy);
  else
    console.printf("voice: %d of %d notes sounding (%d now, with what is shed); set up in %lu ms on core 1; its tables %u KB in internal RAM (%u KB moved there by heat), %u KB in PSRAM; internal RAM free %u KB",
                   e.voiceSounding(), e.notesOfVoice(), e.effectiveNotes(), static_cast<unsigned long>(player->voiceSetupMs),
                   static_cast<unsigned>(mc::rt::place::stats.fast / 1024), static_cast<unsigned>(player->voiceWarmed / 1024), static_cast<unsigned>(mc::rt::place::stats.slow / 1024),
                   static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
}

// The measurement plans (probe.h): each with the fixture's steady notes and the governor held, so a row's
// change is its part's alone
const mc::rt::Probe::Step PARTS_STEPS[] = {
    {"core", "baseline"},  // the sound task's loop, the upsampler and the samples: every part off, the scan slowed
    {"pads", "only pads"},
    {"reverb", "only reverb"},
    {"voice", "only voice"},
    {"grains", "only grains"},
    {"drums", "only drums"},
    {"sound", "only pads reverb voice grains drums"},
    {"+field", "on field"},
    {"+touch", "on touch"},
    {"+scan", "on scan"},
    {"+draw", "on draw"},
};
const mc::rt::Probe::Step VOICES_STEPS[] = {
    {"notes 0", "notes 0"}, {"notes 1", "notes 1"}, {"notes 2", "notes 2"}, {"notes 3", "notes 3"}, {"notes 4", "notes 4"},
    {"notes 5", "notes 5"}, {"notes 6", "notes 6"}, {"notes 7", "notes 7"}, {"notes 8", "notes 8"},
};
const mc::rt::Probe::Step SCAN_STEPS[] = {
    {"scan 2 MHz", "scan 2"},  {"scan 6 MHz", "scan 6"},   {"scan 9 MHz", "scan 9"},
    {"scan 12 MHz", "scan 12"}, {"scan 16 MHz", "scan 16"}, {"12 + draw", "scan 12; on draw field touch"},
};
const mc::rt::Probe::Step GOVERNOR_STEPS[] = {
    {"calm", "fix 4; notes 4"},
    {"overload", "fix 12; notes 8"},
    {"calm again", "fix 4; notes 4"},
};
const mc::rt::Probe::Step MEMORY_STEPS[] = {
    {"field", "fix 0; notes kept"}, {"12 notes", "fix 12; notes 8"}, {"field 2", "fix 0; notes kept"}, {"12 notes 2", "fix 12; notes 8"},
    {"field 3", "fix 0; notes kept"}, {"12 notes 3", "fix 12; notes 8"}, {"field 4", "fix 0; notes kept"}, {"12 notes 4", "fix 12; notes 8"},
    {"field 5", "fix 0; notes kept"},
};
constexpr const char* TEARDOWN = "on all; scan kept; fix 0; notes kept; gov auto";

void addProbes() {
  probe.columns[0] = "mean";
  probe.columns[1] = "worst";
  probe.columns[2] = "voice";
  probe.columns[3] = "shed";
  probe.columns[4] = "underruns";
  probe.columns[5] = "draw";
  probe.columns[6] = "int KB";
  probe.columns[7] = "c1 alloc/s";
  probe.columnCount = 8;
  probe.start = [] {
    mc::rt::Report s, f;
    takeReports(s, f);
    probeMem = readMemory();
  };
  probe.finish = [](const char*, float* v) {
    mc::rt::Report s, f;
    takeReports(s, f);
    mc::rt::printReport(console, s);
    v[0] = static_cast<float>(s.meanUs()), v[1] = static_cast<float>(s.block.worstUs);
    v[2] = static_cast<float>(s.meanUs(static_cast<size_t>(s.find("voice"))));
    v[3] = static_cast<float>(player->gov.depth());
    mc::rt::printGovernor(console, player->gov);
    v[4] = static_cast<float>(s.underruns);
    const int draw = f.find("draw");
    v[5] = draw >= 0 && f.section[draw].count ? static_cast<float>(f.section[draw].sumUs / f.section[draw].count) : 0;
    const mc::rt::Memory m = readMemory();
    v[6] = static_cast<float>(m.internal.freeB) / 1024.0f;
    const float secs = static_cast<float>(m.atUs - probeMem.atUs) / 1e6f;
    v[7] = secs > 0 ? static_cast<float>(m.core[1].allocs - probeMem.core[1].allocs) / secs : 0;
  };
  probe.plan({"parts", "each part alone, then added up to the whole device (fixture: 4 notes)", "gov reset; gov hold; fix 4; notes 4", TEARDOWN,
              PARTS_STEPS, sizeof(PARTS_STEPS) / sizeof(PARTS_STEPS[0])});
  probe.plan({"voices", "the voice alone, 0 to 8 notes (fixture: 12 notes)", "gov reset; gov hold; fix 12; only voice", TEARDOWN, VOICES_STEPS,
              sizeof(VOICES_STEPS) / sizeof(VOICES_STEPS[0])});
  probe.plan({"scan", "the whole sound as the panel's pixel clock rises, then drawing (fixture: 4 notes)",
              "gov reset; gov hold; fix 4; notes 4; only pads reverb voice grains drums scan", TEARDOWN, SCAN_STEPS,
              sizeof(SCAN_STEPS) / sizeof(SCAN_STEPS[0])});
  probe.plan({"governor", "the governor on its own through an overload: 12 notes, 8 on the voice, the whole device (probe governor 2000 12000)",
              "gov reset; gov auto; on all", TEARDOWN, GOVERNOR_STEPS, sizeof(GOVERNOR_STEPS) / sizeof(GOVERNOR_STEPS[0])});
  probe.plan({"memory", "the field and 12 notes in turn, five times: whether internal RAM comes back (a leak) or holds (the governor held)",
              "gov reset; gov hold; on all", TEARDOWN, MEMORY_STEPS, sizeof(MEMORY_STEPS) / sizeof(MEMORY_STEPS[0])});
  probe.attach();
}

void addParts() {
  Engine& e = *player->engine;
  parts.add("scan", "the panel's scan, its frame read from PSRAM by DMA (off: the pixel clock at 2 MHz)",
            [](bool on) { display.panel.setPclk(on ? keptPclk : SCAN_OFF_HZ); });
  parts.add("draw", "the screen drawn each loop (off: it holds its last frame)", [](bool on) { player->drawOn = on; });
  parts.add("touch", "the GT911 read each loop over I2C", [](bool on) { touchOn = on; });
  parts.add("field", "the Game of Life's generations, gestures and what they ring", [](bool on) { player->fieldOn = on; });
  parts.add("pads", "the twelve pad voices (three saws and a filter each)", [&e](bool on) { e.on.pads = on; });
  parts.add("reverb", "the reverb and its shimmer", [&e](bool on) { e.on.reverb = on; });
  parts.add("voice", "the cells voice (vox.cells' three layers)", [&e](bool on) { e.on.voice = on; });
  parts.add("grains", "the births' grains and the breath's thump", [&e](bool on) { e.on.grains = on; });
  parts.add("drums", "the struck bodies (the field's percussion)", [&e](bool on) { e.on.perc = on; });
  parts.attach(console);
}

void addCommands() {
  console.add("mem", "", "the heaps, what each core allocated and kept since the last mem, the tasks' stacks", [](const mc::rt::Console::Args&) {
    const mc::rt::Memory m = readMemory();
    mc::rt::printMemory(console, m, memRead ? &memSeen : nullptr);
    memSeen = m, memRead = true;
  });
  console.add("arena", "on|off", "the sound task's notes from its arena (on), or from the heap (off): to measure what it buys", [](const mc::rt::Console::Args& a) {
    if (a.is(1, "on") || a.is(1, "off")) mc::rt::memory::serve(a.is(1, "on"));
    else console.printf("arena takes on or off");
  });
  console.add("profile", "", "a press's time by its parts since the last profile (MC_CELLS_PROFILE)", [](const mc::rt::Console::Args&) {
#ifdef MC_CELLS_PROFILE
    static const char* const PART[] = {"note", "filters", "sends", "place", "corners", "insert", "", ""};
    static uint32_t seen = 0;
    const uint32_t n = (player->engine->presses() - seen) * Engine::LAYERS;
    seen = player->engine->presses();
    for (int k = 0; k < 6; ++k)
      console.printf("profile %-8s %6lu us a layer's press (%lu presses)", PART[k], static_cast<unsigned long>(n ? mc::cells::render::profileUs[k] / n : 0), static_cast<unsigned long>(n));
    for (auto& u : mc::cells::render::profileUs) u = 0;
#endif
  });
  console.add("stalls", "", "the sound's last stalls (blocks of 4 ms or more), section by section", [](const mc::rt::Console::Args&) {
    mc::rt::printStalls(console, player->sound);
    mc::rt::printStalls(console, player->loopTime);
  });
  console.add("load", "", "the sound's and the screen's load since the last load, the governor, the parts", [](const mc::rt::Console::Args&) { printLoad(); });
  console.add("vol", "N", "the volume, 0-100 (kept)", [](const mc::rt::Console::Args& a) {
    long v;
    if (!a.num(1, v) || v < 0 || v > 100) return console.printf("vol takes 0-100");
    player->volumePct = static_cast<uint8_t>(v);
    prefs.putUChar("vol", static_cast<uint8_t>(v));
  });
  console.add("voice", "N", "how many of the loudest notes the cells voice plays, 0-8 (kept; 0: the pads alone)", [](const mc::rt::Console::Args& a) {
    long v;
    if (!a.num(1, v) || v < 0 || v > Engine::MAX_NOTES) return console.printf("voice takes 0-%d", Engine::MAX_NOTES);
    player->setVoiceNotes(static_cast<int>(v));
    console.printf("the voice plays the %ld loudest notes (0: the pads alone)", v);
  });
  console.add("notes", "N|kept", "the voice's notes for now, not kept; kept: back to voice's", [](const mc::rt::Console::Args& a) {
    long v;
    if (a.is(1, "kept")) player->tryVoiceNotes(-1);
    else if (a.num(1, v) && v >= 0 && v <= Engine::MAX_NOTES) player->tryVoiceNotes(static_cast<int>(v));
    else console.printf("notes takes 0-%d or kept", Engine::MAX_NOTES);
  });
  console.add("perc", "0|1", "the field's own percussion off or on (kept)", [](const mc::rt::Console::Args& a) {
    long v;
    if (!a.num(1, v) || v < 0 || v > 1) return console.printf("perc takes 0 or 1");
    player->setPercussion(v == 1);
    console.printf("the percussion %s", v ? "on" : "off");
  });
  console.add("room", "0|1", "the drums' echoes off the field's cells off or on (kept)", [](const mc::rt::Console::Args& a) {
    long v;
    if (!a.num(1, v) || v < 0 || v > 1) return console.printf("room takes 0 or 1");
    player->setRoom(v == 1);
    console.printf("the room's echoes %s", v ? "on" : "off");
  });
  console.add("fix", "N", "a fixture: N steady notes (0-12) and a beat, the field's sound held back; 0 the field again", [](const mc::rt::Console::Args& a) {
    long v;
    if (!a.num(1, v) || v < 0 || v > instrument::VOICES) return console.printf("fix takes 0-%d", instrument::VOICES);
    player->fixWanted = static_cast<int>(v);
  });
  console.add("scan", "MHZ|kept", "the panel's pixel clock now, 2-16 (not kept; kept: back to prefs' pclk)", [](const mc::rt::Console::Args& a) {
    long v;
    const uint32_t hz = a.is(1, "kept") ? keptPclk : a.num(1, v) && v >= 2 && v <= 16 ? static_cast<uint32_t>(v) * 1000000u : 0;
    if (!hz) return console.printf("scan takes 2-16 (MHz) or kept");
    if (!display.panel.setPclk(hz)) console.printf("scan: the panel refused %lu Hz", static_cast<unsigned long>(hz));
  });
  console.add("gov", "[auto|hold|shed|restore|reset]", "the governor: its state; on its own or held; a step shed or given back now", [](const mc::rt::Console::Args& a) {
    auto& g = player->gov;
    if (a.is(1, "auto")) g.automatic = true;
    else if (a.is(1, "hold")) g.automatic = false;
    else if (a.is(1, "shed")) g.ask(1);
    else if (a.is(1, "restore")) g.ask(-1);
    else if (a.is(1, "reset")) g.ask(-2);
    else if (a.count > 1) return console.printf("gov takes auto, hold, shed, restore or reset");
    if (a.count == 1) mc::rt::printGovernor(console, g);
  });
  console.add("test", "", "restarts into the hardware test", [](const mc::rt::Console::Args&) {
    prefs.putBool("test", true);
    console.printf("restarting into the hardware test");
    delay(200);
    ESP.restart();
  });
}

void addTestCommands() {
  console.add("report", "", "every check's line", [](const mc::rt::Console::Args&) { suite->reportAll(); });
  console.add("pclk", "N", "the panel's pixel clock, 6-20 MHz (kept; restarts)", [](const mc::rt::Console::Args& a) {
    long v;
    if (!a.num(1, v) || v < 6 || v > 20) return console.printf("pclk takes 6-20");
    prefs.putUChar("pclk", static_cast<uint8_t>(v));
    console.printf("restarting with a %ld MHz pixel clock", v);
    delay(200);
    ESP.restart();
  });
}

void leaveTest() {
  prefs.putBool("test", false);
  delay(100);
  ESP.restart();
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(100);
  prefs.begin("voxcell");
  board::backlightBegin(prefs.getUInt("blhz", board::BL_HZ));
  board::backlight(0);
  keptPclk = prefs.getUChar("pclk", 12) * 1000000u;
  display.panel.pclkHz = keptPclk;
  if (!display.init()) {
    // nothing to draw on: say so where it can be read, and keep saying it
    for (;;) {
      Serial.println("voxcell: the panel didn't start (RGB bus or its frame in PSRAM)");
      delay(2000);
    }
  }
  display.fillScreen(pal::BG);
  board::backlight(1023);
  touch.begin(Wire, board::TOUCH_SDA, board::TOUCH_SCL);
  loopTask = xTaskGetCurrentTaskHandle();
#ifdef MC_CELLS_PROFILE
  mc::cells::render::profileClock = [] { return static_cast<uint64_t>(esp_timer_get_time()); };
#endif
  if (!prefs.getBool("test", false)) {
    if (void* mem = heap_caps_malloc(ARENA_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) soundArena.begin(mem, ARENA_BYTES);
    mc::rt::place::keep = SIZE_MAX;  // the voice's tables built in PSRAM, then the hot ones moved in by heat (play.h)
    // in internal RAM: the I2S driver refuses a callback context in PSRAM (CONFIG_I2S_ISR_IRAM_SAFE),
    // and a plain new of anything over 4 KB lands there (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL)
    void* mem = heap_caps_malloc(sizeof(play::Play), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    player = mem ? new (mem) play::Play() : new play::Play();
    player->prefs = &prefs;
    player->version = VOXCELL_VERSION;
    player->arena = soundArena.ready() ? &soundArena : nullptr;
    player->enterTest = [] {
      prefs.putBool("test", true);
      delay(100);
      ESP.restart();
    };
    Serial.printf("voxcell %s: playing; \"help\" for the console's commands, \"load\" for the sound's load\n", VOXCELL_VERSION);
    if (!player->begin(esp_random()) && !player->midi) Serial.printf("voxcell: no sound (%s)\n", player->out.error());
    addParts();
    addCommands();
    addProbes();
    return;
  }
  hw.display = &display;
  hw.prefs = &prefs;
  touchCheck.chip = &touch;
  addTestCommands();

  std::snprintf(headline, sizeof(headline), "voxcell hardware test %s, board 4848S040, pixel clock %lu MHz",
                VOXCELL_VERSION, static_cast<unsigned long>(display.panel.pclkHz / 1000000));
  // 16 bits a pixel in PSRAM (about 300 KB at 480 x 480); without the room, straight onto the frame
  const mc::hwtest::Layout layout(board::W, board::H);
  panel = new lgfx::LGFX_Sprite(&display);
  panel->setPsram(true);
  panel->setColorDepth(16);
  if (!panel->createSprite(layout.panel.w, layout.panel.h)) delete panel, panel = nullptr;

  mc::hwtest::Host<Gfx> host;
  host.device = "voxcell";
  host.title = "vox-cell test";
  host.headline = headline;
  host.print = printLine;
  host.font = font;
  host.pushPanel = panel ? pushPanel : nullptr;
  host.leave = leaveTest;
  host.leaveHint = "tap here to play";
  suite = new Suite(host, CHECKS, CHECK_COUNT, states, display, panel, board::W, board::H);
  suite->begin(millis());
}

void loop() {
  if (player) {
    // a turn of the loop, timed (the screen's meter): touch, the field, drawing
    player->loopTime.blockStart();
    mc::in::TouchPoint pts[5];
    int n = -1;
    if (touchOn) {
      mc::rt::Meter<4>::Scope s(player->loopTime, player->secTouch);
      n = touch.read(pts, 5);
    }
    pollCommands();
    const uint32_t now = millis();
    probe.tick(now);
    player->loop(display, pts, n, now);
    player->loopTime.blockEnd();
    delay(4);  // about 60 frames a second: the cells grow and shrink smoothly
    return;
  }
  // every finger the GT911 has; the first one taps and drags the test
  static bool down = false;
  mc::in::TouchPoint pts[5];
  const int n = touch.read(pts, 5);
  if (n >= 0) {
    hw.fingerCount = n;
    for (int i = 0; i < n; ++i) hw.fingers[i] = pts[i];
    if (n > 0 && !down) suite->press(pts[0].x, pts[0].y);
    else if (n > 0) suite->hold(pts[0].x, pts[0].y);
    down = n > 0;
  }
  pollCommands();
  suite->loop(millis());
  delay(5);
}
