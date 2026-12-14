#include <Arduino.h>
#include <M5Unified.h>
#include <microcell/clock.h>
#include <microcell/control_protocol.h>
#include <microcell/log.h>
#include <microcell/net_http_sync.h>
#include <microcell/net_shell.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_midi_host.h>
#include "atom_display.h"
#include "controls.h"
#include "board_atoms3r.h"
#include "companion_web.h"
#include <microcell/brain/brain.h>
#include <microcell/ota/tag.h>

// What the flasher finds in its flash over serial (ota/tag.h): its config port is DIN, too slow
// for updates over SysEx, so it is flashed whole over USB or updated over Wi-Fi.
MC_IMAGE_TAG("companion");

// ============================================================================
// Declarative microcell-style Wiring Manifest for AtomS3R KeyCompanion v2
// ============================================================================

// 1. Board Hardware Topology & Core Transports
mc::Storage      storage(board::atoms3r::NVS_NAMESPACE);
mc::UsbMidiHost  usbMidi;
mc::UartMidiPort busA(board::atoms3r::BUS_A_SAM);
mc::UartMidiPort busB(board::atoms3r::BUS_B_MIXER);
mc::UartMidiPort busC(board::atoms3r::BUS_C_EXT);

// 2. The brain (microcell/brain/): clock, tracks, keys, Cells loop, the gear on Bus A, B and C, the
//    Launchkey's pages and the controls (controls.h). Runs on Core 1 with the screen.
mc::brain::Brain brain(storage, busA, busB, busC, usbMidi, companion::COMPANION);
Surface&         controller = brain.surface;

// 3. On-demand control plane (Core 0 while Wi-Fi is on), the web page and the screen
mc::NetShell     net(storage, &brain.params);
mc::NetHttpSync  netHttp;
CompanionWeb     companionWeb(brain.outputs, brain.sequencer, brain.cellsBridge, brain.params);
AtomDisplay      display;

// 4. The configuration port is the Unit MIDI's DIN in (Bus A's RX, GPIO1). Bus A's port already
//    opened the UART, so this only reads it. Replies go out on Bus C.
mc::UartMidiIn      configIn(board::atoms3r::CONFIG_IN);
mc::MidiOut&        replyOut = busC;

bool btnWifiToggled   = false;
bool suppressBootHold = false;

// Wi-Fi is a manual toggle that survives reboots (incl. the one after an OTA flash).
constexpr const char* WIFI_ON_KEY = "wifi_on";

void handleWifiToggle() {
  bool turningOn = net.toggle();
  uint8_t on = turningOn ? 1 : 0;
  storage.putBytes(WIFI_ON_KEY, &on, sizeof(on));
  controller.notifyWifiState(turningOn,
                             turningOn ? net.mdnsHost() : "Perf Mode");
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.BtnA.setHoldThresh(600);
  M5.Ex_I2C.release();

  // Hold AtomS3R screen button during boot -> enable Wi-Fi/OTA immediately
  M5.update();
  bool bootHold = M5.BtnA.isPressed();
  suppressBootHold = bootHold;
  uint8_t savedWifi = 0;
  storage.getBytes(WIFI_ON_KEY, &savedWifi, sizeof(savedWifi));
  bool bootWifi = bootHold || savedWifi == 1;

  brain.wire();
  companionWeb.attachControls(brain.controlTable, brain.host);
  brain.protocol.setConfigPort(board::atoms3r::CONFIG_PORT);
  configIn.onSysEx([](void*, const uint8_t* d, size_t n, uint8_t port) {
    brain.configSysEx(d, n, replyOut, port);
  });

  display.begin();
  netHttp.attachTo(net);
  companionWeb.attachTo(netHttp);
  net.beginOff();
  if (bootWifi) {
    net.start();
    controller.notifyWifiState(true, bootHold ? "Boot Wi-Fi" : "Wi-Fi (kept on)");
    if (bootHold) {
      uint8_t on = 1;
      storage.putBytes(WIFI_ON_KEY, &on, sizeof(on));
    }
  }
  display.render(controller, brain.outputs, brain.sequencer, net, millis(), true);

  busA.begin();
  busB.begin();
  busC.begin();
  brain.start();

  usbMidi.begin();
  mc::logPrintf("KeyCompanion v2 boot complete (Wi-Fi:%s)", net.isActive() ? "ON" : "OFF");
}

void loop() {
  M5.update();
  configIn.drain([](const mc::MidiMsg& m) { brain.config(m); });

  // Suppress accidental Panic/Toggle while user is still releasing boot-hold BtnA
  if (suppressBootHold) {
    if (!M5.BtnA.isPressed()) suppressBootHold = false;
  } else {
    if (M5.BtnA.wasClicked()) {
      controller.cyclePage();
    } else if (M5.BtnA.wasHold()) {
      controller.triggerPanic();
    }
    if (M5.BtnA.pressedFor(2000)) {
      if (!btnWifiToggled) {
        btnWifiToggled = true;
        handleWifiToggle();
      }
    } else {
      btnWifiToggled = false;
    }
  }

  if (controller.consumeWifiToggleRequest()) {
    handleWifiToggle();
  }

  // Control plane runs on Core 0 while Wi-Fi is active; Core 1 stays dedicated to RT MIDI & UI
  uint32_t now = millis();
  companionWeb.setUsbStatus(brain.launchkey.isConnected(), brain.launchkey.isDawActive());
  if (net.consumeIpPopup()) {
    controller.notifyWifiState(true, net.currentIp());
  }
  if (net.consumeConfigChanged()) {
    controller.notifyExternalConfigChanged();
  }

  brain.task(now);  // the Launchkey in, a pushed Cells loop's popup, the surface's feedback out
  display.render(controller, brain.outputs, brain.sequencer, net, now);
  display.flushPending(controller, brain.outputs, brain.sequencer, net, now);
}
