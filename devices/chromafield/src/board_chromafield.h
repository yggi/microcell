#pragma once
#include <Arduino.h>
#include <microcell/net_shell.h>
#include <microcell/uart_midi.h>

// Compile-time board topology for ChromaField (ESP32-S3 & ESP32-C3). Matrix geometry
// (MATRIX_W / MATRIX_H) is an engine concern, see engine.h.
// Hardware defaults remain overridable via platformio.ini build_flags and runtime NVS config.
namespace board::chromafield {

#ifndef LED_DATA_PIN
  #define LED_DATA_PIN 13
#endif
#ifndef MIDI_RX_PIN
  #define MIDI_RX_PIN 11
#endif
#ifndef MIDI_TX_PIN
  #define MIDI_TX_PIN 12
#endif

constexpr uint8_t  DEFAULT_LED_PIN     = LED_DATA_PIN;
constexpr int      DEFAULT_MIDI_RX_PIN = MIDI_RX_PIN;
constexpr int      DEFAULT_MIDI_TX_PIN = MIDI_TX_PIN;
constexpr uint8_t  LED_MAX_VOLTS       = 5;
constexpr uint32_t LED_MAX_MA          = 3000; // Hardware safety power limit

constexpr const char* NVS_APP_NS       = "chromafield";
constexpr const char* NVS_WIFI_NS      = "wifi";
constexpr const char* USB_PRODUCT_NAME = "ChromaField";
constexpr const char* USB_MANUFACTURER = "ChromaField";
// Two USB-MIDI cables: the main port (content, and control on the management channel when that
// is switched on) and the configuration port (the control protocol on every channel).
constexpr uint8_t     CONFIG_CABLE     = 1;
inline const char* const USB_CABLE_NAMES[] = {"ChromaField", "ChromaField Config"};

inline mc::UartMidiInConfig makeMidiInConfig(int rxPin = DEFAULT_MIDI_RX_PIN,
                                             int txPin = DEFAULT_MIDI_TX_PIN) {
  return {&Serial1, rxPin, txPin, 256, 31250, 0, "UART1-MIDI-IN"};
}

// Control plane runs on Core 0: Wi-Fi STA/SoftAP provisioning, mDNS, ArduinoOTA, UDP :5555 logs.
// Built-in sync WebServer is disabled so ChromaField's AsyncWebServer + WebSocket owns port 80.
inline const mc::NetShellConfig NET_CONFIG = {
  "ChromaField-Setup", // apSsid
  "12345678",          // apPass
  "chromafield",       // defaultHost (chromafield.local)
  9000,                // staTimeoutMs
  6144,                // taskStack
  1,                   // taskPrio (below Core 1 RenderTask prio 3)
  0,                   // taskCore (Core 0)
  true                 // disableWifiPowerSave (low-latency WebSocket mirror)
};

} // namespace board::chromafield
