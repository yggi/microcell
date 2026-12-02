#include <Arduino.h>
#include <M5Unified.h>
#include <microcell/clock.h>
#include <microcell/log.h>
#include <microcell/net_shell.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include <microcell/uart_midi.h>
#include <microcell/usb_midi_host.h>
#include "atom_display.h"
#include "board_atoms3r.h"
#include "companion_web.h"
#include "controller.h"
#include "devices/l6max_device.h"
#include "devices/sam2695_device.h"
#include "midi_router.h"
#include "sequencer.h"

// --- 1. Board Hardware Topology & Core Transports ---
mc::Storage      storage(board::atoms3r::NVS_NAMESPACE);
mc::UsbMidiHost  usbMidi;
mc::UartMidiPort busA(board::atoms3r::BUS_A_SAM);
mc::UartMidiPort busB(board::atoms3r::BUS_B_MIXER);
mc::UartMidiPort busC(board::atoms3r::BUS_C_EXT);

// --- 2. Core Clock, Musical Engines & Control Plane (Core 0 on-demand) ---
mc::MasterClock     masterClock;
mc::MidiClockOut    midiClockOut;
mc::TransposeEngine transposeEngine(storage);
mc::ParamRegistry   params;
mc::NetShell        net(storage, &params);

// --- 3. Hardware Device Cards ---
Sam2695Device samDevice(busA);
L6MaxDevice   l6Device(busB, storage);

// --- 4. Companion App Wiring ---
MidiRouter      midiRouter(samDevice, l6Device, busA, busB, busC);
Sequencer       sequencer(masterClock, midiRouter, transposeEngine, storage);
CompanionWeb    companionWeb(midiRouter, sequencer, params);
SynthController controller(midiRouter, sequencer, usbMidi);
AtomDisplay     display;

bool wasConnected = false;
bool btnWifiToggled = false;
bool suppressBootHold = false;

void handleWifiToggle() {
  bool turningOn = net.toggle();
  controller.notifyWifiState(turningOn,
                             turningOn ? net.mdnsHost() : "Perf Mode");
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.BtnA.setHoldThresh(600);
  M5.Ex_I2C.release();

  // Check if AtomS3R screen button is held during boot -> enable Wi-Fi/OTA
  M5.update();
  bool bootWifi = M5.BtnA.isPressed();
  suppressBootHold = bootWifi;

  display.begin();
  transposeEngine.load();
  companionWeb.attachTo(net);
  net.beginOff();
  if (bootWifi) {
    net.start();
    controller.notifyWifiState(true, "Boot Wi-Fi");
  }
  display.render(controller, midiRouter, sequencer, net, millis(), true);

  busA.begin();
  busB.begin();
  busC.begin();
  l6Device.begin();
  samDevice.begin();
  sequencer.begin();

  // Wire 24 PPQN MasterClock fan-out: Hardware Clock Out -> Transpose -> Sequencer
  midiClockOut.addOutput(busB);
  midiClockOut.addOutput(busC);
  masterClock.addListener(&midiClockOut);
  masterClock.addListener(&transposeEngine);
  masterClock.addListener(&sequencer);
  masterClock.begin();

  usbMidi.begin();
  mc::logPrintf("KeyCompanion v2 boot complete (Wi-Fi:%s)", net.isActive() ? "ON" : "OFF");
}

void loop() {
  M5.update();
  usbMidi.task();

  // Suppress accidental Panic/Toggle while user is still releasing boot-hold BtnA
  if (suppressBootHold) {
    if (!M5.BtnA.isPressed()) suppressBootHold = false;
  } else {
    // AtomS3R screen button:
    //   - Short click (<600ms): cycle sub-page / encoder mode
    //   - Hold (>=600ms): MIDI Panic once
    //   - Long hold (>=2000ms): toggle Wi-Fi / OTA mode once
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

  // USB hot-plug state transitions
  bool nowConnected = usbMidi.isConnected();
  if (nowConnected && !wasConnected) {
    delay(150);
    controller.onUsbConnected();
  } else if (!nowConnected && wasConnected) {
    controller.onUsbDisconnected();
  }
  wasConnected = nowConnected;

  // Drain all pending USB MIDI events with zero UI blocking
  mc::MidiMsg ev;
  while (usbMidi.popEvent(ev)) {
    controller.handleMidi(ev);
  }

  if (controller.consumeWifiToggleRequest()) {
    handleWifiToggle();
  }

  // Control plane runs on Core 0 when Wi-Fi is active; Core 1 only syncs flags
  uint32_t now = millis();
  companionWeb.setUsbStatus(nowConnected, controller.isDawActive());
  if (net.consumeIpPopup()) {
    controller.notifyWifiState(true, net.currentIp());
  }
  if (net.consumeConfigChanged()) {
    controller.notifyExternalConfigChanged();
  }

  // Rate-limited Launchkey OLED & AtomS3R PSRAM sprite LCD updates
  controller.updateUi(now);
  display.render(controller, midiRouter, sequencer, net, now);
  display.flushPending(controller, midiRouter, sequencer, net, now);
}
