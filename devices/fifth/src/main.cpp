// fifth: the DAW-less brain on an M5Stack Tab5. Two modes, one image:
//   the brain (brain_mode.h): companion's engine (microcell/brain/) on the Tab5's MIDI ports, the
//     Launchkey on USB-A, a computer on USB-C, the screen as its face;
//   the hardware test (test/hardware_test.h): the bring-up checks, every part a brain needs.
// prefs "mode" says which a boot runs; holding the screen while it starts runs the test.
// Plan: https://claude.ai/artifact/P5DH5NkmftGU3phvnDwh47 (approved 2026-12-14).

#include <Arduino.h>
#include <M5Unified.h>
#include <USB.h>

#include "hal/usb_serial_jtag_ll.h"

#include <microcell/ota/tag.h>

#include "brain_mode.h"
#include "common.h"
#include "test/hardware_test.h"
#include <microcell/rt/place.h>

// Where the cells library's hot data goes (MC_CELLS_HOT_MALLOC): cells/sound.h sets the policy
void* fifth_hot_malloc(size_t bytes) { return mc::rt::place::hot(bytes); }
void fifth_hot_free(void* p) { mc::rt::place::letGo(p); }

using namespace fifth;

// What the flasher finds in its flash over serial (ota/tag.h); fifth takes no updates over SysEx yet.
MC_IMAGE_TAG("fifth");

static Mode mode = MODE_BRAIN;

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;  // UART0 on the M5-Bus (G37 TX, G38 RX)
  cfg.internal_spk = true;
  cfg.internal_mic = true;
  M5.begin(cfg);
  M5.setTouchButtonHeight(0);
  // landscape, 1280 x 720: the panel is portrait, which rotation turns it is the panel's to say
  for (uint8_t r : {1, 3, 0, 2}) {
    M5.Display.setRotation(r);
    if (M5.Display.width() > M5.Display.height()) break;
  }
  M5.Display.fillScreen(pal::BG);

  prefs.begin("fifth", false);

  // USB-C: the full-speed port as a composite MIDI (two cables) and CDC device (ARDUINO_USB_PORT=1)
  static const char* const cableNames[] = {"fifth", "fifth Config"};
  usbDeviceStarted = usbMidi.begin("fifth", "microcell", 2, cableNames);
  usbSerial.begin();
  // ARDUINO_USB_PORT=1 gives PHY0 (G24/25, the USB-C socket) to the FS OTG and moves USB Serial/JTAG
  // to PHY1, which is G26/27: the Tab5's I2S data out and bit clock. Its pads enabled there take
  // those pins from the I2S, and the speaker, the jack and the mics go quiet (Tab5, 2026-12-14).
  usb_serial_jtag_ll_phy_enable_pad(false);

  // the screen held while it starts: the hardware test, whatever the prefs say
  M5.update();
  const bool held = M5.Touch.getCount() > 0;
  mode = held ? MODE_TEST : static_cast<Mode>(prefs.getUChar("mode", MODE_BRAIN) == MODE_TEST ? MODE_TEST : MODE_BRAIN);
  if (mode == MODE_TEST)
    test::setup();
  else
    brainmode::setup();
}

void loop() {
  if (mode == MODE_TEST)
    test::loop();
  else
    brainmode::loop();
}
