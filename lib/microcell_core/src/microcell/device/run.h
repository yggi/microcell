#pragma once
// A whole device from its declaration (tools/declare): everything a main.cpp would do for a piece of cells on an ESP32-S3
// with pads, pots, an I2S amplifier and USB. Its one source file, src/device.cpp, is written too:
//   #include <microcell/device/run.h>
//   #include "piece.h"
//   MC_DEVICE(pebble::SPEC, "pebble", 8)
//
//   Core 1: the audio task alone (sound.h).
//   Core 0: the midi task (every millisecond: USB in, the pads and pots every four, the clock, the notes due), the
//   planner and the builder (pieces.h), then Arduino's loop: SysEx answered, controls that build a half anew, what is
//   kept in NVS, the light and the console.
//
// Its console is the USB-C's serial port and UART0: help lists it; load says what the sound costs.
// Lifted from devices/protocell/src/main.cpp and clock.h @ b158c77, less what a piece doesn't ask for.
#ifdef ESP_PLATFORM
#include <Arduino.h>
#include <USB.h>
#include <USBCDC.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <atomic>
#include <cmath>
#include <vector>

#include "../color/held.h"
#include "../control_protocol.h"
#include "../engine/beat.h"
#include "../in/analog.h"
#include "../in/touch.h"
#include "../kept.h"
#include "../log.h"
#include "../ota/health_esp.h"
#include "../ota/receiver_esp.h"
#include "../out/ws2812.h"
#include "../route/bus.h"
#include "../route/router.h"
#include "../rt/console.h"
#include "../rt/report.h"
#include "../setup_about_esp.h"
#include "../sig/axis.h"
#include "../storage.h"
#include "../sysex_inbox.h"
#include "../usb_device_midi.h"
#include "keys.h"
#include "pieces.h"
#include "sound.h"
#include "spec.h"

namespace mc::device {

class Device : public ControlHost, public InputSource, private route::Sink {
public:
  static constexpr uint16_t MOST = 64;  // controls
  static constexpr uint8_t CONFIG_CABLE = 1, POTS = 8;
  static constexpr uint32_t SENSE_MS = 4, SETTLE_MS = 200, SAVE_MS = 2000, BUILD_MS = 150;

  explicit Device(const Spec& s)
      : spec(s), table(s.decl), store(s.id), console(s.id, print), protocol(table, *this), setupSysEx(setupPort), bus(s.decl.inputs, s.decl.inputCount),
        routes(s.decl.inputs, s.decl.inputCount, s.decl.routes, s.decl.routeCount), router(routes), keys(s.pads) {
    me = this;
    for (std::atomic<float>& v : value) v = NAN;  // (so that the first set of each is a change)
  }

  void setup(ota::Health& health, ota::Receiver& updates) {
    health.begin();
    printing = xSemaphoreCreateMutex(), routesLock = xSemaphoreCreateMutex();
    injected = xQueueCreate(32, sizeof(MidiMsg));
    sysexInbox.begin(8);
    Serial.setTxBufferSize(2048);
    Serial.begin(115200);
    if (spec.led >= 0) led.begin(spec.led, 1);
    const int bad = table.size() > MOST ? MOST : table.firstProblem();
    if (bad < 0) health.pass(ota::CHECK_CONTROLS);
    else health.fail(ota::CHECK_CONTROLS);
    pieces::knobAt = [](const char* cell) { return me->knob(cell); };
    setDefaults(table, *this);
    load();
    if (!pieces::begin(spec)) logPrintf("no memory to build its piece with");
    const bool sounding = sound::start(spec);
    if (!sounding) logPrintf("audio: %s", sound::i2s.error());

    usb.begin(spec.decl.label, spec.maker, 2, spec.ports);
    usb.onSysEx([](void*, const uint8_t* d, size_t n, uint8_t cable) { me->sysexInbox.put(cable, d, n); }, nullptr);
    serial.begin();
    protocol.setConfigPort(CONFIG_CABLE);
    updates.setVersion(spec.decl.version);
    protocol.setExtension(&updates);
    protocol.addExtension(&setupSysEx);
    protocol.setRoutes(&routes);
    protocol.setInputs(this);
    beat.begin(sound::RATE, sound::BUFFERS * sound::BLOCK);
    time.begin(sound::RATE);
    loopTask = xTaskGetCurrentTaskHandle();
    xTaskCreatePinnedToCore([](void*) { me->run(); }, "midi", 6 * 1024, nullptr, 10, &midiTask, 0);
    commands();
    console.printf("%s: sound %s, %lu KB of internal RAM free, %lu KB of PSRAM; help lists what it does", spec.decl.version, sounding ? "on" : sound::i2s.error(),
                   static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), static_cast<unsigned long>(ESP.getPsramSize() / 1024));
    health.pass(ota::CHECK_SETUP);
  }

