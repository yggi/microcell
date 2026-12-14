#pragma once
// setup_sysex.h on the chip: its chip, flash and MAC from ESP-IDF, its network from NetShell.
//
// A device's main.cpp writes, at file scope after its NetShell `net`:
//   static mc::NetShellSetup setupPort(net);
//   static mc::SetupSysEx setupSysEx(setupPort);
// and in setup(), protocol.addExtension(&setupSysEx).
#include <Arduino.h>
#include <WiFi.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_mac.h>
#include "net_shell.h"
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

class NetShellSetup : public SetupPort {
public:
  explicit NetShellSetup(NetShell& n) : shell(n) {}

  setup::About about() override {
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

  setup::Net net() override {
    setup::Net n;
    switch (shell.currentState()) {
      case NetShell::State::Off: n.state = setup::NetState::Off; break;
      case NetShell::State::ConnectingSta: n.state = setup::NetState::Joining; break;
      case NetShell::State::RunningSta: n.state = setup::NetState::Joined; break;
      case NetShell::State::RunningAp: n.state = setup::NetState::SetupNetwork; break;
    }
    if (n.state == setup::NetState::Joined) n.rssi = static_cast<int8_t>(WiFi.RSSI());
    n.host = shell.mdnsHost();
    n.network = shell.configuredSsid();
    n.joined = n.state == setup::NetState::Joined || n.state == setup::NetState::SetupNetwork ? shell.currentSsid() : "";
    n.ip = n.joined[0] ? shell.currentIp() : "";
    return n;
  }

  bool setNet(const char* host, const char* network, const char* password) override {
    const String h = *host ? String(host) : String(shell.mdnsHost());
    const String ssid = *network ? String(network) : String(shell.configuredSsid());
    // an empty password with the same network keeps the password (NetShell::saveWifiCredentials)
    shell.saveWifiCredentials(ssid, *network ? String(password) : String(""), h);
    if (!shell.isActive()) shell.start();
    return true;
  }

private:
  NetShell& shell;
};

} // namespace mc
