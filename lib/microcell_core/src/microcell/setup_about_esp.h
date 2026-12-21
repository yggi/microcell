#pragma once
// setup_sysex.h on a chip without a network: its chip, flash and MAC from ESP-IDF (chipAbout(), which
// setup_sysex_esp.h's NetShellSetup answers with too), and a port whose network is always off.
//
// A device with no Wi-Fi writes, at file scope:
//   static mc::AboutSetup setupPort;
//   static mc::SetupSysEx setupSysEx(setupPort);
// and in setup(), protocol.addExtension(&setupSysEx).
#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_mac.h>
#include "setup_sysex.h"

namespace mc {

#if CONFIG_IDF_TARGET_ESP32S3
static constexpr uint8_t SETUP_CHIP_ID = 9;
#elif CONFIG_IDF_TARGET_ESP32C3
static constexpr uint8_t SETUP_CHIP_ID = 5;
#elif CONFIG_IDF_TARGET_ESP32S2
static constexpr uint8_t SETUP_CHIP_ID = 2;
#elif CONFIG_IDF_TARGET_ESP32P4
static constexpr uint8_t SETUP_CHIP_ID = 18;
#else
static constexpr uint8_t SETUP_CHIP_ID = 0;
#endif

inline setup::About chipAbout() {
  setup::About a;
  a.chip = SETUP_CHIP_ID;
  esp_chip_info_t info;
  esp_chip_info(&info);
  a.revision = info.revision;
  uint32_t size = 0;
  if (esp_flash_get_size(nullptr, &size) == ESP_OK) a.flash = size;
  esp_efuse_mac_get_default(a.mac);
  return a;
}

// NET? says off; NET_SET is refused (NAK 04, not kept).
class AboutSetup : public SetupPort {
public:
  setup::About about() override { return chipAbout(); }
  setup::Net net() override { return setup::Net(); }
  bool setNet(const char*, const char*, const char*) override { return false; }
};

} // namespace mc
