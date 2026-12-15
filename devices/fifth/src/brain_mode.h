#pragma once
// fifth as the brain: mc::brain::Brain (companion's engine, microcell/brain/) on the Tab5's ports.
//   Bus A: Port A, the Unit MIDI (SAM2695, DIN out), the way round the hardware test found it.
//   Bus B: M5-Bus G6, a TRS out (the L6max on companion). Bus C: M5-Bus G52, a TRS out.
//   USB-A: the Launchkey, through TinyUSB's host (tiny_midi_link.h).
//   USB-C: cable 0 "fifth" gets the clock; cable 1 "fifth Config" is the configuration port.
// The brain runs in its own task on core 0, every millisecond; the screen runs in loop() on core 1
// and reads a snapshot the brain task writes, so drawing never holds up MIDI. The screen is the face
// in layouts/face.json (face_view.h); a touch becomes an action the brain task applies: a control set
// (the same path a set from the configuration port takes), a step toggled, a track chosen.
// Only main.cpp includes it.
#include <Arduino.h>
#include <M5Unified.h>
#include <atomic>
#include <cstdio>
#include <microcell/brain/brain.h>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_device_midi.h>

#include "board_tab5.h"
#include "common.h"
#include "controls.h"
#include "face_view.h"
#include "tiny_midi_link.h"

namespace fifth {
namespace brainmode {

static constexpr uint8_t CONFIG_CABLE = 1;

// What the screen shows, written by the brain task, read by the screen.
struct Snapshot {
  FaceState face;
  bool controller = false;
  char controllerName[16] = "";
  char bank[24] = "";
  bool usbMounted = false;
  uint32_t configMessages = 0;
};

struct State {
  mc::Storage storage{"fifth.brain"};
  TinyMidiLink link{tinyHost};
  mc::UartMidiPort busA;
  mc::UartMidiPort busB{mc::UartMidiConfig{&uartB, board::BUS_B_TX, -1, 256, 31250, "BusB"}};
  mc::UartMidiPort busC{mc::UartMidiConfig{&uartC, board::BUS_C_TX, -1, 256, 31250, "BusC"}};
  mc::UsbDeviceCable usbMusic{usbMidi, 0};
  mc::UsbDeviceCable usbConfig{usbMidi, CONFIG_CABLE};
  mc::brain::Brain brain;

  explicit State(bool portASwapped)
      : busA(mc::UartMidiConfig{&uartA, portASwapped ? board::BUS_A_RX : board::BUS_A_TX,
                                portASwapped ? board::BUS_A_TX : board::BUS_A_RX, 512, 31250, "BusA"}),
        brain(storage, busA, busB, busC, link, FIFTH) {}

  Snapshot snaps[2];
  std::atomic<uint8_t> front{0};
  uint32_t configMessages = 0;

