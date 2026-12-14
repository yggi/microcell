// companion as it was at f6fa047, wired as its main.cpp wired it (without the screen, Wi-Fi and the
// web page), for tools/companion_golden. Never edited after that commit's session ran: the reference.
#include <microcell/clock.h>
#include <microcell/log.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include "cells_bridge.h"
#include "controller.h"
#include "devices/l6max_device.h"
#include "devices/launchkey_mk4_card.h"
#include "devices/sam2695_device.h"
#include "midi_router.h"
#include "sequencer.h"
#include "session.h"

namespace {

struct Rig {
  mc::Storage storage{"keycomp"};
  mc::UsbMidiHost usbMidi;
  golden::TapePort busA{"A"}, busB{"B"}, busC{"C"};
  mc::MasterClock masterClock;
  mc::MidiClockOut midiClockOut;
  mc::TransposeEngine transposeEngine{storage};
  mc::ParamRegistry params;
  Sam2695Device samDevice{busA};
  L6MaxDevice l6Device{busB, storage};
  LaunchkeyMk4Card launchkey{usbMidi};
  MidiRouter midiRouter{samDevice, l6Device, busA, busB, busC};
  Sequencer sequencer{masterClock, midiRouter, transposeEngine, storage};
  CellsBridge cellsBridge{masterClock, midiRouter, transposeEngine, params};
  SynthController controller{midiRouter, sequencer, launchkey};

  void boot() {
    transposeEngine.load();
    controller.attachCells(&cellsBridge.loopPlayer(), &params);
    cellsBridge.registerParams();
    l6Device.begin();
    samDevice.begin();
    sequencer.begin();
    cellsBridge.begin();
    midiClockOut.addOutput(busB);
    midiClockOut.addOutput(busC);
    masterClock.addListener(&midiClockOut);
    masterClock.addListener(&transposeEngine);
    masterClock.addListener(&sequencer);
    masterClock.addListener(&cellsBridge.loopPlayer());
    masterClock.begin();
    usbMidi.begin();
  }
  void loop() {
    launchkey.task(controller);
    char name[mc::EventLoopPlayer::NAME_CAP];
    if (cellsBridge.consumePushPopup(name, sizeof(name))) controller.notifyCellsPushed(name);
    controller.updateUi(millis());
  }
  bool clockPlaying() const { return masterClock.isPlaying(); }
  uint64_t clockUsPerTick() const { return masterClock.usPerTick(); }
  void tick() { masterClock.dispatchTick(); }
  mc::UsbMidiHost& usb() { return usbMidi; }
  void cells(const char* json) {
    CellsParseResult res;
    bool ok = cellsBridge.ingestLoopJson(json, std::strlen(json), res);
    golden::tape().note(ok ? "cells loop loaded" : std::string("cells loop refused: ") + res.error);
  }
  void buttonClick() { controller.cyclePage(); }
  void buttonHold() { controller.triggerPanic(); }
};

}  // namespace

int main() {
  static Rig rig;
  golden::Session<Rig> session(rig);
  session.run();
  golden::tape().print();
  return 0;
}
