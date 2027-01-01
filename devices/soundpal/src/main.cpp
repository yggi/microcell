// SoundPal: a handheld microcell built from the library's components on an ESP32-S3 Super
// Mini. Five touch pads, a joystick and a push encoder play the chip synth (chip_melody,
// chip_rhythm) through a piezo or line out, and the chroma field lights an 8x8 matrix.
//
//   Core 1, the audio task: MIDI from USB (the control protocol, notes for the synth), the local
//   play the routes send, the controls; it renders the chip in blocks of 64 samples to I2S PDM,
//   which paces it. Nothing else touches the chip.
//   Core 0, the control task (every 2 ms): the inputs (in/), the play model (play.h) onto the
//   route bus, the routes to USB MIDI out and to local play, SysEx replies, the light at 60 Hz
//   (chroma field, the overlay, the light output, WS2812), NVS. Wi-Fi and the web page beside it.
//
// Everything a host can change is a control in controls.h; what the hands send is a route.
#include <Arduino.h>
#include <WebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <microcell/chip/chip.h>
#include <microcell/chip/programs.h>
#include <microcell/chroma/field.h>
#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/in/analog.h>
#include <microcell/in/button.h>
#include <microcell/in/encoder.h>
#include <microcell/in/touch.h>
#include <microcell/kept.h>
#include <microcell/log.h>
#include <microcell/net_control_api.h>
#include <microcell/net_http_sync.h>
#include <microcell/net_shell.h>
#include <microcell/out/audio_pdm.h>
#include <microcell/out/light.h>
#include <microcell/out/ws2812.h>
#include <microcell/ota/health_esp.h>
#include <microcell/ota/receiver_esp.h>
#include <microcell/setup_sysex_esp.h>
#include <microcell/route/router.h>
#include <microcell/sig/sig.h>
#include <microcell/storage.h>
#include <microcell/sysex_inbox.h>
#include <microcell/usb_device_midi.h>

#include "battery.h"
#include "controls.h"
#include "declared_board.h"
#include "instrument.h"
#include "ui.h"
#include "web_ui.h"

using namespace soundpal;
namespace bsp = board::soundpal;

static constexpr int LEDS = MATRIX_W * MATRIX_H;

static mc::Storage appStore(bsp::NVS_APP_NS);
static mc::Storage wifiStore(bsp::NVS_WIFI_NS);
static mc::UsbDeviceMidi midiUsb;
static mc::NetShell net(wifiStore, nullptr, bsp::NET_CONFIG);
// A new firmware proves itself before it is kept, else the previous one boots (ota/health.h);
// updates over SysEx on the configuration port (ota/receiver_esp.h).
MC_OTA_HEALTH();
MC_OTA_UPDATES("soundpal", 3);
static mc::NetShellSetup setupPort(net);
static mc::SetupSysEx setupSysEx(setupPort);
static mc::NetHttpSync http(80);
using AudioOut = mc::out::AudioPdm;
static AudioOut audio;
static Chip chip;
static Instrument instrument(chip);

static const mc::ControlTable controlTable(SOUNDPAL);

// ---- the hands -------------------------------------------------------------------------------------
static const uint8_t PAD_GPIOS[] = {PAD_PINS};
static mc::in::TouchPads pads;
static const uint8_t JOY_PINS[2] = {JOY_X_PIN, JOY_Y_PIN};
static mc::in::AnalogInputs analog;
static mc::sig::Axis joy[2];
static mc::in::Button joyClick, encPush;
static mc::in::Encoder enc;
static Battery battery;

static Settings settings;
static mc::route::Bus bus(INPUTS, INPUT_DECL_COUNT);
static Play play(bus, settings);
static mc::route::RouteTable routeTable(INPUTS, INPUT_DECL_COUNT, ROUTES, ROUTE_COUNT);
static mc::route::Router router(routeTable);

// ---- the light -------------------------------------------------------------------------------------
static mc::chroma::Field<LEDS> field;
static mc::out::Light<LEDS> light;
static mc::out::Ws2812<LEDS> strip;
static uint8_t ledBytes[LEDS * 3];
static Overlay overlay;
static volatile float lightMa = 0;

