#pragma once
// What fifth's two modes share: the screen's palette, the prefs, the USB-C device, the UARTs and the
// USB-A host. main.cpp starts the screen, the prefs and the USB-C device, then runs one mode.
#include <Arduino.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <USB.h>
#include <microcell/usb_device_midi.h>

#include "tiny_host_probe.h"

namespace fifth {

// prefs "mode": what a boot runs (the screen held at boot runs the test whatever it says)
enum Mode : uint8_t { MODE_BRAIN = 0, MODE_TEST = 1 };

inline uint16_t col(uint32_t rgb) { return lgfx::color565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
namespace pal {
inline const uint16_t BG = col(0x080810), SURFACE = col(0x101418), BORDER = col(0x282C30), TEXT = col(0xEEEEEE),
                      MUTED = col(0x8A93A0), GREEN = col(0x2EC27E), RED = col(0xE5484D), AMBER = col(0xF5A524),
                      CYAN = col(0x00C8F0), DIM = col(0x3A3F48);
}  // namespace pal

// landscape: the panel is portrait, turned by main.cpp
inline constexpr int W = 1280, H = 720;

inline Preferences prefs;  // namespace "fifth"
inline USBCDC usbSerial;
inline mc::UsbDeviceMidi usbMidi;  // USB-C: cable 0 "fifth", cable 1 "fifth Config"
inline bool usbDeviceStarted = false;

inline HardwareSerial uartA(1);  // Bus A: Port A, Unit MIDI (in and out)
inline HardwareSerial uartB(2);  // Bus B out on G6, the M5-Bus MIDI in on G7
inline HardwareSerial uartC(3);  // Bus C out on G52

inline TinyHostProbe tinyHost;  // the USB-A host on TinyUSB

}  // namespace fifth
