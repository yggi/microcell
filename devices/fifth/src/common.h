#pragma once
// What fifth's two modes share: the screen's palette, the prefs, the USB-C device, the UARTs and the
// USB-A host. main.cpp starts the screen, the prefs and the USB-C device, then runs one mode.
#include <Arduino.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <USB.h>
#include <microcell/usb_device_midi.h>

#include "screen.h"
#include "tiny_host_probe.h"

namespace fifth {

// prefs "mode": what a boot runs (the screen held at boot runs the test whatever it says)
enum Mode : uint8_t { MODE_BRAIN = 0, MODE_TEST = 1 };


inline Preferences prefs;  // namespace "fifth"
inline USBCDC usbSerial;
inline mc::UsbDeviceMidi usbMidi;  // USB-C: cable 0 "fifth", cable 1 "fifth Config"
inline bool usbDeviceStarted = false;

inline HardwareSerial uartA(1);  // Bus A: Port A, Unit MIDI (in and out)
inline HardwareSerial uartB(2);  // Bus B out on G6, the M5-Bus MIDI in on G7
inline HardwareSerial uartC(3);  // Bus C out on G52
inline HardwareSerial uartD(4);  // Bus D out on G17 (the P4's last full UART)

inline TinyHostProbe tinyHost;  // the USB-A host on TinyUSB

}  // namespace fifth