// ---- device settings the chip doesn't hold (each written whole; read on the other core) ---------
static volatile uint8_t melodyChannel = 1, rhythmChannel = 10;
static volatile bool localPlay = true;
static volatile uint8_t brightness = 40, colorOrder = 1, scene = 0, autoScene = 1;
static volatile float gammaBase = 1.5f;
static volatile uint16_t maxMa = 400;
static volatile uint8_t patchSlot[3] = {0, 0, 0};  // the last recalled slot of bank 1 and 2
// Asked of the control task by the control host (which runs on the audio task):
static volatile int8_t padsRequest = -1, latchRequest = -1, sceneRequest = -1;
static volatile bool testRequest = false;

// ---- snapshots (bank 0) ----------------------------------------------------------------------------
static Programs<SNAPSHOTS> programs(chip);
static uint8_t nextSnap = 0;

// ---- what Core 0 asks of the audio task ------------------------------------------------------------
enum CmdType : uint8_t { CMD_SET = 1, CMD_STEP, CMD_PROGRAM, CMD_NOTE, CMD_HIT };
struct Cmd {
  CmdType type;
  uint8_t a, b;
  uint16_t index;
  float v;
};
static QueueHandle_t cmdQueue = nullptr;
struct LocalMsg {
  mc::MidiMsg m;
  bool rhythm;
};
static QueueHandle_t localQueue = nullptr;  // the routes' MIDI, for the synth (local play)
static QueueHandle_t lightQueue = nullptr;  // MIDI in, for the chroma field
static SemaphoreHandle_t usbLock = nullptr;  // USB writes come from both tasks

static volatile uint32_t stateDirtyAtMs = 0;  // something kept in NVS changed: saved 2 s after the last change
static volatile bool snapsDirty = false, routesDirty = false;

static void markDirty() { stateDirtyAtMs = millis() | 1; }

static void usbSend(const mc::MidiMsg& m, uint8_t cable = 0) {
  if (!midiUsb.isSupported() || !usbLock) return;
  xSemaphoreTake(usbLock, portMAX_DELAY);
  midiUsb.setTxCable(cable);
  midiUsb.send(m);
  midiUsb.setTxCable(0);
  xSemaphoreGive(usbLock);
}

// ============================================================================
// The control host: a control's value, by its index in the table
// ============================================================================
class Host : public mc::ControlHost {
public:
  float get(uint16_t i) override {
    const uint16_t n = controlTable.at(i).nrpn;
    if (n == MELODY_MACROS + 0) return instrument.tone();  // pressure plays on it
    float v;
    if (programs.get(n, v)) return v;
    switch (n) {
      case N_OUT_MODE:                return chip.outputMode();
      case N_OUT_VOLUME:              return chip.masterVolume();
      case N_CHIP_FRAME_CLOCK:        return chip.frameClock();
      case N_CHIP_CRUSH_BITS:         return chip.crushBitCount();
      case N_CHIP_CRUSH_HOLD:         return chip.crushHoldCount();
      case N_CHIP_MELODY_VOICES:      return chip.melodyVoiceCount();
      case N_CHIP_STEAL:              return chip.stealPolicy();
      case N_MIDI_MANAGEMENT_CHANNEL: return protocolMgmt();
      case N_MIDI_MELODY_CHANNEL:     return melodyChannel;
      case N_MIDI_RHYTHM_CHANNEL:     return rhythmChannel;
      case N_PLAY_LOCAL:              return localPlay ? 1 : 0;
      case N_PLAY_PADS:               return padsRequest >= 0 ? padsRequest : settings.pads;
      case N_PLAY_ROOT:               return settings.root;
      case N_PLAY_SCALE:              return settings.scale;
      case N_PLAY_OCTAVE:             return settings.octave;
      case N_PLAY_TRANSPOSE:          return settings.transpose;
      case N_PLAY_LATCH:              return settings.latch;
      case N_PLAY_PRESSURE_TONE:      return instrument.pressureTone;
      case N_LIGHT_BRIGHTNESS:        return brightness;
      case N_LIGHT_GAMMA:             return gammaBase;
      case N_LIGHT_SCENE:             return scene;
      case N_LIGHT_AUTO_SCENE:        return autoScene;
      case N_LIGHT_MAX_MA:            return maxMa;
      case N_LIGHT_COLOR_ORDER:       return colorOrder;
      default:                        return 0;
    }
  }

