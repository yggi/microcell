#pragma once
// The web page's API for a device's controls: /api/manifest, /api/values, /api/control, /api/program, /api/store,
// /api/note and /api/hit. Lifted from ChipCell's and SoundPal's main.cpp, which had it twice. What sets something is
// handed to the device (`Ask`), which takes it to the task that owns the sound.
#include <Arduino.h>
#include <WebServer.h>

#include "control_protocol.h"
#include "controls.h"

namespace mc {

// `Ask` has control(index, value), program(bank, slot), note(note, velocity) and hit(note, velocity); called on Core 0.
template <typename Ask>
void mountControlApi(WebServer& s, const ControlTable& table, ControlHost& host, Ask& ask) {
  const auto byte = [&s](const char* name) { return static_cast<uint8_t>(s.arg(name).toInt()); };
  const auto ok = [&s]() { s.send(200, "text/plain", "OK"); };
  s.on("/api/manifest", HTTP_GET, [&s, &table]() {
    String j;
    j.reserve(table.manifestLength() + 16);
    table.appendManifest(j);
    s.send(200, "application/json", j);
  });
  s.on("/api/values", HTTP_GET, [&s, &table, &host]() {
    String j = "[";
    for (uint16_t i = 0; i < table.size(); ++i) {
      if (i) j += ',';
      j += String(host.get(i), 4);
    }
    j += ']';
    s.send(200, "application/json", j);
  });
  s.on("/api/control", HTTP_POST, [&s, &table, &ask, ok]() {
    const int i = table.indexOf(s.arg("id").c_str());
    if (i < 0 || (table.at(i).flags & CTL_REBOOT)) { s.send(404, "text/plain", "Unknown control"); return; }
    ask.control(static_cast<uint16_t>(i), s.arg("v").toFloat());
    ok();
  });
  s.on("/api/program", HTTP_POST, [&ask, byte, ok]() { ask.program(byte("bank"), byte("slot")); ok(); });
  s.on("/api/store", HTTP_POST, [&s, &host, byte]() {
    const bool stored = host.store(0, byte("slot"));
    s.send(stored ? 200 : 400, "text/plain", stored ? "OK" : "No such snapshot");
  });
  s.on("/api/note", HTTP_POST, [&ask, byte, ok]() { ask.note(byte("note") & 0x7F, byte("vel") & 0x7F); ok(); });
  s.on("/api/hit", HTTP_POST, [&ask, byte, ok]() { ask.hit(byte("note") & 0x7F, byte("vel") & 0x7F); ok(); });
}

}  // namespace mc
