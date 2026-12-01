#include <Arduino.h>
#include <M5Unified.h>
#include "atom_display.h"
#include "controller.h"
#include "midi_router.h"
#include "net_manager.h"
#include "remote_log.h"
#include "sam2695.h"
#include "scales.h"
#include "sequencer.h"
#include "usb_midi_host.h"

UsbMidiHost usbMidi;
Sam2695 sam;
MidiRouter midiRouter(sam);
TransposeEngine transposeEngine;
Sequencer sequencer(midiRouter, transposeEngine);
NetManager net(midiRouter, sequencer);
SynthController controller(midiRouter, sequencer, usbMidi);
AtomDisplay display;

bool wasConnected = false;
bool btnWifiToggled = false;
bool suppressBootHold = false;

void handleWifiToggle() {
  net.toggle();
  controller.notifyWifiState(net.isActive(),
                             net.isActive() ? net.mdnsHost() : "Perf Mode");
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
  net.beginOff();
  if (bootWifi) {
    net.start();
    controller.notifyWifiState(true, "Boot Wi-Fi");
  }
  display.render(controller, midiRouter, sequencer, net, millis(), true);

  midiRouter.begin();
  sequencer.begin();
  usbMidi.begin();
  logPrintf("KeyCompanion v2 boot complete (Wi-Fi:%s)", net.isActive() ? "ON" : "OFF");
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
  UsbMidiEvent ev;
  while (usbMidi.popEvent(ev)) {
    controller.handleMidi(ev);
  }

  if (controller.consumeWifiToggleRequest()) {
    handleWifiToggle();
  }

  // On-demand Wi-Fi / WebServer / ArduinoOTA (no-op when Wi-Fi is off)
  uint32_t now = millis();
  net.setUsbStatus(nowConnected, controller.isDawActive());
  net.task(now);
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