  // On the audio task, and in setup() before the tasks start.
  void set(uint16_t i, float v) override {
    if (i >= controlTable.size()) return;
    const mc::Control& c = controlTable.at(i);
    v = mc::clampControl(c, v);
    const uint16_t n = c.nrpn;
    const uint8_t u8 = static_cast<uint8_t>(v);
    const int8_t s8 = static_cast<int8_t>(lroundf(v));
    if (n == MELODY_MACROS + 0) instrument.setTone(v);
    else if (!programs.set(n, v)) switch (n) {
      case N_OUT_MODE:                chip.setOutput(u8); audio.setBridged(u8 == OUT_PIEZO_BRIDGED); break;
      case N_OUT_VOLUME:              chip.setVolume(v); break;
      case N_CHIP_FRAME_CLOCK:        chip.setFrameClock(u8); break;
      case N_CHIP_CRUSH_BITS:         chip.setCrush(u8, chip.crushHoldCount()); break;
      case N_CHIP_CRUSH_HOLD:         chip.setCrush(chip.crushBitCount(), u8); break;
      case N_CHIP_MELODY_VOICES:      chip.setMelodyVoices(u8); break;
      case N_CHIP_STEAL:              chip.setSteal(u8); break;
      case N_MIDI_MANAGEMENT_CHANNEL: setProtocolMgmt(u8); break;
      case N_MIDI_MELODY_CHANNEL:     instrument.allOff(); melodyChannel = instrument.melodyChannel = u8; break;
      case N_MIDI_RHYTHM_CHANNEL:     rhythmChannel = instrument.rhythmChannel = u8; break;
      case N_PLAY_PANIC:              if (v >= 0.5f) { chip.allSoundOff(); instrument.allOff(); } break;
      case N_PLAY_LOCAL:              localPlay = v >= 0.5f; if (!localPlay) instrument.allOff(); break;
      case N_PLAY_PADS:               padsRequest = static_cast<int8_t>(u8); break;
      case N_PLAY_ROOT:               settings.root = u8; break;
      case N_PLAY_SCALE:              settings.scale = u8; break;
      case N_PLAY_OCTAVE:             settings.octave = s8; break;
      case N_PLAY_TRANSPOSE:          settings.transpose = s8; break;
      case N_PLAY_LATCH:              latchRequest = static_cast<int8_t>(v >= 0.5f); break;
      case N_PLAY_PRESSURE_TONE:      instrument.pressureTone = v; break;
      case N_LIGHT_BRIGHTNESS:        brightness = u8; break;
      case N_LIGHT_GAMMA:             gammaBase = v; break;
      case N_LIGHT_SCENE:             scene = u8; sceneRequest = static_cast<int8_t>(u8); break;
      case N_LIGHT_AUTO_SCENE:        autoScene = v >= 0.5f; break;
      case N_LIGHT_MAX_MA:            maxMa = static_cast<uint16_t>(v); break;
      case N_LIGHT_COLOR_ORDER:       colorOrder = u8; break;
      case N_LIGHT_TEST:              if (v >= 0.5f) testRequest = true; break;
      default:                        return;
    }
    if (c.flags & (mc::CTL_PERSIST | mc::CTL_PRESET)) markDirty();
  }

  bool recall(uint8_t bank, uint8_t slot) override {
    if (!programs.recall(bank, slot)) return false;
    if (bank) patchSlot[bank] = slot;
    markDirty();
    return true;
  }

  // Any core; saved on Core 0.
  bool store(uint8_t bank, uint8_t slot) override {
    if (!programs.store(bank, slot)) return false;
    snapsDirty = true;
    return true;
  }

  // The protocol's ROUTES_STORE (SysEx, on the control task, which also owns the table).
  bool storeRoutes() override {
    routesDirty = true;
    return true;
  }

