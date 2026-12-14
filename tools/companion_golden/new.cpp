// companion as it is now, wired as its main.cpp wires it (without the screen, Wi-Fi and the web
// page), for tools/companion_golden: the brain (microcell/brain/brain.h) on three taped ports and the
// stub USB host. Follows companion as it is split into components.
#include <cstring>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/brain.h>
#include "controls.h"
#include "session.h"

namespace {

struct Rig {
  mc::Storage storage{"keycomp"};
  mc::UsbMidiHost usbMidi;
  golden::TapePort busA{"A"}, busB{"B"}, busC{"C"};
  mc::brain::Brain brain{storage, busA, busB, busC, usbMidi, companion::COMPANION};

  void boot() {
    brain.wire();
    brain.cellsBridge.registerParams();  // companion's web page does this at boot
    brain.start();
    usbMidi.begin();
  }
  void loop() { brain.task(millis()); }
  bool clockPlaying() const { return brain.masterClock.isPlaying(); }
  uint64_t clockUsPerTick() const { return brain.masterClock.usPerTick(); }
  void tick() { brain.masterClock.dispatchTick(); }
  mc::UsbMidiHost& usb() { return usbMidi; }
  void cells(const char* json) {
    mc::cells::ParseResult res;
    bool ok = brain.cellsBridge.ingestLoopJson(json, std::strlen(json), res);
    golden::tape().note(ok ? "cells loop loaded" : std::string("cells loop refused: ") + res.error);
  }
  void buttonClick() { brain.surface.cyclePage(); }
  void buttonHold() { brain.surface.triggerPanic(); }
};

}  // namespace

int main() {
  static Rig rig;
  golden::Session<Rig> session(rig);
  session.run();
  golden::tape().print();
  return 0;
}
