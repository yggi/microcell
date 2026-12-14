#include <Arduino.h>
#include <M5Unified.h>
#include <microcell/clock.h>
#include <microcell/log.h>
#include <microcell/net_http_sync.h>
#include <microcell/net_shell.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_midi_host.h>
#include "atom_display.h"
#include "board_atoms3r.h"
#include <microcell/cells/bridge.h>
#include "companion_web.h"
#include "controller.h"
#include "devices/launchkey_mk4_card.h"
#include "routes.h"
#include "tracks.h"

// ============================================================================
// Declarative microcell-style Wiring Manifest for AtomS3R KeyCompanion v2
// ============================================================================

// 1. Board Hardware Topology & Core Transports
mc::Storage      storage(board::atoms3r::NVS_NAMESPACE);
mc::UsbMidiHost  usbMidi;
mc::UartMidiPort busA(board::atoms3r::BUS_A_SAM);
mc::UartMidiPort busB(board::atoms3r::BUS_B_MIXER);
mc::UartMidiPort busC(board::atoms3r::BUS_C_EXT);

// 2. Core Clock, Musical Engines & On-Demand Control Plane (Core 0)
mc::MasterClock     masterClock;
mc::MidiClockOut    midiClockOut;
mc::TransposeEngine transposeEngine(storage);
mc::ParamRegistry   params;
mc::NetShell        net(storage, &params);
mc::NetHttpSync     netHttp;

// 3. Gear on the ports, and the voices that play through them (routes.h declares the routes)
mc::gear::Sam2695       samDevice(busA);
mc::gear::LiveTrakL6max l6Device(busB, storage);
mc::gear::CircuitTracks circuit(busC);
mc::voice::Voices       voices;
Outputs                 outputs{voices, samDevice, l6Device, circuit};
LaunchkeyMk4Card        launchkey(usbMidi);

// 4. Companion Application Modules
Sequencer       sequencer(masterClock, voices, transposeEngine, storage, TRACK_DEFAULTS);
mc::cells::Bridge     cellsBridge(masterClock, voices, transposeEngine, params);
CompanionWeb    companionWeb(outputs, sequencer, cellsBridge, params);
SynthController controller(outputs, sequencer, launchkey);
AtomDisplay     display;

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

  voices.addPort(busA, &samDevice);
  voices.addPort(busB);
  voices.addPort(busC);
  voices.setRoutes(ROUTES, routes::COUNT);
  voices.setClock(millis);

  display.begin();
  transposeEngine.load();
  controller.attachCells(&cellsBridge.loopPlayer(), &params);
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
  display.render(controller, outputs, sequencer, net, millis(), true);

  busA.begin();
  busB.begin();
  busC.begin();
  l6Device.begin();
  samDevice.begin();
  sequencer.begin();
  applySamVoices(sequencer, voices);
  cellsBridge.begin();

  // 24 PPQN MasterClock fan-out: Hardware Clock Out -> Transpose -> Sequencer -> Cells Loop Player
  midiClockOut.addOutput(busB);
  midiClockOut.addOutput(busC);
  masterClock.addListener(&midiClockOut);
  masterClock.addListener(&transposeEngine);
  masterClock.addListener(&sequencer);
  masterClock.addListener(&cellsBridge.loopPlayer());
  masterClock.begin();

  usbMidi.begin();
  mc::logPrintf("KeyCompanion v2 boot complete (Wi-Fi:%s)", net.isActive() ? "ON" : "OFF");
}

void loop() {
  M5.update();
  launchkey.task(controller);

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
  companionWeb.setUsbStatus(launchkey.isConnected(), launchkey.isDawActive());
  if (net.consumeIpPopup()) {
    controller.notifyWifiState(true, net.currentIp());
  }
  char pushedName[mc::EventLoopPlayer::NAME_CAP];
  if (cellsBridge.consumePushPopup(pushedName, sizeof(pushedName))) {
    controller.notifyCellsPushed(pushedName);
  }
  if (net.consumeConfigChanged()) {
    controller.notifyExternalConfigChanged();
  }

  controller.updateUi(now);
  display.render(controller, outputs, sequencer, net, now);
  display.flushPending(controller, outputs, sequencer, net, now);
}