  uint8_t slotCount(uint8_t bank) override { return programs.count(bank); }
  const char* slotName(uint8_t bank, uint8_t slot) override { return programs.name(bank, slot); }
  bool slotValue(uint8_t bank, uint8_t slot, uint16_t i, float& out) override {
    return programs.value(bank, slot, controlTable.at(i).nrpn, out);
  }

private:
  static uint8_t protocolMgmt();
  static void setProtocolMgmt(uint8_t ch);
};

static Host host;
static mc::ControlProtocol protocol(controlTable, host);

// Its matrix's frame for a preview over SysEx (FRAME?, 50), read where the light task draws it.
struct FieldFrames : mc::FrameSource {
  int width() const override { return field.MW; }
  int height() const override { return field.MH; }
  const uint8_t* rgb() const override { return field.previewRgb; }
  uint32_t nowMs() const override { return millis(); }
};
static FieldFrames fieldFrames;
uint8_t Host::protocolMgmt() { return protocol.managementChannel(); }
void Host::setProtocolMgmt(uint8_t ch) { protocol.setManagementChannel(ch); }

// ============================================================================
// NVS: every kept control's value in table order, under a hash of the table's ids; the snapshots;
// the live routes
// ============================================================================
static mc::KeptValues<CONTROL_COUNT> kept;

static void saveState() {
  kept.take(controlTable, host);
  appStore.putBytes("state", &kept, sizeof(kept));
}

static void loadState() {
  if (!appStore.getBytes("state", &kept, sizeof(kept)) || !kept.give(controlTable, host)) {
    mc::setDefaults(controlTable, host);
    applyMelodyPreset(chip, 0);
    applyRhythmPreset(chip, 0);
  }
  if (!appStore.getBytes("snaps", programs.snaps, sizeof(programs.snaps))) memset(programs.snaps, 0, sizeof(programs.snaps));
  static uint8_t blob[mc::route::RouteTable::BLOB_MAX];
  size_t n = 0;
  appStore.readSession([&n](Preferences& p) {
    const size_t len = p.getBytesLength("routes");
    if (len && len <= sizeof(blob)) n = p.getBytes("routes", blob, len);
  });
  if (n && !routeTable.load(blob, n)) {
    mc::logPrintf("routes: the saved table is for other inputs, using the defaults");
  }
  stateDirtyAtMs = 0;
}

static void saveRoutes() {
  static uint8_t blob[mc::route::RouteTable::BLOB_MAX];
  const size_t n = routeTable.save(blob, sizeof(blob));
  if (n) appStore.putBytes("routes", blob, n);
}

// ============================================================================
// MIDI on the audio task
// ============================================================================
// The field hears the melody on channel 1 and the drums on channel 10, whatever the settings say.
static void toLight(mc::MidiMsg m, bool rhythm) {
  m.status = static_cast<uint8_t>((m.status & 0xF0) | (rhythm ? 9 : 0));
  if (lightQueue) xQueueSend(lightQueue, &m, 0);
}

static bool forLight(const mc::MidiMsg& m) {
  const uint8_t t = m.status & 0xF0;
  return t == 0x80 || t == 0x90 || t == 0xD0 || t == 0xE0 || (t == 0xB0 && m.data1 == 64);
}

static void handleMidi(const mc::MidiMsg& m) {
  if (m.isRealtime()) {
    if (m.status == 0xF8) chip.clockPulse();
    return;
  }
  if (protocol.handle(m)) return;
  const uint8_t ch = m.channel();
  const bool mel = ch == melodyChannel, rhy = ch == rhythmChannel && !mel;
  if (!mel && !rhy) return;
  if (instrument.handle(m)) {
    if (forLight(m)) toLight(m, rhy);
    return;
  }
  if (m.isProgramChange()) { host.recall(mel ? 1 : 2, m.data1); return; }
  if (m.isCc()) mc::performanceCc(controlTable, host, mel ? MELODY : RHYTHM, m.data1, m.data2);
}