  void loop(ota::Health& health, ota::Receiver& updates) {
    health.step();
    ota::serviceUpdates(updates, health);
    SysExInbox::Request rq;
    while (sysexInbox.take(rq)) {
      UsbDeviceCable reply(usb, rq.src);
      const bool edits = rq.len > 5 && (rq.data[4] == proto::ROUTE_SET || rq.data[4] == proto::ROUTES_DEFAULT);
      if (edits) xSemaphoreTake(routesLock, portMAX_DELAY);
      protocol.handleSysEx(rq.data, rq.len, reply, rq.src);
      if (edits) xSemaphoreGive(routesLock);
    }
    while (Serial.available()) console.feed(Serial.read());
    while (serial.available()) console.feed(serial.read());
    const uint32_t now = millis();
    // (built once a control rests: a turn of a knob is many of them)
    if (const uint32_t at = builtAtMs; at && now - at > BUILD_MS && !pieces::busy()) {
      builtAtMs = 0;
      for (uint16_t i = 0; i < table.size(); ++i) {
        const Setting& s = spec.settings[i];
        if (s.what != Sets::Instrument && s.what != Sets::Processor) continue;
        if (!pieces::set(s.what == Sets::Processor, s.at, value[i])) logPrintf("cells: %s can't be set to %g", table.at(i).id, static_cast<double>(value[i].load()));
      }
    }
    pieces::service();
    if (const bool b = pieces::busy(); wasBusy && !b) {  // (a knob turned while its instrument was built)
      wasBusy = false;
      for (uint16_t i = 0; i < table.size(); ++i)
        if (spec.settings[i].what == Sets::Knob) pieces::turn(spec.settings[i].cell, normal(i));
    } else {
      wasBusy = b;
    }
    if (const uint32_t at = keptAtMs; at && now - at > SAVE_MS) keptAtMs = 0, save();
    for (uint8_t k = 0; k < Keys::MOST; ++k)
      if (releaseAtMs[k] && static_cast<int32_t>(now - releaseAtMs[k]) >= 0) releaseAtMs[k] = 0, touchPad(k, 0);
    light(now);
    delay(1);
  }

  // ---- the control host: from the midi task or the loop
  float get(uint16_t i) override { return i < table.size() && i < MOST ? value[i].load() : 0; }
  void set(uint16_t i, float v) override {
    if (i >= table.size() || i >= MOST) return;
    const Control& c = table.at(i);
    v = clampControl(c, v);
    if (value[i].exchange(v) == v) return;
    const Setting& s = spec.settings[i];
    switch (s.what) {
      case Sets::Tempo: break;  // (the midi task reads it)
      case Sets::Volume: sound::output.setVolume(std::sqrt(v)); break;  // (the output squares it; a piece's gain is as written)
      case Sets::Knob: pieces::turn(s.cell, normal(i)); break;
      case Sets::Instrument:
      case Sets::Processor: builtAtMs = millis() | 1; break;
    }
    if (c.flags & CTL_PERSIST) keptAtMs = millis() | 1;
  }
  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
  bool storeRoutes() override { return keptAtMs = millis() | 1, true; }

