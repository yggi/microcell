#pragma once
// fifth as the brain: mc::brain::Brain (companion's engine, microcell/brain/) on the Tab5's ports.
//   Bus A: Port A, the Unit MIDI (SAM2695, DIN out), the way round the hardware test found it.
//   Bus B: M5-Bus G6, a TRS out (the L6max on companion). Bus C: M5-Bus G52, a TRS out.
//   USB-A: the Launchkey, through TinyUSB's host (tiny_midi_link.h).
//   USB-C: cable 0 "fifth" gets the clock; cable 1 "fifth Config" is the configuration port.
// The brain runs in its own task on core 0, every millisecond; the screen runs in loop() on core 1
// and reads a snapshot the brain task writes, so drawing never holds up MIDI. A touch becomes a
// control write that the brain task applies, the same path a set from the configuration port takes.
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
#include "tiny_midi_link.h"

namespace fifth {
namespace brainmode {

static constexpr uint8_t CONFIG_CABLE = 1;

// What the screen shows, written by the brain task, read by the screen.
struct Snapshot {
  uint16_t bpm = 0;
  bool playing = false;
  bool controller = false;
  char controllerName[16] = "";
  uint8_t mode = 0;
  char bank[24] = "";
  uint8_t track = 0;
  char trackLabel[8] = "";
  bool usbMounted = false;
  uint32_t configMessages = 0;
};

// A control write from the screen, applied by the brain task.
struct Write {
  uint16_t index;
  float value;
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