// What the routes send, played here: notes by the pads' engine, the rest by kind (instrument.h).
static void handleLocal(const LocalMsg& l) {
  if (!localPlay) return;
  if (instrument.handleLocal(l.m, l.rhythm)) return;
  if (l.m.isCc()) mc::performanceCc(controlTable, host, MELODY, l.m.data1, l.m.data2);
}

// ============================================================================
// The audio task
// ============================================================================
static volatile uint32_t renderUsAvg = 0, renderUsMax = 0;

static float stepOf(const mc::Control& c) {
  return c.type == mc::CtlType::Float ? (c.hi - c.lo) / 100.0f : 1.0f;
}

static void audioTask(void*) {
  static int16_t buf[AudioOut::BLOCK];
  uint32_t acc = 0, n = 0, peak = 0;
  for (;;) {
    Cmd c;
    while (xQueueReceive(cmdQueue, &c, 0) == pdTRUE) {
      switch (c.type) {
        case CMD_SET:     host.set(c.index, c.v); break;
        case CMD_STEP:    host.set(c.index, host.get(c.index) + c.v * stepOf(controlTable.at(c.index))); break;
        case CMD_PROGRAM: host.recall(c.a, c.b); break;
        case CMD_NOTE:    if (c.b) chip.noteOn(c.a, c.b); else chip.noteOff(c.a); break;
        case CMD_HIT:     chip.hit(c.a, c.b); break;
      }
    }
    LocalMsg l;
    while (xQueueReceive(localQueue, &l, 0) == pdTRUE) handleLocal(l);
    midiUsb.drain([](const mc::MidiMsg& m) { handleMidi(m); });

    const uint32_t t0 = micros();
    chip.render(buf, AudioOut::BLOCK);
    const uint32_t us = micros() - t0;
    acc += us; if (us > peak) peak = us;
    if (++n == 500) { renderUsAvg = acc / n; renderUsMax = peak; acc = n = peak = 0; }

    audio.write(buf, AudioOut::BLOCK);
  }
}

static void enqueue(const Cmd& c) { if (cmdQueue) xQueueSend(cmdQueue, &c, pdMS_TO_TICKS(20)); }

// ============================================================================
// The routes' sink (the control task): USB MIDI out, local play, the light; controls by queue
// ============================================================================
struct DeviceSink : mc::route::Sink {
  void setControl(uint16_t nrpn, float norm) override {
    const int i = controlTable.indexOfNrpn(nrpn);
    if (i < 0) return;
    const mc::Control& c = controlTable.at(i);
    enqueue({CMD_SET, 0, 0, static_cast<uint16_t>(i), c.lo + (c.hi - c.lo) * norm});
  }
  void stepControl(uint16_t nrpn, int steps) override {
    const int i = controlTable.indexOfNrpn(nrpn);
    if (i >= 0) enqueue({CMD_STEP, 0, 0, static_cast<uint16_t>(i), static_cast<float>(steps)});
  }
  // Modulation lands with the layers' mod inputs; until then a T_MOD route is kept but silent.
  void modulate(uint16_t, float) override {}

  void midi(const mc::MidiMsg& in) override {
    mc::MidiMsg m = in;
    const uint8_t t = m.status & 0xF0;
    const bool noteish = t == 0x80 || t == 0x90 || t == 0xA0;
    const bool rhythm = noteish && settings.pads == PADS_RHYTHM;
    if (rhythm) m.status = static_cast<uint8_t>(t | ((rhythmChannel - 1) & 0x0F));  // drums go out as drums
    usbSend(m);
    if (!localPlay) return;
    LocalMsg l{m, rhythm};
    if (localQueue) xQueueSend(localQueue, &l, 0);
    if (forLight(m)) {
      mc::MidiMsg f = m;
      f.status = static_cast<uint8_t>(t | (rhythm ? 9 : 0));
      field.handleMidi(f);
    }
  }
};
static DeviceSink sink;

// ============================================================================
// SysEx: answered on the control task, which also owns the route table
// ============================================================================
static mc::SysExInbox sysexInbox;

static void queueSysEx(void*, const uint8_t* d, size_t n, uint8_t port) { sysexInbox.put(port, d, n); }