  // ---- what its inputs read now, for a host
  uint8_t count() const override { return bus.size(); }
  InputNow now(uint8_t i) const override {
    const route::Signal& s = bus.at(i);
    InputNow n;
    n.value = static_cast<uint8_t>(sig::clamp01(s.value) * 127 + 0.5f), n.flags = s.gate ? InputNow::GATE : 0;
    return n;
  }

private:
  const Spec& spec;
  const ControlTable table;
  Storage store;
  rt::Console console;
  ControlProtocol protocol;
  AboutSetup setupPort;
  SetupSysEx setupSysEx;
  route::Bus bus;
  route::RouteTable routes;
  route::Router router;
  Keys keys;
  UsbDeviceMidi usb;
  USBCDC serial;
  SysExInbox sysexInbox;
  out::Ws2812<1> led;
  color::HeldNotes held;  // what sounds, for the light
  std::atomic<float> value[MOST] = {};
  std::atomic<uint32_t> keptAtMs{0}, builtAtMs{0};
  bool wasBusy = false;
  QueueHandle_t injected = nullptr;
  SemaphoreHandle_t printing = nullptr, routesLock = nullptr;
  TaskHandle_t midiTask = nullptr, loopTask = nullptr;
  static inline Device* me = nullptr;

  static void print(const char* line) {
    xSemaphoreTake(me->printing, portMAX_DELAY);
    Serial.println(line);
    if (me->serial) me->serial.println(line);
    xSemaphoreGive(me->printing);
  }

  int controlOf(Sets what) const {
    for (uint16_t i = 0; i < table.size(); ++i)
      if (spec.settings[i].what == what) return i;
    return -1;
  }
  // A knob's control as the instrument reads it, 0 to 1
  float normal(uint16_t i) const {
    const Control& c = table.at(i);
    return c.hi > c.lo ? (value[i] - c.lo) / (c.hi - c.lo) : 0;
  }
  float knob(const char* cell) const {
    for (uint16_t i = 0; i < table.size(); ++i)
      if (spec.settings[i].what == Sets::Knob && std::strcmp(spec.settings[i].cell, cell) == 0) return normal(i);
    return 0;
  }

  // ---- kept in NVS
  KeptValues<MOST>& blob() {
    static KeptValues<MOST> b;
    return b;
  }
  void save() {
    KeptValues<MOST>& b = blob();
    b = {}, b.key = controlIdsHash(table);
    for (uint16_t i = 0; i < table.size(); ++i) b.v[i] = value[i];
    static uint8_t r[route::RouteTable::BLOB_MAX];
    const size_t n = routes.save(r, sizeof r);
    store.writeSession([&](Preferences& p) { p.putBytes("state", &b, sizeof b), p.putBytes("routes", r, n); });
  }
  void load() {
    KeptValues<MOST>& b = blob();
    if (store.getBytes("state", &b, sizeof b) && b.key == controlIdsHash(table))
      for (uint16_t i = 0; i < table.size(); ++i)
        if (table.at(i).flags & CTL_PERSIST) set(i, b.v[i]);
    static uint8_t r[route::RouteTable::BLOB_MAX];
    size_t n = 0;
    store.readSession([&](Preferences& p) {
      n = p.getBytesLength("routes");
      n = n && n <= sizeof r ? p.getBytes("routes", r, n) : 0;
    });
    if (n && !routes.load(r, n)) logPrintf("the routes kept are for other inputs: its own again");
    keptAtMs = 0;
  }

  // ---- the midi task
  engine::Beat beat;
  engine::FrameTime time;
  std::atomic<bool> running{false};

  void play(const MidiMsg& m) {
    held.take(m);
    if (m.isCc() && m.data1 >= 120 && pieces::Before::running) pieces::Before::letGo(0);
    if (pieces::Before::running && pieces::Before::note(0, m)) return;
    sound::port.send(m);
  }
  void heard(const MidiMsg& m) {
    if (m.isRealtime() || protocol.handle(m) || m.port == CONFIG_CABLE) return;
    if (m.isCc() && m.data1 < 120 && performanceCc(table, *this, 0, m.data1, m.data2)) return;
    play(m);
  }

  void run() {
    for (uint32_t senseAt = 0;;) {
      MidiMsg m;
      TickType_t wait = 1;
      while (xQueueReceive(injected, &m, wait) == pdTRUE) injectedOne(m), wait = 0;
      usb.drain([this](const MidiMsg& in) { heard(in); });
      if (const uint32_t t = millis(); t - senseAt >= SENSE_MS) senseAt = t, sense(t);
      tick();
    }
  }

