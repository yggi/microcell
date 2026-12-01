#include <Arduino.h>
#include <M5Unified.h>
#include "atom_display.h"
#include "controller.h"
#include "sam2695.h"
#include "usb_midi_host.h"

constexpr int SAM_RX_PIN = 1;
constexpr int SAM_TX_PIN = 2;

UsbMidiHost usbMidi;
Sam2695 sam;
SynthController controller(sam, usbMidi);
AtomDisplay display;

bool wasConnected = false;

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.BtnA.setHoldThresh(600);
  M5.Ex_I2C.release();

  display.begin();
  display.render(controller, sam, millis(), true);

  sam.begin(SAM_RX_PIN, SAM_TX_PIN);
  usbMidi.begin();
}

void loop() {
  M5.update();
  usbMidi.task();

  // AtomS3R screen button: short click cycles knob page; hold >=600ms triggers MIDI Panic once
  if (M5.BtnA.wasClicked()) {
    controller.cyclePage();
  } else if (M5.BtnA.wasHold()) {
    controller.triggerPanic();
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

  // Rate-limited OLED & LCD updates
  uint32_t now = millis();
  controller.updateUi(now);
  display.render(controller, sam, now);
}