struct ReplyOut : mc::MidiOut {
  uint8_t src = 0;
  void writeRaw(const uint8_t* d, size_t n, bool mark = true) override {
    xSemaphoreTake(usbLock, portMAX_DELAY);
    midiUsb.setTxCable(src);
    midiUsb.writeRaw(d, n, mark);
    midiUsb.setTxCable(0);
    xSemaphoreGive(usbLock);
  }
};
static ReplyOut replyOut;

// ============================================================================
// The control task
// ============================================================================
static const uint8_t ENGINE_COLOR[2][3] = {{40, 200, 255}, {255, 140, 20}};  // melody cyan, rhythm amber

static void setPads(uint8_t mode, uint32_t now) {
  if (mode > PADS_RHYTHM || mode == settings.pads) return;
  router.releaseAll(sink);  // the held notes end where they began
  settings.pads = mode;
  const uint8_t* c = ENGINE_COLOR[mode];
  overlay.show(mode == PADS_RHYTHM ? "RH" : "ME", c[0], c[1], c[2], now);
  markDirty();
}

static void handleAction(const Action& a, uint32_t now) {
  switch (a.type) {
    case A_PATCH: {
      const uint8_t bank = settings.pads == PADS_RHYTHM ? 2 : 1;
      const int count = bank == 1 ? MELODY_PRESET_COUNT : RHYTHM_PRESET_COUNT;
      int slot = (patchSlot[bank] + a.value) % count;
      if (slot < 0) slot += count;
      patchSlot[bank] = static_cast<uint8_t>(slot);
      enqueue({CMD_PROGRAM, bank, static_cast<uint8_t>(slot), 0, 0});
      usbSend(mc::MidiMsg::programChange(bank == 1 ? melodyChannel : rhythmChannel, static_cast<uint8_t>(slot)));
      const uint8_t* c = ENGINE_COLOR[bank - 1];
      overlay.showNumber(slot + 1, false, c[0], c[1], c[2], now);
      break;
    }
    case A_PADS:      setPads(static_cast<uint8_t>(a.value), now); break;
    case A_ROOT:      overlay.show(NOTE_NAMES[a.value % 12], 255, 255, 255, now); markDirty(); break;
    case A_SCALE:     overlay.show(SCALE_CODES[a.value % SCALE_COUNT], 255, 220, 60, now); markDirty(); break;
    case A_OCTAVE:    overlay.showNumber(a.value, true, 120, 255, 120, now); markDirty(); break;
    case A_TRANSPOSE: overlay.showNumber(a.value, true, 200, 120, 255, now); markDirty(); break;
    case A_LATCH:     overlay.show("LA", a.value ? 60 : 255, a.value ? 255 : 40, 40, now); break;
    case A_STORE: {
      const uint8_t slot = nextSnap;
      nextSnap = static_cast<uint8_t>((slot + 1) % SNAPSHOTS);
      host.store(0, slot);
      const char txt[3] = {'S', static_cast<char>('1' + slot), 0};
      overlay.show(txt, 255, 255, 255, now);
      break;
    }
    default: break;
  }
}

static void scanInputs(uint32_t now) {
#if SOC_TOUCH_SENSOR_SUPPORTED
  pads.scan(now);
  for (uint8_t i = 0; i < pads.size() && i < PADS; ++i) {
    const auto& p = pads.pad(i);
    play.pad(i, pads.eventsOf(i), p.velocity(), p.pressure());
  }
#endif
  const int steps = enc.update(now);
  const uint8_t push = encPush.update(now);
  play.encoder(steps, push, encPush.pressed());
  analog.scan();
  joy[0].update(analog.mvOf(0), now);
  joy[1].update(analog.mvOf(1), now);
  play.joystick(joy[0].value(), joy[1].value());
  play.joyClick(joyClick.update(now));
}