  // The clock at the piece's tempo while keys are held on a processor, its ticks told a few blocks ahead
  void tick() {
    if (!pieces::Before::running) return;
    using P = cells::Processor;
    static constexpr uint32_t HORIZON = 4 * sound::BLOCK;
    static bool wanted = false;
    pieces::Before::follow(0, static_cast<uint8_t>(P::Run::Triggered), static_cast<uint8_t>(P::Transpose::Chord));
    const double at = time.at(sound::stage.clock().rendered.load(std::memory_order_acquire), sound::nowUs());
    static const int tempo = controlOf(Sets::Tempo);
    beat.setBpm(tempo >= 0 ? static_cast<double>(value[tempo].load()) : static_cast<double>(spec.bpm));
    if (wanted != beat.running()) wanted ? beat.start(at + 3 * sound::BLOCK) : beat.stop();
    const double until = static_cast<double>(time.rendered() + HORIZON);
    const double every = sound::RATE * 60.0 / (beat.bpm() * engine::Beat::PER_BEAT);
    beat.take(at, until, [&](uint32_t n, double frame) { pieces::Before::tick(n, frame, every); });
    wanted = pieces::Before::play(&sound::port, beat.running(), until);
    running = beat.running();
  }

  // ---- the hands: its pads and pots, every SENSE_MS on the midi task
  in::TouchPads touch;
  in::AnalogInputs analog;
  sig::Axis axis[POTS];
  bool sensing = false;

  void sense(uint32_t nowMs) {
    const Pads& p = spec.pads;
    const uint8_t pots = spec.potCount < POTS ? spec.potCount : POTS;
    if (!sensing) {
      // (a pad's first readings start its channel, and may be nothing: its rest is taken after them)
      static bool begun = false, ok = true;
      if (!begun) {
        begun = true;
        if (p.count) ok = touch.begin(p.pins, p.count);
        if (!ok) logPrintf("a pad is on a pin that can't be read by touch");
        static uint8_t pins[POTS];
        for (uint8_t k = 0; k < pots; ++k) {
          pins[k] = spec.pots[k].pin;
          axis[k].cfg.cal.lo = 30, axis[k].cfg.cal.hi = 3050;  // (millivolts: what the S3 reads at either end, by its datasheet)
          axis[k].cfg.changeEps = 1.0f / 256;
        }
        if (pots) analog.begin(pins, pots);
      }
      if (p.count && ok) touch.scan(nowMs);
      if (nowMs < SETTLE_MS) return;
      touch.recalibrate();
      sensing = true;
      return;
    }
    if (p.count) touch.scan(nowMs);
    const auto put = [this](const MidiMsg& m) { play(m); };
    for (uint8_t k = 0; k < p.count; ++k) {
      const uint8_t e = touch.eventsOf(k), in = static_cast<uint8_t>(p.input + k);
      if (e & sig::TOUCH_OFF) bus.gateOff(in), keys.release(k, put);
      if (e & sig::TOUCH_ON) bus.gateOn(in, touch.pad(k).velocity(), 60), keys.press(k, touch.pad(k).velocity(), put);
      if (touch.pad(k).touched()) bus.set(in, touch.pad(k).pressure());
    }
    if (pots) analog.scan();
    for (uint8_t k = 0; k < pots; ++k)
      if (axis[k].update(analog.mvOf(k), nowMs)) bus.set(spec.pots[k].input, axis[k].value());
    if (xSemaphoreTake(routesLock, 0) == pdTRUE) router.process(bus, *this), xSemaphoreGive(routesLock);
  }

  // ---- where the routes lead
  void setControl(uint16_t nrpn, float v) override {
    if (const int i = table.indexOfNrpn(nrpn); i >= 0) {
      const Control& c = table.at(static_cast<uint16_t>(i));
      set(static_cast<uint16_t>(i), c.lo + (c.hi - c.lo) * v);
    }
  }
  void stepControl(uint16_t nrpn, int steps) override {
    if (const int i = table.indexOfNrpn(nrpn); i >= 0) {
      const Control& c = table.at(static_cast<uint16_t>(i));
      set(static_cast<uint16_t>(i), value[i] + static_cast<float>(steps) * (c.type == CtlType::Float ? (c.hi - c.lo) / 64 : 1));
    }
  }
  void modulate(uint16_t, float) override {}  // (nothing of a piece is moved beside where it is set)
  void midi(const MidiMsg& m) override { play(m); }

