#pragma once
// Written from devices/chipcell/device.yaml by tools/declare (npm run write); never edit by hand.
#include <microcell/net_shell.h>
#include <cstdint>

namespace board::chipcell {

constexpr const char* NVS_APP_NS       = "chipcell";
constexpr const char* NVS_WIFI_NS      = "wifi";
constexpr const char* USB_PRODUCT_NAME = "ChipCell";
constexpr const char* USB_MANUFACTURER = "microcell";
// USB-MIDI cables: the first for music (and control on the management channel, when that is on), the last the
// configuration port (the control protocol on every channel).
constexpr uint8_t     CONFIG_CABLE     = 1;
inline const char* const USB_CABLE_NAMES[] = {"ChipCell", "ChipCell Config"};

inline const mc::NetShellConfig NET_CONFIG = {
  "ChipCell-Setup",  // apSsid
  "12345678",  // apPass
  "chipcell",  // defaultHost (chipcell.local)
  9000,  // staTimeoutMs
  6144,  // taskStack
  1,  // taskPrio (below the realtime tasks)
  0,  // taskCore (Core 0)
  false  // disableWifiPowerSave
};

}  // namespace board::chipcell