static void stepLight(uint32_t now, float dt) {
  mc::MidiMsg m;
  while (xQueueReceive(lightQueue, &m, 0) == pdTRUE) field.handleMidi(m);
  if (sceneRequest >= 0) { field.recallScene(sceneRequest); sceneRequest = -1; }
  field.autoMode = autoScene;
  static uint32_t testUntil = 0;
  if (testRequest) { testRequest = false; testUntil = now + 4000; }
  field.testPatternOn = testUntil && static_cast<int32_t>(testUntil - now) > 0;
  if (!field.testPatternOn) testUntil = 0;
  light.brightness = brightness;
  light.colorOrder = colorOrder;
  light.gamma = gammaBase;
  light.maxMilliamps = battery.isLow() ? maxMa / 2 : maxMa;
  field.step(dt);
  if (!field.rawFrame) {
    overlay.lowBattery = battery.isLow();
    overlay.compose(field.previewRgb, MATRIX_W, MATRIX_H, now);
  }
  lightMa = light.flush(field.previewRgb, field.rawFrame, ledBytes, field.gammaPush);
  strip.show(ledBytes);
}

static void controlTask(void*) {
  TickType_t wake = xTaskGetTickCount();
  uint32_t lastLight = millis(), lastBattery = 0;
  for (;;) {
    const uint32_t now = millis();
    if (padsRequest >= 0) { setPads(static_cast<uint8_t>(padsRequest), now); padsRequest = -1; }
    if (latchRequest >= 0) { play.setLatch(latchRequest != 0); latchRequest = -1; }

    scanInputs(now);
    router.process(bus, sink);
    Action a;
    while (play.next(a)) handleAction(a, now);

    health.step();
    mc::ota::serviceUpdates(updates, health);
    mc::SysExInbox::Request rq;
    while (sysexInbox.take(rq)) {
      replyOut.src = rq.src;
      protocol.handleSysEx(rq.data, rq.len, replyOut, rq.src);
    }

    if (now - lastBattery >= 200) {
      battery.update(mc::in::AnalogInputs::readMv(BATTERY_PIN, 16), (now - lastBattery) * 0.001f);
      lastBattery = now;
    }
    if (now - lastLight >= 16) {
      stepLight(now, (now - lastLight) * 0.001f);
      lastLight = now;
    }

    if (stateDirtyAtMs && now - stateDirtyAtMs > 2000) { stateDirtyAtMs = 0; saveState(); }
    if (snapsDirty) { snapsDirty = false; appStore.putBytes("snaps", programs.snaps, sizeof(programs.snaps)); }
    if (routesDirty) { routesDirty = false; saveRoutes(); }

    vTaskDelayUntil(&wake, pdMS_TO_TICKS(2));
  }
}

// ============================================================================
// The web page's API (Core 0)
// ============================================================================
struct WebAsk {
  void control(uint16_t i, float v) { enqueue({CMD_SET, 0, 0, i, v}); }
  void program(uint8_t bank, uint8_t slot) { enqueue({CMD_PROGRAM, bank, slot, 0, 0}); }
  void note(uint8_t n, uint8_t vel) { enqueue({CMD_NOTE, n, vel, 0, 0}); }
  void hit(uint8_t n, uint8_t vel) { enqueue({CMD_HIT, n, vel, 0, 0}); }
};
static WebAsk webAsk;

static void mountRoutes(WebServer& s, mc::NetShell&, void*) {
  mc::mountControlApi(s, controlTable, host, webAsk);
  s.on("/api/stats", HTTP_GET, [&s]() {
    String j = "{\"renderUs\":" + String(renderUsAvg) + ",\"renderUsMax\":" + String(renderUsMax) +
               ",\"blockUs\":" + String(AudioOut::BLOCK * 1000000UL / SAMPLE_RATE) +
               ",\"heap\":" + String(ESP.getFreeHeap()) + ",\"audio\":" + (audio.running() ? "true" : "false") +
               ",\"lightMa\":" + String(lightMa, 0) + ",\"battery\":" + (battery.present() ? "true" : "false") +
               ",\"batteryMv\":" + String(battery.millivolts(), 0) + ",\"batteryPct\":" + String(battery.percent()) +
               ",\"batteryLow\":" + (battery.isLow() ? "true" : "false") + "}";
    s.send(200, "application/json", j);
  });
}

