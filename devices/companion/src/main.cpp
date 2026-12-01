#include <Arduino.h>
#include <M5Unified.h>
#include "atom_display.h"
#include "controller.h"
#include "midi_router.h"
#include "net_manager.h"
#include "remote_log.h"
#include "sam2695.h"
#include "usb_midi_host.h"

UsbMidiHost usbMidi;
Sam2695 sam;
MidiRouter midiRouter(sam);
NetManager net(midiRouter);
SynthController controller(midiRouter, usbMidi);
AtomDisplay display;

bool wasConnected = false;
bool btnWifiToggled = false;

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

  display.begin();
  net.beginOff();
  if (bootWifi) {
    net.start();
    controller.notifyWifiState(true, "Boot Wi-Fi");
  }
  display.render(controller, midiRouter, net, millis(), true);

  midiRouter.begin();
  usbMidi.begin();
  logPrintf("KeyCompanion boot complete (Wi-Fi:%s)", net.isActive() ? "ON" : "OFF");
}

void loop() {
  M5.update();
  usbMidi.task();

  // AtomS3R screen button:
  //   - Short click (<600ms): cycle encoder page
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

  // Rate-limited Launchkey OLED & AtomS3R PSRAM sprite LCD updates
  controller.updateUi(now);
  display.render(controller, midiRouter, net, now);
  display.flushPending(controller, midiRouter, net, now);
}