  // ---- the light: the colour of the note held longest; else how the sound is: green well, amber strained, red late
  void light(uint32_t nowMs) {
    static uint32_t shown = UINT32_MAX, lastMs = 0;
    if (spec.led < 0 || nowMs - lastMs < 20) return;
    lastMs = nowMs;
    uint8_t rgb[3] = {0, 0, 0};
    const int note = held.first();
    const rt::Health h = sound::i2s.running() && pieces::why.empty() ? sound::health.health() : rt::Health::Late;
    if (h != rt::Health::Ok) rgb[0] = 6;
    if (h != rt::Health::Late) rgb[1] = h == rt::Health::Ok ? 6 : 3;
    if (note >= 0 && h != rt::Health::Late) color::ledColour(note, 40, rgb);
    const uint32_t colour = static_cast<uint32_t>(rgb[0] << 16 | rgb[1] << 8 | rgb[2]);
    if (colour != shown && led.show(rgb)) shown = colour;
  }

  // ---- the console. What it plays goes to the midi task: a pad by its number (port PAD), or a note
  static constexpr uint8_t PAD = 0xFE;
  uint32_t releaseAtMs[Keys::MOST] = {};  // the pads it pressed
  void touchPad(long pad, uint8_t velocity) {
    const MidiMsg m{PAD, 0x90, static_cast<uint8_t>(pad), velocity};
    xQueueSend(injected, &m, pdMS_TO_TICKS(20));
  }
  void injectedOne(const MidiMsg& m) {
    if (m.port != PAD) return play(m);
    const auto put = [this](const MidiMsg& x) { play(x); };
    if (m.data2) keys.press(m.data1, static_cast<float>(m.data2) / 127, put);
    else keys.release(m.data1, put);
  }
  void commands() {
    using Args = rt::Console::Args;
    console.add("load", "", "what the sound's blocks cost since the last look", [this](const Args&) {
      rt::Report r;
      sound::meter.take(r, [] { vTaskDelay(1); });
      rt::printReport(console, r);
      rt::printStalls(console, sound::meter);
      rt::printGovernor(console, sound::health);
      console.printf("sound: %lu underruns, %lu messages late; the limiter turned down %.1f dB at most", static_cast<unsigned long>(sound::i2s.underruns()),
                     static_cast<unsigned long>(sound::stage.stats().late), static_cast<double>(-20.0f * std::log10(sound::output.takeReduction())));
      const cells::Engine::Stats c = sound::voice.takeStats();
      console.printf("cells: %d keys held, %d notes sounding; %lu keys pressed, each %lu us (at most %lu); %lu let go for room", sound::voice.held(), sound::voice.sounding(),
                     static_cast<unsigned long>(c.presses), static_cast<unsigned long>(c.pressMeanUs), static_cast<unsigned long>(c.pressWorstUs), static_cast<unsigned long>(c.stolen));
      if (!pieces::Before::running) return;
      const cells::places::Place& p = pieces::Before::places[0];
      console.printf("processor: %s; %lu windows laid, %lu late, %lu us at most, built in %lu ms", running ? "playing" : "waiting for a key", static_cast<unsigned long>(p.windows),
                     static_cast<unsigned long>(p.late), static_cast<unsigned long>(p.worstUs), static_cast<unsigned long>(p.buildMs));
    });
    console.add("mem", "", "the memory, and what changed since the last look", [this](const Args&) {
      static rt::Memory last;
      static bool looked = false;
      const TaskHandle_t tasks[] = {sound::task, midiTask, loopTask, pieces::task, pieces::planner};
      const rt::Memory m = rt::memory::read(tasks, 5);
      rt::printMemory(console, m, looked ? &last : nullptr);
      last = m, looked = true;
    });
    console.add("piece", "", "its two halves, and what is wrong with them", [this](const Args&) {
      console.printf("instrument: %u bytes, built in %lu ms%s%s", static_cast<unsigned>(pieces::instrument.size()), static_cast<unsigned long>(pieces::buildMs),
                     pieces::why.empty() ? "" : ": ", pieces::why.c_str());
      if (pieces::Before::running) {
        const std::string& e = pieces::Before::places[0].error;
        console.printf("processor: %u bytes%s%s", static_cast<unsigned>(pieces::processor.size()), e.empty() ? "" : ": ", e.c_str());
      }
    });
    console.add("press", "N [MS]", "touches pad N, for two seconds or MS", [this](const Args& a) {
      long n = 1, ms = 2000;
      a.num(1, n), a.num(2, ms);
      if (n < 1 || n > spec.pads.count) return console.printf("it has %u pads", spec.pads.count);
      touchPad(n - 1, 100);
      releaseAtMs[n - 1] = (millis() + static_cast<uint32_t>(ms < 1 ? 1 : ms)) | 1;
    });
    console.add("pins", "", "what each pad and pot reads", [this](const Args&) {
      for (uint8_t k = 0; k < spec.pads.count; ++k) {
        const sig::TouchSignal& t = touch.pad(k);
        console.printf("pad %u on GPIO %u: %lu, at rest %.0f, %.0f%% of a full touch%s", k + 1, spec.pads.pins[k], static_cast<unsigned long>(touch.rawOf(k)), static_cast<double>(t.baseline()),
                       static_cast<double>(t.amount() * 100), t.touched() ? ", touched" : "");
      }
      for (uint8_t k = 0; k < spec.potCount && k < POTS; ++k)
        console.printf("%s on GPIO %u: %.0f mV, %.2f", bus.decl(spec.pots[k].input).id, spec.pots[k].pin, static_cast<double>(analog.mvOf(k)), static_cast<double>(axis[k].value()));
    });
    console.add("set", "[CONTROL VALUE]", "its controls, or one of them set", [this](const Args& a) {
      for (uint16_t i = 0; i < table.size(); ++i) {
        const Control& c = table.at(i);
        if (a.count > 1 && !a.is(1, c.id)) continue;
        if (a.count > 2) set(i, std::strtof(a[2], nullptr));
        console.printf("%s %g%s%s (%g to %g)", c.id, static_cast<double>(value[i].load()), c.unit && c.unit[0] ? " " : "", c.unit ? c.unit : "", static_cast<double>(c.lo), static_cast<double>(c.hi));
      }
    });
    console.add("log", "", "what it logged", [this](const Args&) {
      String text;
      log.dumpTo(text);
      console.raw(text.c_str());
    });
  }
};

}  // namespace mc::device