  static constexpr uint8_t WRITES = 16;
  Write writes[WRITES];
  std::atomic<uint8_t> wHead{0}, wTail{0};
};

static State* st = nullptr;

// From the screen (core 1): queue a write; dropped if the brain is 16 behind.
inline bool write(uint16_t index, float value) {
  const uint8_t h = st->wHead.load(), next = static_cast<uint8_t>((h + 1) % State::WRITES);
  if (next == st->wTail.load()) return false;
  st->writes[h] = {index, value};
  st->wHead.store(next);
  return true;
}

inline void publish() {
  auto& b = st->brain;
  const uint8_t back = static_cast<uint8_t>(1 - st->front.load());
  Snapshot& s = st->snaps[back];
  s.bpm = b.sequencer.bpm();
  s.playing = b.sequencer.isPlaying();
  s.controller = st->link.isConnected();
  st->link.name(s.controllerName, sizeof(s.controllerName));
  s.mode = static_cast<uint8_t>(b.surface.currentMode());
  std::snprintf(s.bank, sizeof(s.bank), "%s", b.surface.bankTitle());
  s.track = b.surface.activeTrackIdx();
  std::snprintf(s.trackLabel, sizeof(s.trackLabel), "%s", b.sequencer.track(s.track).label);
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
    while (st->wTail.load() != st->wHead.load()) {
      const Write w = st->writes[st->wTail.load()];
      b.host.set(w.index, w.value);
      st->wTail.store(static_cast<uint8_t>((st->wTail.load() + 1) % State::WRITES));
    }
    if (now - lastPublish >= 20) {
      lastPublish = now;
      publish();
    }
    vTaskDelay(1);
  }
}

// ---------------------------------------------------------------------------------------------------
// The screen: a status page until the pages of step 3 come (layouts as data, mc::ui).

static constexpr int HEAD_H = 72, BTN_W = 240, BTN_H = 96, BTN_Y = H - BTN_H - 24;
enum Button : uint8_t { B_PLAY, B_TEMPO_DOWN, B_TEMPO_UP, B_TEST, B_COUNT };
static const char* const BUTTON_LABELS[B_COUNT] = {"Play", "Tempo -", "Tempo +", "Hardware test"};

inline int buttonX(uint8_t b) { return 24 + b * (BTN_W + 24); }

inline void drawButtons(const Snapshot& s) {
  auto& d = M5.Display;
  d.setFont(&fonts::DejaVu24);
  d.setTextDatum(middle_center);
  for (uint8_t b = 0; b < B_COUNT; ++b) {
    const uint16_t fill = b == B_PLAY ? (s.playing ? pal::GREEN : pal::CYAN) : b == B_TEST ? pal::DIM : pal::BORDER;
    d.fillRoundRect(buttonX(b), BTN_Y, BTN_W, BTN_H, 12, fill);
    d.setTextColor(b == B_PLAY ? pal::BG : pal::TEXT, fill);
    d.drawString(b == B_PLAY && s.playing ? "Stop" : BUTTON_LABELS[b], buttonX(b) + BTN_W / 2, BTN_Y + BTN_H / 2);
  }
}

inline void drawStatus(const Snapshot& s) {
  static M5Canvas body(&M5.Display);
  if (!body.getBuffer()) {
    body.setColorDepth(16);
    body.setPsram(true);
    body.createSprite(W, BTN_Y - HEAD_H - 16);
  }
  body.fillScreen(pal::BG);
  body.setTextDatum(top_left);
  body.setFont(&fonts::DejaVu72);
  body.setTextColor(pal::TEXT, pal::BG);
  char line[96];
  std::snprintf(line, sizeof(line), "%u bpm", s.bpm);
  body.drawString(line, 24, 24);
  body.setFont(&fonts::DejaVu40);
  body.setTextColor(s.playing ? pal::GREEN : pal::MUTED, pal::BG);
  body.drawString(s.playing ? "playing" : "stopped", 24, 120);
  body.setTextColor(pal::TEXT, pal::BG);
  std::snprintf(line, sizeof(line), "Track %u  %s", s.track + 1, s.trackLabel);
  body.drawString(line, 24, 190);
  std::snprintf(line, sizeof(line), "%s  %s", mc::brain::ux::MODE_NAMES[s.mode % mc::brain::ux::MODE_COUNT], s.bank);
  body.drawString(line, 24, 250);
  body.setFont(&fonts::DejaVu24);
  body.setTextColor(s.controller ? pal::GREEN : pal::AMBER, pal::BG);
  std::snprintf(line, sizeof(line), "USB-A: %s", s.controller ? s.controllerName : "plug in a Launchkey");
  body.drawString(line, 24, 330);
  body.setTextColor(s.usbMounted ? pal::GREEN : pal::MUTED, pal::BG);
  std::snprintf(line, sizeof(line), "USB-C: %s, %lu config messages", s.usbMounted ? "a computer" : "nothing",
                (unsigned long)s.configMessages);
  body.drawString(line, 24, 370);
  body.pushSprite(0, HEAD_H + 8);
}

inline void drawHeader() {
  auto& d = M5.Display;
  d.fillRect(0, 0, W, HEAD_H, pal::SURFACE);
  d.setFont(&fonts::DejaVu24);
  d.setTextColor(pal::TEXT, pal::SURFACE);
  d.setTextDatum(middle_left);
  d.drawString("fifth", 24, HEAD_H / 2);
  d.setFont(&fonts::DejaVu18);
  d.setTextColor(pal::MUTED, pal::SURFACE);
  d.setTextDatum(middle_right);
  d.drawString(FIFTH_VERSION, W - 24, HEAD_H / 2);
}

inline void handleTouch(const Snapshot& s) {
  if (M5.Touch.getCount() == 0) return;
  const auto& t = M5.Touch.getDetail(0);
  if (!t.wasPressed() || t.y < BTN_Y || t.y >= BTN_Y + BTN_H) return;
  const auto& table = st->brain.controlTable;
  for (uint8_t b = 0; b < B_COUNT; ++b) {
    if (t.x < buttonX(b) || t.x >= buttonX(b) + BTN_W) continue;
    switch (b) {
      case B_PLAY: write(table.indexOfNrpn(mc::brain::N_PLAY), s.playing ? 0 : 1); break;
      case B_TEMPO_DOWN: write(table.indexOfNrpn(mc::brain::N_BPM), s.bpm - 1); break;
      case B_TEMPO_UP: write(table.indexOfNrpn(mc::brain::N_BPM), s.bpm + 1); break;
      case B_TEST:
        prefs.putUChar("mode", MODE_TEST);
        delay(100);
        ESP.restart();
        break;
      default: break;
    }
  }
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

  M5.Display.fillScreen(pal::BG);
  drawHeader();
  mc::logPrintf("fifth %s: brain up", FIFTH_VERSION);
}

inline void loop() {
  M5.update();
  const Snapshot s = st->snaps[st->front.load()];  // a copy: the brain may write the other one meanwhile
  handleTouch(s);
  static uint32_t frameMs = 0;
  const uint32_t now = millis();
  if (now - frameMs >= 50) {
    frameMs = now;
    drawStatus(s);
    drawButtons(s);
  }
  delay(5);
}

}  // namespace brainmode
}  // namespace fifth
