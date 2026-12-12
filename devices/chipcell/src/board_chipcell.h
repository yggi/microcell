#pragma once
#include <Arduino.h>
#include <microcell/net_shell.h>

// ChipCell's board: the pins are build defaults (platformio.ini), overridable from the web page and
// kept in NVS (controls.h, the "Hardware" group).
namespace board::chipcell {

constexpr const char* NVS_APP_NS       = "chipcell";
constexpr const char* NVS_WIFI_NS      = "wifi";
constexpr const char* USB_PRODUCT_NAME = "ChipCell";
constexpr const char* USB_MANUFACTURER = "microcell";
// Two USB-MIDI cables (S3): the main port (notes, performance CCs, and control on the management
// channel when that is switched on) and the configuration port (the control protocol on every channel).
constexpr uint8_t     CONFIG_CABLE     = 1;
inline const char* const USB_CABLE_NAMES[] = {"ChipCell", "ChipCell Config"};

inline const mc::NetShellConfig NET_CONFIG = {
  "ChipCell-Setup", // apSsid
  "12345678",       // apPass
  "chipcell",       // defaultHost (chipcell.local)
  9000,             // staTimeoutMs
  6144,             // taskStack
  1,                // taskPrio (below the audio task)
  0,                // taskCore (Core 0)
  false             // disableWifiPowerSave
};

} // namespace board::chipcell
