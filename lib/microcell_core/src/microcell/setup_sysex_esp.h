#pragma once
// setup_sysex.h on the chip: its chip, flash and MAC from ESP-IDF, its network from NetShell.
//
// A device's main.cpp writes, at file scope after its NetShell `net`:
//   static mc::NetShellSetup setupPort(net);
//   static mc::SetupSysEx setupSysEx(setupPort);
// and in setup(), protocol.addExtension(&setupSysEx).
#include <Arduino.h>
#include <WiFi.h>
#include "net_shell.h"
#include "setup_about_esp.h"

namespace mc {

class NetShellSetup : public SetupPort {
public:
  explicit NetShellSetup(NetShell& n) : shell(n) {}

  setup::About about() override { return chipAbout(); }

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