  // the screen's touches, for the brain task to apply
  static constexpr uint8_t ACTIONS = 32;
  FaceAction actions[ACTIONS];
  std::atomic<uint8_t> aHead{0}, aTail{0};
};

static State* st = nullptr;

// From the screen (core 1): queue what a touch asks; dropped if the brain is 32 behind.
inline bool ask(const FaceAction& act) {
  const uint8_t h = st->aHead.load(), next = static_cast<uint8_t>((h + 1) % State::ACTIONS);
  if (next == st->aTail.load()) return false;
  st->actions[h] = act;
  st->aHead.store(next);
  return true;
}

// In the brain task: what the screen asked.
inline void apply(const FaceAction& a) {
  auto& b = st->brain;
  switch (a.kind) {
    case FaceAction::Kind::Set: b.host.set(a.index, a.value); break;
    case FaceAction::Kind::ToggleStep:
      b.sequencer.toggleStep(b.surface.activeTrackIdx(), static_cast<uint8_t>(a.index));
      b.surface.notifyExternalConfigChanged();
      break;
    case FaceAction::Kind::SelectTrack: b.surface.selectTrack(static_cast<uint8_t>(a.index)); break;
    default: break;
  }
}

inline void publish() {
  auto& b = st->brain;
  const uint8_t back = static_cast<uint8_t>(1 - st->front.load());
  Snapshot& s = st->snaps[back];
  FaceState& f = s.face;
  const uint16_t n = std::min<uint16_t>(b.controlTable.size(), FaceState::MAX_CONTROLS);
  for (uint16_t i = 0; i < n; ++i) f.values[i] = b.host.get(i);
  f.track = b.surface.activeTrackIdx();
  for (uint8_t t = 0; t < 8; ++t) std::snprintf(f.trackLabels[t], sizeof(f.trackLabels[t]), "%s", b.sequencer.track(t).label);
  const auto& tr = b.sequencer.track(f.track);
  f.length = tr.length;
  f.curStep = tr.curStep;
  f.steps = 0;
  for (uint8_t i = 0; i < tr.length && i < 32; ++i)
    if (tr.steps[i].active) f.steps |= 1u << i;
  f.playing = b.sequencer.isPlaying();
  std::snprintf(f.screen, sizeof(f.screen), "%u bpm  %s  T%u %s", b.sequencer.bpm(), f.playing ? "playing" : "stopped",
                f.track + 1, f.trackLabels[f.track]);
  s.controller = st->link.isConnected();
  st->link.name(s.controllerName, sizeof(s.controllerName));
  std::snprintf(s.bank, sizeof(s.bank), "%s", b.surface.bankTitle());
  s.usbMounted = tud_mounted();
  s.configMessages = st->configMessages;
  st->front.store(back);
}

// The brain's task: the controller, the configuration cable, the screen's writes, every millisecond.
inline void brainTask(void*) {
  auto& b = st->brain;
  uint32_t lastPublish = 0;
  for (;;) {
    const uint32_t now = millis();
    b.task(now);
    mc::MidiMsg m;
    while (usbMidi.poll(m)) {
      if (m.port == CONFIG_CABLE) {
        ++st->configMessages;
        b.config(m);
      }
    }
    while (st->aTail.load() != st->aHead.load()) {
      const uint8_t t = st->aTail.load(), next = static_cast<uint8_t>((t + 1) % State::ACTIONS);
      const FaceAction& a = st->actions[t];
      // a set followed by another of the same control: only the later one is sent
      const bool overtaken = a.kind == FaceAction::Kind::Set && next != st->aHead.load() &&
                             st->actions[next].kind == FaceAction::Kind::Set && st->actions[next].index == a.index;
      if (!overtaken) apply(a);
      st->aTail.store(next);
    }
    if (now - lastPublish >= 20) {
      lastPublish = now;
      publish();
    }
    vTaskDelay(1);
  }
}

// ---------------------------------------------------------------------------------------------------
// The screen: a header (the ports, the way to the test) over the face (layouts/face.json).

static constexpr int HEAD_H = 56, TEST_W = 180;
static FaceView* view = nullptr;

inline void drawHeader(const Snapshot& s) {
  static uint32_t last = ~0u;
  const uint32_t key = (s.controller ? 1u : 0u) | (s.usbMounted ? 2u : 0u) | (static_cast<uint32_t>(s.controllerName[3]) << 8) |
                       (s.configMessages ? 4u : 0u);
  if (key == last) return;
  last = key;
  auto& d = M5.Display;
  d.fillRect(0, 0, W, HEAD_H, pal::SURFACE);
  d.setFont(&fonts::DejaVu24);
  d.setTextColor(pal::TEXT, pal::SURFACE);
  d.setTextDatum(middle_left);
  d.drawString("fifth", 24, HEAD_H / 2);
  d.setFont(&fonts::DejaVu18);
  char line[96];
  d.setTextColor(s.controller ? pal::GREEN : pal::AMBER, pal::SURFACE);
  std::snprintf(line, sizeof(line), "USB-A %s", s.controller ? s.controllerName : "no controller");
  d.drawString(line, 120, HEAD_H / 2);
  d.setTextColor(s.usbMounted ? pal::GREEN : pal::MUTED, pal::SURFACE);
  std::snprintf(line, sizeof(line), "USB-C %s", s.usbMounted ? "connected" : "-");
  d.drawString(line, 420, HEAD_H / 2);
  d.setTextColor(pal::MUTED, pal::SURFACE);
  d.drawString(FIFTH_VERSION, 640, HEAD_H / 2);
  d.fillRoundRect(W - TEST_W - 8, 8, TEST_W, HEAD_H - 16, 8, pal::DIM);
  d.setTextDatum(middle_center);
  d.setTextColor(pal::TEXT, pal::DIM);
  d.drawString("Hardware test", W - TEST_W / 2 - 8, HEAD_H / 2);
}

inline void handleTouch(const Snapshot& s) {
  const uint8_t n = M5.Touch.getCount();
  if (n == 0) return;
  const auto& t = M5.Touch.getDetail(0);
  if (t.wasPressed() && t.y < HEAD_H && t.x > W - TEST_W - 16) {
    prefs.putUChar("mode", MODE_TEST);
    delay(100);
    ESP.restart();
  }
  FaceAction a;
  if (view->touch(t.x, t.y, t.wasPressed(), t.wasReleased(), s.face, a)) ask(a);
}

// ---------------------------------------------------------------------------------------------------

// After main.cpp's common start (the screen, prefs, the USB-C device).
inline void setup() {
  M5.Speaker.end();
  st = new State(prefs.getBool("porta_swap", false));
  auto& b = st->brain;

  b.wire();
  b.protocol.setConfigPort(CONFIG_CABLE);
  usbMidi.onSysEx(
      [](void*, const uint8_t* d, size_t n, uint8_t port) {
        if (port == CONFIG_CABLE) st->brain.configSysEx(d, n, st->usbConfig, port);
      },
      nullptr);

  st->busA.begin();
  st->busB.begin();
  st->busC.begin();
  M5.Power.setExtOutput(true, m5::ext_port_mask_t::ext_USB);  // 5 V on the USB-A socket
  b.start();
  b.midiClockOut.addOutput(st->usbMusic);
  st->link.begin();
  publish();

  // core 0, above loop() and Wi-Fi's tasks; the clock ticks in esp_timer's task
  xTaskCreatePinnedToCore(brainTask, "brain", 8192, nullptr, 10, nullptr, 0);

  mc::ui::Face face;
  std::string err;
  if (!mc::ui::readFace(std::string(FACE_JSON), face, err)) mc::logPrintf("fifth face: %s", err.c_str());
  view = new FaceView(b.controlTable, std::move(face));
  view->setBounds(mc::ui::Rect{0, HEAD_H + 8, W, H - HEAD_H - 8});

  M5.Display.fillScreen(pal::BG);
  mc::logPrintf("fifth %s: brain up", FIFTH_VERSION);
}

inline void loop() {
  M5.update();
  static Snapshot s;
  s = st->snaps[st->front.load()];  // a copy: the brain may write the other one meanwhile
  handleTouch(s);
  static uint32_t frameMs = 0;
  const uint32_t now = millis();
  if (now - frameMs >= 16) {
    frameMs = now;
    drawHeader(s);
    view->draw(s.face);
  }
  delay(2);
}

}  // namespace brainmode
}  // namespace fifth
