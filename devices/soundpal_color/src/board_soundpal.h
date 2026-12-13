#pragma once
#include <Arduino.h>
#include <microcell/net_shell.h>

// SoundPal Color on an ESP32-S3 Super Mini: its headers bring out GPIO 1-13, 43 and 44, and
// SoundPal uses all fifteen (README.md has the wiring). The pins are fixed by the build
// (platformio.ini), not settable from the web page: every one is spoken for.
#ifndef JOY_X_PIN
#define JOY_X_PIN 1        // ADC1: ADC2 can't be read while Wi-Fi runs
#endif
#ifndef JOY_Y_PIN
#define JOY_Y_PIN 2
#endif
#ifndef AUDIO_PIN_B
#define AUDIO_PIN_B 3      // the bridged piezo's second leg (a strapping pin: an output only after boot)
#endif
#ifndef BATTERY_PIN
#define BATTERY_PIN 4      // the cell through 2 x 100 kOhm
#endif
#ifndef JOY_CLICK_PIN
#define JOY_CLICK_PIN 5
#endif
#ifndef ENC_A_PIN
#define ENC_A_PIN 6
#endif
#ifndef ENC_B_PIN
#define ENC_B_PIN 7
#endif
#ifndef ENC_PUSH_PIN
#define ENC_PUSH_PIN 8
#endif
#ifndef PAD_PINS_LIST
#define PAD_PINS_LIST 9, 10, 11, 12, 13   // touch channels T9..T13
#endif
#ifndef AUDIO_PIN_A
#define AUDIO_PIN_A 43     // U0TXD: the boot ROM's log clicks here at power-on
#endif
#ifndef MATRIX_PIN
#define MATRIX_PIN 44      // U0RXD
#endif

namespace board::soundpal {

constexpr int MATRIX_W = 8, MATRIX_H = 8;

constexpr const char* NVS_APP_NS       = "soundpal";
constexpr const char* NVS_WIFI_NS      = "wifi";
constexpr const char* USB_PRODUCT_NAME = "SoundPal Color";
constexpr const char* USB_MANUFACTURER = "microcell";
// Two USB-MIDI cables: the main port (the hands out as a controller; notes in play the synth) and
// the configuration port (the control protocol on every channel).
constexpr uint8_t     CONFIG_CABLE     = 1;
inline const char* const USB_CABLE_NAMES[] = {"SoundPal Color", "SoundPal Color Config"};

inline const mc::NetShellConfig NET_CONFIG = {
  "SoundPal-Setup", // apSsid
  "12345678",       // apPass
  "soundpal",       // defaultHost (soundpal.local)
  9000,             // staTimeoutMs
  6144,             // taskStack
  1,                // taskPrio (below the audio and control tasks)
  0,                // taskCore (Core 0)
  false             // disableWifiPowerSave
};

} // namespace board::soundpal