// ============================================================================
// setup
// ============================================================================
static void beginInputs() {
#if SOC_TOUCH_SENSOR_SUPPORTED
  if (!pads.begin(PAD_GPIOS, PADS)) mc::logPrintf("pads: a pad pin is not a touch pin");
#endif
  analog.begin(JOY_PINS, 2);
  analog.scan();
  for (uint8_t i = 0; i < 2; ++i) {
    joy[i].cfg.cal.centered = true;
    joy[i].cfg.cal.lo = 150;  // millivolts; the centre is where the stick rests at power-on
    joy[i].cfg.cal.hi = 3050;
    joy[i].cfg.cal.center = analog.mvOf(i);
    joy[i].cfg.cal.deadzone = 0.06f;
  }
  joyClick.begin(JOY_CLICK_PIN);
  encPush.begin(ENC_PUSH_PIN);
  encPush.gestures.cfg.doubleMs = 250;
  if (!enc.begin(ENC_A_PIN, ENC_B_PIN)) mc::logPrintf("encoder: no pulse counter unit");
}

static void beginLight() {
  field.setGeometry(MATRIX_W, MATRIX_H);
  field.init();
  // 8x8: the pads' range fills the width; program changes are the chip's, not the field's scenes.
  field.cfg.keyLow = 48;
  field.cfg.keyHigh = 84;
  field.cfg.baseOctave = 4;
  field.pcAnyChannel = false;
  field.recallScene(scene, true);
  light.setGeometry(MATRIX_W, MATRIX_H);
  light.setMapping(true, 0, false);
  if (!strip.begin(MATRIX_PIN, LEDS)) mc::logPrintf("light: no RMT channel");
}

void setup() {
  health.begin();
  delay(100);
  cmdQueue = xQueueCreate(32, sizeof(Cmd));
  localQueue = xQueueCreate(32, sizeof(LocalMsg));
  lightQueue = xQueueCreate(32, sizeof(mc::MidiMsg));
  sysexInbox.begin(4);
  usbLock = xSemaphoreCreateMutex();

  const int bad = controlTable.firstProblem();
  if (bad >= 0) mc::logPrintf("controls.h: control %d (%s) is malformed", bad, controlTable.at(bad).id);
  if (bad < 0) health.pass(mc::ota::CHECK_CONTROLS);
  else health.fail(mc::ota::CHECK_CONTROLS);
  protocol.setRoutes(&routeTable);
  protocol.setFrames(&fieldFrames);
  updates.setVersion(SOUNDPAL_VERSION);
  protocol.setExtension(&updates);
  protocol.addExtension(&setupSysEx);
  loadState();

  midiUsb.begin(bsp::USB_PRODUCT_NAME, bsp::USB_MANUFACTURER, 2, bsp::USB_CABLE_NAMES);
  midiUsb.onSysEx(queueSysEx, nullptr);
  protocol.setConfigPort(midiUsb.isSupported() ? bsp::CONFIG_CABLE : 0xFF);

  const bool audioOk = audio.begin(SAMPLE_RATE, AUDIO_A_PIN, AUDIO_B_PIN);
  audio.setBridged(chip.outputMode() == OUT_PIEZO_BRIDGED);

  beginInputs();
  beginLight();

  http.setCustomIndexHtml(WEB_UI_HTML);
  http.setRouteMounter(mountRoutes, nullptr);
  http.attachTo(net);
  net.beginOff();
  net.start();

  xTaskCreatePinnedToCore(audioTask, "PalAudio", 6144, nullptr, 5, nullptr, 1);
  xTaskCreatePinnedToCore(controlTask, "PalControl", 8192, nullptr, 3, nullptr, 0);

  mc::logPrintf("SoundPal %s: audio %s on GPIO %d/%d, matrix on %d, USB %s", SOUNDPAL_VERSION,
                audioOk ? "PDM" : "FAILED", AUDIO_A_PIN, AUDIO_B_PIN, MATRIX_PIN, midiUsb.isSupported() ? "on" : "off");
  health.pass(mc::ota::CHECK_SETUP);
}

void loop() { vTaskDelete(nullptr); }