// Everything a firmware's one source file has: the device, what the linker wraps (platformio.ini), where the cells
// library's tables go, updates over USB, and Arduino's two functions.
#define MC_DEVICE(SPEC, ID, MODEL)                                                                                          \
  SET_LOOP_TASK_STACK_SIZE(16 * 1024);                                                                                      \
  MC_RT_COUNT_ALLOCATIONS();                                                                                                \
  void* mc_device_hot_malloc(size_t bytes) { return mc::rt::place::hot(bytes); }                                            \
  void mc_device_hot_free(void* p) { mc::rt::place::letGo(p); }                                                             \
  /* a task made without a core runs on core 0: TinyUSB's would run before the audio task on core 1 */                      \
  extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t, const char*, uint32_t, void*, UBaseType_t, TaskHandle_t*, BaseType_t); \
  extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t f, const char* name, uint32_t stack, void* arg, UBaseType_t priority,   \
                                                       TaskHandle_t* out, BaseType_t core) {                                \
    return __real_xTaskCreatePinnedToCore(f, name, stack, arg, priority, out, core == tskNO_AFFINITY ? 0 : core);           \
  }                                                                                                                         \
  MC_OTA_HEALTH();                                                                                                          \
  MC_OTA_UPDATES(ID, MODEL);                                                                                                \
  static mc::device::Device theDevice(SPEC);                                                                                \
  void setup() { theDevice.setup(health, updates); }                                                                        \
  void loop() { theDevice.loop(health, updates); }
#endif  // ESP_PLATFORM
